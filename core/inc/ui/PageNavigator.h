// @file PageNavigator.h
// @brief The document's pages in the main window (T-157, T-166, T-226): opening a page (a sheet in a view, a report
// page in the report view), the page commands, Home and End, the Pages panel's shown row and the title blocks' page
// numbers.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/CommandRegistry.h"
#include <QObject>
#include <QPointer>
#include <functional>

class QWidget;

namespace CircuitSimulator
{
	class ActionHub;
	class CentreViews;
	class PagesPanel;
	class ProjectSession;
	class ReportPageView;
	class SheetView;

	// Made right after CentreViews and before its first view: it follows the views' tabs (Home and End on each new
	// view, the page numbers) and clears the report view when its tab closes (CentreViews::pageClosing) or the project
	// is replaced (CentreViews::resetting). Without a Pages panel (setPagesPanel) there are no pages.
	// Pages (T-157): the Pages panel "dock.pages" (PagesPanel; view.panel.pages, View tab group Panels) lists the
	// document's pages. showDocumentPage() opens a page: a sheet in the view that shows it already, else in the current
	// sheet view (its history gets a step; fitted), a report page in the one report view "reportView" (ReportPageView,
	// a centre tab titled like the page's row). The panel's row follows the active centre tab. view.previousPage
	// (Ctrl+Page Up), view.nextPage (Ctrl+Page Down), view.firstPage (Home) and view.lastPage (End) open the page
	// before, after, the first and the last (View tab group Pages: Previous and Next); each is disabled where it would
	// not move. Home and End work only with the focus in a sheet view, the report view or the Pages panel (plain Page
	// Up and Page Down stay view.up and view.down; in the report view they page).
	class CIRCUIT_SIMULATOR_API PageNavigator : public QObject
	{
		Q_OBJECT

	public:
		PageNavigator(ProjectSession& session, CentreViews& views);
		~PageNavigator() override;

		// view.previousPage, view.nextPage, view.firstPage and view.lastPage; each disabled where it would not move.
		static void addCommands(CommandRegistry& registry, std::function<PageNavigator*()> navigator);

		// Home and End (Key_Home, Key_End: view.firstPage, view.lastPage; null hub: none).
		void setActionHub(ActionHub* hub);
		// The Pages panel: its opener and its rebuilds (followed in the next event loop pass).
		void setPagesPanel(PagesPanel* pages);
		// Home and End only where they cannot mean anything else: taken off `window` (a window shortcut after
		// QWidget::addActions), onto the sheet views, the report view and the Pages panel.
		void installHomeEnd(QWidget& window);
		// The window is being destroyed: no page numbers any more; the Pages panel's signals disconnected.
		void shutDown();

		// The report view (a centre tab); null while no report page was opened.
		ReportPageView* reportView() const;
		// Opens page `index` (0-based) of the document (PagesPanel::pages()): a sheet in the view that shows it already,
		// else in the current sheet view (one history step), a report page in the report view; false for no such page.
		// A row chosen in the Pages panel keeps the focus there.
		bool showDocumentPage(int index);
		// The page view.previousPage, view.nextPage, view.firstPage or view.lastPage (`step` -1, 1, -2, 2) opens; -1 none.
		int pageTarget(int step) const;
		// The Pages panel's row follows the active centre tab.
		void updateShownPage();
		// The title block's page (T-166): every sheet view gets its sheet's page in the document from the Pages panel
		// (SheetView::setDocumentPage), when its sheet has a format with paper; schedulePageNumbers() does it once in
		// the next event loop pass (document changes, moves, a rebuild of the pages).
		void schedulePageNumbers();
		void updatePageNumbers();

	private:
		// The report view shows its page as rebuilt; a page that went closes it.
		void followPages();

		ProjectSession& m_session;
		CentreViews& m_views;
		ActionHub* m_hub = nullptr;
		PagesPanel* m_pages = nullptr;
		QPointer<ReportPageView> m_reportView;
		bool m_pageNumbersPending = false;
		bool m_destroying = false;	// shutDown
	};
}
