// @file PageNavigator.cpp
// @brief PageNavigator: the document's pages in the main window, the page commands and the title blocks' page numbers.
#include "ui/PageNavigator.h"
#include "commands/ProjectSession.h"
#include "model/SheetFormat.h"
#include "ui/ActionHub.h"
#include "ui/CentreArea.h"
#include "ui/CentreViews.h"
#include "ui/PagesPanel.h"
#include "ui/SheetView.h"
#include <QAction>
#include <QApplication>
#include <QTimer>

namespace CircuitSimulator
{
	namespace
	{
		QString iconPath(const char* id)
		{
			return QStringLiteral(":/icons/commands/") + QString::fromLatin1(id) + QStringLiteral(".svg");
		}

		CommandResult success()
		{
			return CommandResult();
		}

		constexpr const char* kHomeEnd[] = { "view.firstPage", "view.lastPage" };
	}

	PageNavigator::PageNavigator(ProjectSession& session, CentreViews& views)
		: m_session(session)
		, m_views(views)
	{
		connect(&m_views, &CentreViews::viewAdded, this, [this](SheetView* view) {
			schedulePageNumbers();
			if (m_hub)	// Home and End (T-157)
				for (const char* id : kHomeEnd)
					if (QAction* action = m_hub->action(QString::fromLatin1(id)))
						view->addAction(action);
		});
		connect(&m_views, &CentreViews::pageClosing, this, [this](QWidget* page) {
			if (page == m_reportView)
				m_reportView = nullptr;
		});
		connect(&m_views, &CentreViews::resetting, this, [this]() {
			if (m_reportView)
				m_views.closePage(m_reportView);	// T-157
		});
	}

	PageNavigator::~PageNavigator() = default;

	void PageNavigator::addCommands(CommandRegistry& registry, std::function<PageNavigator*()> navigator)
	{
		// English source texts; the action hub translates titles and descriptions (context "Commands").
		struct PageCommand
		{
			const char* id;
			const char* title;
			const char* description;
			QKeySequence key;
			int step;
		};
		const PageCommand commands[] = {
			{ "view.previousPage", QT_TRANSLATE_NOOP("Commands", "Previous Page"),
			  QT_TRANSLATE_NOOP("Commands", "Shows the page before the shown one in the document: a sheet, or a page of the BOM or wire list."),
			  QKeySequence(Qt::CTRL | Qt::Key_PageUp), -1 },
			{ "view.nextPage", QT_TRANSLATE_NOOP("Commands", "Next Page"),
			  QT_TRANSLATE_NOOP("Commands", "Shows the page after the shown one in the document: a sheet, or a page of the BOM or wire list."),
			  QKeySequence(Qt::CTRL | Qt::Key_PageDown), 1 },
			{ "view.firstPage", QT_TRANSLATE_NOOP("Commands", "First Page"), QT_TRANSLATE_NOOP("Commands", "Shows the first page of the document."),
			  QKeySequence(Qt::Key_Home), -2 },
			{ "view.lastPage", QT_TRANSLATE_NOOP("Commands", "Last Page"), QT_TRANSLATE_NOOP("Commands", "Shows the last page of the document."),
			  QKeySequence(Qt::Key_End), 2 },
		};
		for (const PageCommand& command : commands)
		{
			const int step = command.step;
			registry.add({ QString::fromLatin1(command.id), QString::fromLatin1(command.description), {}, CommandFlag::EditMode | CommandFlag::SimulationMode,
						   QString::fromLatin1(command.title), command.key, iconPath(command.id) },
						 [navigator, step](const CommandContext&) {
							 const PageNavigator* nav = navigator();
							 return nav && nav->pageTarget(step) >= 0;
						 },
						 [navigator, step](CommandContext&, const QVariantMap&) {
							 if (PageNavigator* nav = navigator())
							 {
								 const int target = nav->pageTarget(step);
								 if (target >= 0)
									 nav->showDocumentPage(target);
							 }
							 return success();
						 });
		}
	}

	void PageNavigator::setActionHub(ActionHub* hub)
	{
		m_hub = hub;
	}

	void PageNavigator::setPagesPanel(PagesPanel* pages)
	{
		m_pages = pages;
		m_pages->setOpener([this](int index) { return showDocumentPage(index); });
		connect(m_pages, &PagesPanel::refreshed, this, &PageNavigator::followPages, Qt::QueuedConnection);
	}

	void PageNavigator::installHomeEnd(QWidget& window)
	{
		for (const char* id : kHomeEnd)
			if (QAction* action = m_hub->action(QString::fromLatin1(id)))
			{
				window.removeAction(action);
				action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
				m_pages->addAction(action);
				for (SheetView* view : m_views.views())
					view->addAction(action);
			}
	}

	void PageNavigator::shutDown()
	{
		m_destroying = true;	// T-166: the destruction may run queued calls (page numbers)
		if (m_pages)
			disconnect(m_pages, nullptr, this, nullptr);
	}

