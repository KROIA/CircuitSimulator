// @file PagesPanel.cpp
// @brief PagesPanel: the document's pages as a list with Previous, Next and "Page n of N"; ReportPageView: one report
// page in the centre (T-157).
#include "ui/PagesPanel.h"
#include "render/ReportPages.h"
#include "ui/Translations.h"
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cstdlib>

namespace CircuitSimulator
{
	PagesPanel::PagesPanel(ActionHub& hub, QWidget* parent)
		: QWidget(parent)
		, m_hub(&hub)
	{
		setObjectName(QStringLiteral("pages"));
		QHBoxLayout* bar = new QHBoxLayout();
		bar->setContentsMargins(4, 2, 4, 2);
		const auto addButton = [this, &hub, bar](const char* name, const char* command) {
			QToolButton* button = new QToolButton(this);
			button->setObjectName(QString::fromLatin1(name));
			button->setAutoRaise(true);
			if (QAction* action = hub.action(QString::fromLatin1(command)))
				button->setDefaultAction(action);
			bar->addWidget(button);
		};
		addButton("pages.previous", "view.previousPage");
		m_indicator = new QLabel(this);
		m_indicator->setObjectName(QStringLiteral("pages.indicator"));
		m_indicator->setAlignment(Qt::AlignCenter);
		bar->addWidget(m_indicator, 1);
		addButton("pages.next", "view.nextPage");

		m_list = new QTreeWidget(this);
		m_list->setObjectName(QStringLiteral("pages.list"));
		m_list->setColumnCount(3);
		m_list->setHeaderLabels({ tr("No."), tr("Page"), tr("Kind") });
		m_list->setRootIsDecorated(false);
		m_list->setUniformRowHeights(true);
		m_list->setSelectionMode(QAbstractItemView::SingleSelection);
		m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
		m_list->setTabKeyNavigation(false);	// Tab moves between the panes (T-056)
		m_list->header()->setStretchLastSection(false);
		m_list->header()->setSectionResizeMode(NumberColumn, QHeaderView::ResizeToContents);
		m_list->header()->setSectionResizeMode(TitleColumn, QHeaderView::Stretch);
		m_list->header()->setSectionResizeMode(KindColumn, QHeaderView::ResizeToContents);
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(0);
		layout->addLayout(bar);
		layout->addWidget(m_list, 1);

		m_refreshTimer = new QTimer(this);
		m_refreshTimer->setSingleShot(true);
		m_refreshTimer->setInterval(0);
		connect(m_refreshTimer, &QTimer::timeout, this, &PagesPanel::refresh);
		// A click on a row, or the keyboard moving the current row, opens its page.
		connect(m_list, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
			if (!m_syncing)
				rowChosen(item);
		});
		connect(m_list, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
			if (!m_syncing && m_list->indexOfTopLevelItem(item) != currentIndex())
				rowChosen(item);
		});
		connect(&hub.session(), &ProjectSession::documentChanged, this, &PagesPanel::scheduleRefresh);
		connect(&hub.session(), &ProjectSession::commandFinished, this, [this](const QString& id) {
			if (id == QLatin1String("file.open") || id == QLatin1String("file.new") || id == QLatin1String("file.close"))
				scheduleRefresh();
		});
		refresh();
	}

	PagesPanel::~PagesPanel() = default;

	const std::vector<DocumentPage>& PagesPanel::pages()
	{
		if (m_dirty)
			refresh();
		return m_pages;
	}

	QString PagesPanel::title(int index)
	{
		pages();
		return index >= 0 && index < int(m_texts.size()) ? m_texts[std::size_t(index)].first : QString();
	}

	QString PagesPanel::kind(int index)
	{
		pages();
		return index >= 0 && index < int(m_texts.size()) ? m_texts[std::size_t(index)].second : QString();
	}

	int PagesPanel::indexOf(const Shown& shown)
	{
		const std::vector<DocumentPage>& all = pages();
		for (std::size_t index = 0; index < all.size(); ++index)
		{
			const DocumentPage& page = all[index];
			const bool found = page.report ? !shown.report.isEmpty() && page.report->name == shown.report && page.reportPage == shown.reportPage
										   : shown.report.isEmpty() && page.sheet != 0 && page.block == shown.block && page.sheet == shown.sheet;
			if (found)
				return int(index);
		}
		return -1;
	}

	void PagesPanel::setShown(const Shown& shown)
	{
		m_shown = shown;
		showCurrent(true);
	}

	void PagesPanel::scheduleRefresh()
	{
		m_dirty = true;
		if (isVisible())
			m_refreshTimer->start();
	}

	void PagesPanel::showEvent(QShowEvent* event)
	{
		QWidget::showEvent(event);
		if (m_dirty)
			m_refreshTimer->start();
	}

	void PagesPanel::refresh()
	{
		m_refreshTimer->stop();
		m_dirty = false;
		static const Project none;
		const Project& project = m_hub ? m_hub->session().context().project : none;
		m_pages = project.root.isNull() ? std::vector<DocumentPage>() : documentPages(project, uiLanguage(), true);
		m_texts.clear();
		const QString language = uiLanguage();
		for (const DocumentPage& page : m_pages)
		{
			if (page.report)
			{
				const int count = page.report->pageCount();
				const QString name = page.report->name;
				m_texts.emplace_back(count > 1 ? tr("%1 (%2/%3)").arg(name).arg(page.reportPage + 1).arg(count) : name, tr("Report"));
				continue;
			}
			const Definition* block = project.definition(page.block);
			QString sheetName;
			int number = 0;
			if (block)
				for (const Sheet& sheet : block->sheets())
				{
					++number;
					if (sheet.id() == page.sheet)
					{
						sheetName = sheet.name.isEmpty() ? tr("Sheet %1").arg(number) : sheet.name;
						break;
					}
				}
			if (!block || block->id() == project.root)
				m_texts.emplace_back(sheetName, tr("Sheet"));
			else
				m_texts.emplace_back(tr("%1 / %2").arg(localized(block->name, language), sheetName), tr("Block"));
		}

		m_syncing = true;
		m_list->clear();
		const int count = int(m_pages.size());
		for (int index = 0; index < count; ++index)
		{
			const auto& [title, kind] = m_texts[std::size_t(index)];
			QTreeWidgetItem* item = new QTreeWidgetItem(m_list, { QString::number(index + 1), title, kind });
			item->setTextAlignment(NumberColumn, Qt::AlignRight | Qt::AlignVCenter);
			const QString tip = tr("Page %1 of %2: %3 (%4)").arg(index + 1).arg(count).arg(title, kind);
			for (int column = NumberColumn; column <= KindColumn; ++column)
				item->setToolTip(column, tip);
		}
		m_syncing = false;
		showCurrent(false);	// pages() may rebuild while the hub asks for the enabled states
		emit refreshed();
	}

	void PagesPanel::showCurrent(bool refreshHub)
	{
		const int count = pageCount();
		const int index = currentIndex();
		m_syncing = true;
		QTreeWidgetItem* item = m_list->topLevelItem(index);
		m_list->setCurrentItem(item);
		if (item)
		{
			item->setSelected(true);
			m_list->scrollToItem(item);
		}
		else
			m_list->clearSelection();
		m_syncing = false;
		m_indicator->setText(index >= 0 ? tr("Page %1 of %2").arg(index + 1).arg(count) : tr("%n page(s)", nullptr, count));
		if (m_hub && refreshHub)
			m_hub->refresh();	// Previous and Next follow the shown page
	}

	void PagesPanel::rowChosen(QTreeWidgetItem* item)
	{
		const int index = item ? m_list->indexOfTopLevelItem(item) : -1;
		if (index >= 0 && !open(index))
			showCurrent(false);	// not opened: the row of the shown page again
	}

	bool PagesPanel::open(int index)
	{
		return m_opener && index >= 0 && index < pageCount() && m_opener(index);
	}

	ReportPageView::ReportPageView(const ProjectSession& session, QWidget* parent)
		: QWidget(parent)
		, m_session(session)
	{
		setObjectName(QStringLiteral("reportView"));
		setFocusPolicy(Qt::StrongFocus);
		setAttribute(Qt::WA_OpaquePaintEvent);
	}

	void ReportPageView::setPage(const DocumentPage& page, int number, int count)
	{
		m_page = page;
		m_number = number;
		m_count = count;
		update();
	}

	QString ReportPageView::reportName() const
	{
		return m_page.report ? m_page.report->name : QString();
	}

	bool ReportPageView::event(QEvent* event)
	{
		if (event->type() == QEvent::ShortcutOverride)
		{
			const QKeyEvent* key = static_cast<QKeyEvent*>(event);
			if ((key->key() == Qt::Key_PageUp || key->key() == Qt::Key_PageDown) && key->modifiers() == Qt::NoModifier)
			{
				event->accept();	// not view.up and view.down: they work on the sheet views
				return true;
			}
		}
		return QWidget::event(event);
	}

	void ReportPageView::keyPressEvent(QKeyEvent* event)
	{
		if (event->modifiers() == Qt::NoModifier && (event->key() == Qt::Key_PageUp || event->key() == Qt::Key_PageDown))
		{
			emit pageStep(event->key() == Qt::Key_PageUp ? -1 : 1);
			return;
		}
		QWidget::keyPressEvent(event);
	}

	void ReportPageView::wheelEvent(QWheelEvent* event)
	{
		m_wheel += event->angleDelta().y();
		constexpr int kNotch = 120;
		while (std::abs(m_wheel) >= kNotch)
		{
			const int step = m_wheel > 0 ? -1 : 1;	// the wheel turned away from the user goes back
			m_wheel += step * kNotch;
			emit pageStep(step);
		}
		event->accept();
	}

	void ReportPageView::paintEvent(QPaintEvent* event)
	{
		CS_UNUSED(event);
		QPainter painter(this);
		painter.fillRect(rect(), palette().color(QPalette::Window).darker(115));
		const QSizeF paper = m_page.paperMm;
		constexpr double kMargin = 12;	// pixels around the page
		if (!m_page.report || paper.isEmpty())
			return;
		const double scale = std::min((width() - 2 * kMargin) / paper.width(), (height() - 2 * kMargin) / paper.height());
		if (scale <= 0)
			return;
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setRenderHint(QPainter::TextAntialiasing);
		painter.translate((width() - paper.width() * scale) / 2, (height() - paper.height() * scale) / 2);
		paintPage(painter, m_session.context().project, m_page, scale, m_number, m_count, uiLanguage());
	}
}
