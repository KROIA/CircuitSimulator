// @file FindBar.cpp
// @brief The find bar (T-087).
#include "ui/FindBar.h"
#include "ui/ActionHub.h"
#include "ui/SheetView.h"
#include "ui/Translations.h"
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kResultsHeight = 140;	// px of the list

		// The tag of `element`'s device in `block`, else "#<id>".
		QString elementLabel(const Definition& block, Id element)
		{
			const Instance* instance = block.instance(element);
			const Device* device = instance ? block.device(instance->device()) : nullptr;
			return device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(element);
		}
	}

	FindBar::FindBar(ProjectSession& session, QWidget* parent)
		: QWidget(parent)
		, m_session(session)
	{
		setObjectName(QStringLiteral("findBar"));
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(4, 4, 4, 4);
		QHBoxLayout* line = new QHBoxLayout();
		QLabel* label = new QLabel(tr("Find:"), this);
		m_text = new QLineEdit(this);
		m_text->setObjectName(QStringLiteral("findBar.text"));
		m_text->setPlaceholderText(tr("Tag, notation, name, label or text"));
		m_text->setClearButtonEnabled(true);
		label->setBuddy(m_text);
		m_close = new QToolButton(this);
		m_close->setObjectName(QStringLiteral("findBar.close"));
		m_close->setText(QStringLiteral("✕"));
		m_close->setToolTip(tr("Close (Esc)"));
		m_close->setAutoRaise(true);
		line->addWidget(label);
		line->addWidget(m_text, 1);
		line->addWidget(m_close);
		layout->addLayout(line);
		m_results = new QListWidget(this);
		m_results->setObjectName(QStringLiteral("findBar.results"));
		m_results->setFixedHeight(kResultsHeight);
		m_results->setTabKeyNavigation(false);
		layout->addWidget(m_results);

		m_text->installEventFilter(this);
		m_results->installEventFilter(this);
		connect(m_text, &QLineEdit::textChanged, this, [this]() { refresh(); });
		connect(m_text, &QLineEdit::returnPressed, this, [this]() { activate(std::max(m_results->currentRow(), 0)); });
		connect(m_results, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) { activate(m_results->row(item)); });	// Enter, double click
		connect(m_close, &QToolButton::clicked, this, &FindBar::dismiss);
		// Queued: query.find runs on the session, which may still be inside the edit that changed the document.
		connect(&m_session, &ProjectSession::documentChanged, this, [this]() {
			if (isVisible())
				refresh();
		}, Qt::QueuedConnection);
		hide();
	}

	void FindBar::open()
	{
		show();
		m_text->setFocus(Qt::ShortcutFocusReason);
		m_text->selectAll();
		refresh();
	}

	void FindBar::dismiss()
	{
		hide();
		emit closed();
	}

	bool FindBar::eventFilter(QObject* watched, QEvent* event)
	{
		if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape)
		{
			dismiss();
			return true;
		}
		return QWidget::eventFilter(watched, event);
	}

	void FindBar::refresh()
	{
		const int current = m_results->currentRow();
		m_results->clear();
		m_rows.clear();
		const Project& project = m_session.context().project;
		const CommandResult result = m_session.run(QStringLiteral("query.find"), { { "text", m_text->text() } });
		const QString language = uiLanguage();
		const QIcon lock = ActionHub::iconFor(QStringLiteral(":/icons/commands/block.lock.svg"));
		for (const QVariant& entry : result.data.toList())
		{
			const QVariantMap hit = entry.toMap();
			const QUuid block = QUuid::fromString(hit.value(QStringLiteral("definition")).toString());
			const Definition* holder = project.definition(block);
			if (!holder)
				continue;
			const QString kind = hit.value(QStringLiteral("kind")).toString();
			const QString text = hit.value(QStringLiteral("text")).toString();
			const Id element = Id(hit.value(QStringLiteral("element")).toULongLong());
			const QString blockName = localized(holder->name, language);
			std::vector<Id> parts;
			for (const QVariant& part : hit.value(QStringLiteral("elements")).toList())
				parts.push_back(Id(part.toULongLong()));
			QVariantList places = hit.value(QStringLiteral("paths")).toList();
			if (places.isEmpty())
				places.append(QVariantMap());	// a block the root does not reach: one row, any instance
			for (const QVariant& placeEntry : places)
			{
				const QVariantMap place = placeEntry.toMap();
				Row row{ block, Id(hit.value(QStringLiteral("sheet")).toULongLong()), element, parts, {}, hit.value(QStringLiteral("locked")).toBool() };
				for (const QVariant& step : place.value(QStringLiteral("path")).toList())
					row.path.push_back(Id(step.toULongLong()));
				const QString path = place.value(QStringLiteral("text")).toString();
				QString label;
				if (kind == QLatin1String("sheet"))
					label = path.isEmpty() ? tr("%1 (%2)").arg(text, blockName) : tr("%1: %2 (%3)").arg(path, text, blockName);
				else
				{
					const bool sheetContent = kind == QLatin1String("label") || kind == QLatin1String("text");	// T-102
					const QString tag = sheetContent ? text : elementLabel(*holder, element);
					label = tr("%1 (%2)").arg(path.isEmpty() ? tag : path + QLatin1Char('/') + tag, blockName);
					if (kind == QLatin1String("definition"))
						label = tr("%1: %2").arg(label, text);
				}
				QListWidgetItem* item = new QListWidgetItem(label, m_results);
				item->setData(kLockedRole, row.locked);
				if (row.locked)
				{
					item->setIcon(lock);
					item->setToolTip(tr("In a locked block; it cannot be opened."));
				}
				m_rows.push_back(std::move(row));
			}
		}
		if (m_results->count() > 0)
			m_results->setCurrentRow(std::clamp(current, 0, m_results->count() - 1));
	}

	bool FindBar::activate(int row)
	{
		if (row < 0 || std::size_t(row) >= m_rows.size())
			return false;
		const Row jump = m_rows[std::size_t(row)];	// a copy: the jump may refresh the rows
		const Project& project = m_session.context().project;
		if (jump.locked)
		{
			if (const Definition* block = project.definition(jump.block))
				emit lockRefused(SheetView::lockedRefusal(*block));
			return false;
		}
		SheetView* view = m_locator ? m_locator(jump.block, jump.sheet, jump.path) : nullptr;
		if (!view || view->block() != jump.block || view->sheet() != jump.sheet)
			return false;
		if (jump.element != 0)
		{
			m_session.setSelection(jump.elements);
			view->centreOn(jump.element);
			view->attend(jump.element);
		}
		view->setFocus();
		return true;
	}
}