	ReportPageView* PageNavigator::reportView() const
	{
		return m_reportView;
	}

	int PageNavigator::pageTarget(int step) const
	{
		const int count = m_pages ? m_pages->pageCount() : 0;
		if (count == 0)
			return -1;
		const int current = m_pages->currentIndex();
		int target = 0;
		if (step == -2)
			target = 0;
		else if (step == 2)
			target = count - 1;
		else if (current < 0)
			target = step > 0 ? 0 : count - 1;	// no page shown: Next starts at the first, Previous at the last
		else
			target = current + step;
		return target < 0 || target >= count || target == current ? -1 : target;
	}

	bool PageNavigator::showDocumentPage(int index)
	{
		if (!m_pages || index < 0 || index >= m_pages->pageCount())
			return false;
		const int count = m_pages->pageCount();
		const DocumentPage page = m_pages->pages()[std::size_t(index)];
		// A row chosen in the Pages panel keeps the focus there, so the keyboard can walk on.
		QPointer<QWidget> focus = QApplication::focusWidget();
		const bool keepFocus = focus && m_pages->isAncestorOf(focus);
		if (page.report)
		{
			if (!m_reportView)
			{
				m_reportView = new ReportPageView(m_session, &m_views.centre());
				m_reportView->addActions({ m_hub->action(QStringLiteral("view.firstPage")), m_hub->action(QStringLiteral("view.lastPage")) });
				connect(m_reportView, &ReportPageView::pageStep, this, [this](int step) {
					const int target = pageTarget(step);
					if (target >= 0)
						showDocumentPage(target);
				});
				m_views.addCentreTab(m_reportView, m_pages->title(index));
			}
			m_reportView->setPage(page, index + 1, count);
			m_views.centre().setTitle(m_reportView, m_pages->title(index));
			m_views.centre().showPage(m_reportView);
			m_views.setActivePage(m_reportView);
			m_reportView->setFocus(Qt::OtherFocusReason);
		}
		else
		{
			// The view that shows the sheet already, else the current sheet view moves there (one history step).
			SheetView* view = m_views.viewShowing(nullptr, page.block, page.sheet, {}, false);
			if (!view)
			{
				view = m_views.currentView();
				view->setLocation(page.block, page.sheet, true);
				m_session.setLocation(page.block, page.sheet, view->instancePath());	// the current view's location
				m_views.updateTabs();
			}
			m_views.activateView(*view);
		}
		updateShownPage();
		if (keepFocus && focus)
			focus->setFocus(Qt::OtherFocusReason);
		return true;
	}

	void PageNavigator::updateShownPage()
	{
		if (!m_pages)
			return;
		PagesPanel::Shown shown;
		if (m_reportView && m_views.activePage() == m_reportView)
		{
			shown.report = m_reportView->reportName();
			shown.reportPage = m_reportView->page().reportPage;
		}
		else if (SheetView* view = qobject_cast<SheetView*>(m_views.activePage()))
		{
			shown.block = view->block();
			shown.sheet = view->sheet();
		}
		m_pages->setShown(shown);
	}

	void PageNavigator::followPages()
	{
		// The report view shows its page as rebuilt (renamed sheets, another page count); a page that went closes it.
		if (m_reportView)
		{
			PagesPanel::Shown shown;
			shown.report = m_reportView->reportName();
			shown.reportPage = m_reportView->page().reportPage;
			const int index = m_pages->indexOf(shown);
			if (index < 0)
				m_views.closePage(m_reportView);
			else
			{
				m_reportView->setPage(m_pages->pages()[std::size_t(index)], index + 1, m_pages->pageCount());
				m_views.centre().setTitle(m_reportView, m_pages->title(index));
			}
		}
		updateShownPage();
		updatePageNumbers();
	}

	void PageNavigator::schedulePageNumbers()
	{
		if (m_pageNumbersPending || m_destroying)
			return;
		m_pageNumbersPending = true;
		QTimer::singleShot(0, this, [this]() {
			m_pageNumbersPending = false;
			updatePageNumbers();
		});
	}

	void PageNavigator::updatePageNumbers()
	{
		if (!m_pages || m_destroying)
			return;
		const Project& project = m_session.context().project;
		for (SheetView* view : m_views.views())
		{
			int number = 0;
			int count = 0;
			// Only a sheet with paper shows a title block; the others do not make the pages rebuild.
			if (project.definition(view->block()) && sheetLayout(project, view->block(), view->sheet()).hasPaper())
			{
				PagesPanel::Shown shown;
				shown.block = view->block();
				shown.sheet = view->sheet();
				const int index = m_pages->indexOf(shown);
				if (index >= 0)
				{
					number = index + 1;
					count = m_pages->pageCount();
				}
			}
			view->setDocumentPage(number, count);
		}
	}
}
