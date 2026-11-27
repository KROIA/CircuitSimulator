// @file CommandPalette.cpp
// @brief The command palette (T-207).
#include "ui/CommandPalette.h"
#include "ui/ActionHub.h"
#include "ui/AppSettingsStore.h"
#include "ui/PlaceTool.h"
#include "ui/SheetView.h"
#include "ui/Translations.h"
#include <QAction>
#include <QApplication>
#include <QEvent>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <set>
#include <tuple>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kMargin = 8;			// px between the palette and the edges of the area
		constexpr int kConsecutiveBonus = 3;
		constexpr int kWordStartBonus = 5;

		const QString kPaletteCommand = QStringLiteral("view.commandPalette");

		bool wordStart(const QString& text, int index)
		{
			if (index == 0)
				return true;
			const QChar before = text.at(index - 1);
			return !before.isLetterOrNumber() || (before.isLower() && text.at(index).isUpper());
		}

		// How well `text` matches a title (higher is better); -1 for no match.
		int titleClass(const QString& text, const QString& title, int fuzzy)
		{
			if (title.startsWith(text, Qt::CaseInsensitive))
				return 3;
			if (title.contains(text, Qt::CaseInsensitive))
				return 2;
			return fuzzy >= 0 ? 1 : -1;
		}

		struct Ranked
		{
			int matchClass = 0;		// higher first
			int recent = 0;			// lower first (index in the recent list; the list's size for none)
			int score = 0;			// higher first
			QString title;
		};

		bool rankedBefore(const Ranked& a, const Ranked& b)
		{
			return std::make_tuple(-a.matchClass, a.recent, -a.score, a.title.size(), a.title.toLower())
				   < std::make_tuple(-b.matchClass, b.recent, -b.score, b.title.size(), b.title.toLower());
		}
	}

	CommandPalette::CommandPalette(ActionHub& hub, QWidget* parent)
		: QFrame(parent)
		, m_hub(hub)
		, m_session(hub.session())
	{
		setObjectName(QStringLiteral("dialog.commandPalette"));
		setFrameShape(QFrame::StyledPanel);
		setFrameShadow(QFrame::Raised);
		setAutoFillBackground(true);
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(4, 4, 4, 4);
		layout->setSpacing(4);
		m_text = new QLineEdit(this);
		m_text->setObjectName(QStringLiteral("dialog.commandPalette.text"));
		m_text->setPlaceholderText(tr("Command; @ device tag; + library part"));
		m_text->setClearButtonEnabled(true);
		m_text->setAccessibleName(tr("Command palette"));
		layout->addWidget(m_text);
		m_results = new QTreeWidget(this);
		m_results->setObjectName(QStringLiteral("dialog.commandPalette.results"));
		m_results->setColumnCount(2);
		m_results->setHeaderHidden(true);
		m_results->setRootIsDecorated(false);
		m_results->setUniformRowHeights(true);
		m_results->setTabKeyNavigation(false);
		m_results->setAllColumnsShowFocus(true);
		m_results->header()->setStretchLastSection(false);
		m_results->header()->setSectionResizeMode(0, QHeaderView::Stretch);
		m_results->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
		layout->addWidget(m_results);

		m_text->installEventFilter(this);
		m_results->installEventFilter(this);
		parent->installEventFilter(this);	// follows the area's size
		connect(m_text, &QLineEdit::textChanged, this, [this]() { refresh(); });
		connect(m_text, &QLineEdit::returnPressed, this, [this]() { activate(std::max(m_results->currentIndex().row(), 0)); });
		connect(m_results, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { activate(m_results->indexOfTopLevelItem(item)); });
		connect(&m_session, &ProjectSession::modeChanged, this, [this]() {
			if (isVisible())
				refresh();
		});
		// The focus moving to another widget of the window (a click elsewhere) closes it; the window losing the
		// activation does not.
		connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* now) {
			if (isVisible() && now && now->window() == window() && now != this && !isAncestorOf(now))
				dismiss();
		});
		hide();
	}

	void CommandPalette::open(const QString& text)
	{
		place();
		show();
		raise();
		const bool same = m_text->text() == text;
		m_text->setText(text);
		if (same)
			refresh();
		m_text->setFocus(Qt::ShortcutFocusReason);
		m_text->selectAll();
	}

	void CommandPalette::dismiss()
	{
		if (!isVisible())
			return;
		hide();
		emit closed();
	}

	void CommandPalette::place()
	{
		QWidget* area = parentWidget();
		const int width = std::min(kMaxWidth, area->width() - 2 * kMargin);
		const int rowHeight = std::max(m_results->fontMetrics().height() + 4, 16);
		const int height = std::min(area->height() - 2 * kMargin, m_text->sizeHint().height() + rowHeight * kVisibleRows + 16);
		setGeometry((area->width() - width) / 2, kMargin, std::max(width, 0), std::max(height, 0));
	}

	bool CommandPalette::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == parentWidget())
		{
			if (event->type() == QEvent::Resize && isVisible())
				place();
			return QFrame::eventFilter(watched, event);
		}
		if (event->type() == QEvent::KeyPress)
		{
			const QKeyEvent* key = static_cast<QKeyEvent*>(event);
			switch (key->key())
			{
			case Qt::Key_Escape:
				dismiss();
				return true;
			case Qt::Key_Up:
				if (watched == m_text)
				{
					moveCurrent(-1);
					return true;
				}
				break;
			case Qt::Key_Down:
				if (watched == m_text)
				{
					moveCurrent(1);
					return true;
				}
				break;
			case Qt::Key_PageUp:
				if (watched == m_text)
				{
					moveCurrent(-(kVisibleRows - 1));
					return true;
				}
				break;
			case Qt::Key_PageDown:
				if (watched == m_text)
				{
					moveCurrent(kVisibleRows - 1);
					return true;
				}
				break;
			default:
				break;
			}
		}
		return QFrame::eventFilter(watched, event);
	}

	void CommandPalette::moveCurrent(int steps)
	{
		const int count = m_results->topLevelItemCount();
		if (count == 0)
			return;
		const int row = std::clamp(m_results->currentIndex().row() + steps, 0, count - 1);
		m_results->setCurrentItem(m_results->topLevelItem(row));
	}

	int CommandPalette::fuzzyScore(const QString& pattern, const QString& candidate)
	{
		int score = 0;
		int position = 0;
		int previous = -2;
		for (const QChar wanted : pattern)
		{
			if (wanted.isSpace())
				continue;
			const QChar lower = wanted.toLower();
			while (position < candidate.size() && candidate.at(position).toLower() != lower)
				++position;
			if (position >= candidate.size())
				return -1;
			score += 1;
			if (position == previous + 1)
				score += kConsecutiveBonus;
			if (wordStart(candidate, position))
				score += kWordStartBonus;
			previous = position;
			++position;
		}
		return score;
	}

	void CommandPalette::refresh()
	{
		m_rows.clear();
		const QString text = m_text->text().trimmed();
		if (text.startsWith(QLatin1Char('@')))
			listDevices(text.mid(1).trimmed(), m_rows);
		else if (text.startsWith(QLatin1Char('+')))
			listParts(text.mid(1).trimmed(), m_rows);
		else
			listCommands(text, m_rows);

		m_results->clear();
		const QIcon lock = ActionHub::iconFor(QStringLiteral(":/icons/commands/block.lock.svg"));
		QList<QTreeWidgetItem*> items;
		for (const Row& row : m_rows)
		{
			QTreeWidgetItem* item = new QTreeWidgetItem({ row.title, row.detail });
			item->setData(0, kKindRole, int(row.kind));
			item->setData(0, kKeyRole, row.key);
			item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
			if (row.kind == Kind::Command)
				if (QAction* action = m_hub.action(row.key))
					item->setIcon(0, action->icon());
			if (row.locked)
			{
				item->setIcon(0, lock);
				item->setToolTip(0, tr("In a locked block; it cannot be opened."));
			}
			items.append(item);
		}
		m_results->addTopLevelItems(items);
		if (!items.isEmpty())
			m_results->setCurrentItem(items.front());
	}

	void CommandPalette::listCommands(const QString& text, std::vector<Row>& rows) const
	{
		const QStringList& recentList = m_hub.recentCommands();
		std::vector<std::pair<Ranked, Row>> found;
		for (const CommandInfo& info : m_session.registry().all())
		{
			if ((info.flags & CommandFlag::Query) || info.id == kPaletteCommand || !m_hub.isEnabled(info.id))
				continue;
			const bool needsArgument = std::any_of(info.arguments.begin(), info.arguments.end(), [](const ArgumentInfo& a) { return a.required; });
			if (needsArgument && !m_hub.hasHandler(info.id))
				continue;
			const QString title = ActionHub::titleOf(info);
			Ranked rank;
			rank.title = title;
			const qsizetype recentIndex = recentList.indexOf(info.id);
			rank.recent = recentIndex < 0 ? int(recentList.size()) : int(recentIndex);
			if (!text.isEmpty())
			{
				rank.score = fuzzyScore(text, title);
				rank.matchClass = titleClass(text, title, rank.score);
				if (rank.matchClass == 1 && title.split(QLatin1Char(' ')).size() > 1)
					for (const QString& word : title.split(QLatin1Char(' '), Qt::SkipEmptyParts))
						if (word.startsWith(text, Qt::CaseInsensitive))
							rank.matchClass = 2;
				if (rank.matchClass < 0)
				{
					if (!info.id.contains(text, Qt::CaseInsensitive) && !ActionHub::descriptionOf(info).contains(text, Qt::CaseInsensitive))
						continue;
					rank.matchClass = 0;
					rank.score = 0;
				}
			}
			QAction* action = m_hub.action(info.id);
			Row row;
			row.kind = Kind::Command;
			row.key = info.id;
			row.title = title;
			row.detail = action ? action->shortcut().toString(QKeySequence::NativeText) : QString();
			found.emplace_back(rank, std::move(row));
		}
		std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return rankedBefore(a.first, b.first); });
		for (auto& entry : found)
			rows.push_back(std::move(entry.second));
	}

	void CommandPalette::listDevices(const QString& text, std::vector<Row>& rows) const
	{
		if (text.isEmpty())
			return;
		const Project& project = m_session.context().project;
		const QString language = uiLanguage();
		const CommandResult result = m_session.run(QStringLiteral("query.find"), { { "text", text } });
		std::vector<std::pair<int, Row>> found;	// class: 0 exact tag, 1 starts with the text, 2 contains it
		for (const QVariant& entry : result.data.toList())
		{
			const QVariantMap hit = entry.toMap();
			if (hit.value(QStringLiteral("kind")).toString() != QLatin1String("tag"))
				continue;
			const QUuid block = QUuid::fromString(hit.value(QStringLiteral("definition")).toString());
			const Definition* holder = project.definition(block);
			if (!holder)
				continue;
			const QString tag = hit.value(QStringLiteral("text")).toString();
			const int matchClass = tag.compare(text, Qt::CaseInsensitive) == 0 ? 0 : tag.startsWith(text, Qt::CaseInsensitive) ? 1 : 2;
			const Id sheet = Id(hit.value(QStringLiteral("sheet")).toULongLong());
			const Sheet* shown = holder->sheet(sheet);
			std::vector<Id> parts;
			for (const QVariant& part : hit.value(QStringLiteral("elements")).toList())
				parts.push_back(Id(part.toULongLong()));
			QVariantList places = hit.value(QStringLiteral("paths")).toList();
			if (places.isEmpty())
				places.append(QVariantMap());	// a block the root does not reach: one row, any instance
			for (const QVariant& placeEntry : places)
			{
				const QVariantMap placeMap = placeEntry.toMap();
				Row row;
				row.kind = Kind::Device;
				row.block = block;
				row.sheet = sheet;
				row.element = Id(hit.value(QStringLiteral("element")).toULongLong());
				row.elements = parts;
				row.locked = hit.value(QStringLiteral("locked")).toBool();
				for (const QVariant& step : placeMap.value(QStringLiteral("path")).toList())
					row.path.push_back(Id(step.toULongLong()));
				const QString path = placeMap.value(QStringLiteral("text")).toString();
				row.title = tr("%1 (%2)").arg(path.isEmpty() ? tag : path + QLatin1Char('/') + tag, localized(holder->name, language));
				row.detail = shown ? shown->name : QString();
				found.emplace_back(matchClass, std::move(row));
			}
		}
		std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		for (auto& entry : found)
			rows.push_back(std::move(entry.second));
	}

	void CommandPalette::listParts(const QString& text, std::vector<Row>& rows) const
	{
		if (!m_hub.isEnabled(QStringLiteral("tool.place")))
			return;
		const QString language = uiLanguage();
		const AppSettingsStore& settings = AppSettingsStore::instance();
		std::set<QUuid> listed;
		std::vector<std::pair<Ranked, Row>> found;
		for (const Project& library : m_session.context().libraries)
			for (const Definition* part : PlaceTool::sortedParts(library))
			{
				if (!listed.insert(part->id()).second)
					continue;
				const QString title = localized(part->name, language);
				const QString english = localized(part->name, QStringLiteral("en"));
				Ranked rank;
				rank.title = title;
				if (!text.isEmpty())
				{
					const int shownScore = fuzzyScore(text, title);
					const int englishScore = english == title ? -1 : fuzzyScore(text, english);
					rank.matchClass = std::max(titleClass(text, title, shownScore), titleClass(text, english, englishScore));
					if (rank.matchClass < 0)
						continue;
					rank.score = std::max(shownScore, englishScore);
				}
				Row row;
				row.kind = Kind::Part;
				row.key = part->id().toString(QUuid::WithoutBraces);
				row.title = title;
				row.detail = settings.partShortcut(part->id()).toString(QKeySequence::NativeText);
				found.emplace_back(rank, std::move(row));
			}
		std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return rankedBefore(a.first, b.first); });
		for (auto& entry : found)
			rows.push_back(std::move(entry.second));
	}

	bool CommandPalette::activate(int row)
	{
		if (row < 0 || std::size_t(row) >= m_rows.size())
			return false;
		const Row chosen = m_rows[std::size_t(row)];	// a copy: closing and running may refresh the rows
		dismiss();	// the window gives the focus back to the current view
		switch (chosen.kind)
		{
		case Kind::Command:
		{
			QAction* action = m_hub.action(chosen.key);
			if (!action || !m_hub.isEnabled(chosen.key))
				return false;
			action->trigger();
			return true;
		}
		case Kind::Part:
			return m_hub.isEnabled(QStringLiteral("tool.place")) && m_hub.run(QStringLiteral("tool.place"), { { "definition", chosen.key } }).ok;
		case Kind::Device:
		{
			const Project& project = m_session.context().project;
			if (chosen.locked)
			{
				if (const Definition* block = project.definition(chosen.block))
					emit lockRefused(SheetView::lockedRefusal(*block));
				return false;
			}
			SheetView* view = m_locator ? m_locator(chosen.block, chosen.sheet, chosen.path) : nullptr;
			if (!view || view->block() != chosen.block || view->sheet() != chosen.sheet)
				return false;
			if (chosen.element != 0)
			{
				m_session.setSelection(chosen.elements);
				view->bringIntoView(chosen.elements);
				view->attend(chosen.element);
			}
			view->setFocus();
			return true;
		}
		}
		return false;
	}
}
