// @file TST_pagesPanel.h
// @brief The Pages panel (T-157): it lists every page of the document (sheets, block sheets, BOM and wire list) with
// number, title and kind; a click on a row opens that page (the current sheet view moves there, a report page opens
// in the report view); the selected row and "Page n of N" follow the shown page through Next/Previous/First/Last, a
// tab switch, the wheel over the report view and the keyboard in the list. Home and End are no window-wide
// shortcuts. The sheet views' title blocks number their pages as the panel does (T-166). No sleeps; synthetic input only.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ExampleHelpers.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QDockWidget>
#include <QLabel>
#include <QTreeWidget>

namespace PagesPanelTestHelpers
{
	using namespace CircuitSimulator;

	// Shows the panel and opens `example`; the panel's list is up to date.
	inline bool openWithPanel(MainWindow& window, const QString& example)
	{
		if (!window.session().run(QStringLiteral("view.panel.pages"), { { "visible", true } }).ok)
			return false;
		if (!ExampleTestHelpers::openExample(window, example))
			return false;
		QApplication::processEvents();
		window.pagesPanel().refresh();
		return true;
	}

	// The selected (current) row; -1 when none.
	inline int highlighted(PagesPanel& panel)
	{
		QTreeWidgetItem* item = panel.list().currentItem();
		return item && item->isSelected() ? panel.list().indexOfTopLevelItem(item) : -1;
	}

	inline QString cell(PagesPanel& panel, int row, int column)
	{
		QTreeWidgetItem* item = panel.list().topLevelItem(row);
		return item ? item->text(column) : QString();
	}

	// The current sheet view shows `page`'s sheet and is the active centre tab.
	inline bool showsSheet(MainWindow& window, const DocumentPage& page)
	{
		return window.activePage() == &window.sheetView() && window.sheetView().block() == page.block && window.sheetView().sheet() == page.sheet;
	}

	inline bool run(MainWindow& window, const char* command)
	{
		const bool ok = window.actionHub().run(QString::fromLatin1(command)).ok;
		QApplication::processEvents();
		return ok;
	}
}

class TST_pagesPanel : public UnitTest::Test
{
	TEST_CLASS(TST_pagesPanel)
public:
	TST_pagesPanel()
		: Test("TST_pagesPanel")
	{
		ADD_TEST(TST_pagesPanel::listsDocumentPages);
		ADD_TEST(TST_pagesPanel::clickOpensPage);
		ADD_TEST(TST_pagesPanel::highlightFollowsPaging);
		ADD_TEST(TST_pagesPanel::titleBlockPageFollowsDocument);
	}

private:
	// T-166: the title block of a sheet view shows its page in the document, numbered as the Pages panel numbers it
	// ("Page n of N" over all pages, reports included), also while the panel is hidden: the documentation example's
	// sheets are pages 1 to 3 of 6, the view follows the panel's paging; a new sheet makes 7 pages; a count of 0 is no
	// page.
	TEST_FUNCTION(titleBlockPageFollowsDocument)
	{
		TEST_START;
		using namespace PagesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(UnitTest::Gui::find<QDockWidget>("dock.pages")->isHidden());
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("stardelta-doc")));
		QApplication::processEvents();
		QApplication::processEvents();
		SheetView& view = window.sheetView();
		TEST_COMPARE(view.documentPageNumber(), 1);
		TEST_COMPARE(view.documentPageCount(), 6);
		TEST_COMPARE(window.pagesPanel().pageCount(), 6);
		for (int index = 1; index < 3; ++index)
		{
			TEST_ASSERT(window.pagesPanel().open(index));
			QApplication::processEvents();
			QApplication::processEvents();
			TEST_COMPARE(window.sheetView().documentPageNumber(), index + 1);
			TEST_COMPARE(window.sheetView().documentPageCount(), 6);
		}
		TEST_ASSERT(window.pagesPanel().open(0));
		QApplication::processEvents();
		QApplication::processEvents();
		TEST_COMPARE(window.sheetView().documentPageNumber(), 1);

		// A new sheet of the root: page 4 of 7, the reports move on; the shown sheet stays page 1, now of 7.
		TEST_ASSERT(window.session().run(QStringLiteral("sheet.add"), { { "name", QStringLiteral("Extra") } }).ok);
		QApplication::processEvents();
		QApplication::processEvents();
		TEST_COMPARE(window.pagesPanel().pageCount(), 7);
		const SheetView& current = window.sheetView();
		const Sheet* shown = window.session().context().project.definition(current.block())->sheet(current.sheet());
		TEST_ASSERT(shown != nullptr);
		if (!shown)
			return;
		TEST_COMPARE(current.documentPageNumber(), shown->name == QLatin1String("Extra") ? 4 : 1);
		TEST_COMPARE(current.documentPageCount(), 7);

		// The view's setter: a count of 0 is no page.
		window.sheetView().setDocumentPage(3, 0);
		TEST_COMPARE(window.sheetView().documentPageNumber(), 0);
		TEST_COMPARE(window.sheetView().documentPageCount(), 0);
	}

	// The documentation example: 3 sheets, BOM and wire list, one row each in document order with number, title and
	// kind; the nested example lists its block sheets as "<block> / <sheet>".
	TEST_FUNCTION(listsDocumentPages)
	{
		TEST_START;
		using namespace PagesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(UnitTest::Gui::find<QDockWidget>("dock.pages")->isHidden());	// no restoreLayout in tests
		TEST_ASSERT(openWithPanel(window, QStringLiteral("stardelta-doc")));
		PagesPanel& panel = window.pagesPanel();
		const Project& project = window.session().context().project;
		const std::vector<DocumentPage> expected = documentPages(project, uiLanguage(), true);
		TEST_COMPARE(int(expected.size()), 6);
		TEST_COMPARE(panel.list().topLevelItemCount(), 6);
		const QStringList titles = { "Power", "Control", "Lamps" };
		for (int row = 0; row < 6; ++row)
		{
			TEST_COMPARE(cell(panel, row, PagesPanel::NumberColumn), QString::number(row + 1));
			TEST_COMPARE(cell(panel, row, PagesPanel::KindColumn), row < 3 ? QStringLiteral("Sheet") : QStringLiteral("Report"));
			if (row < 3)
				TEST_COMPARE(cell(panel, row, PagesPanel::TitleColumn), titles[row]);
		}
		for (int row = 3; row < 6; ++row)	// the report name; a report of several pages adds "(page/pages)"
			TEST_ASSERT(cell(panel, row, PagesPanel::TitleColumn).startsWith(expected[std::size_t(row)].report->name));
		TEST_COMPARE(highlighted(panel), 0);	// the Power sheet is shown
		TEST_COMPARE(panel.indicator().text(), QStringLiteral("Page 1 of 6"));

		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("nested")));
		QApplication::processEvents();
		panel.refresh();
		const Project& nested = window.session().context().project;
		const std::vector<DocumentPage> nestedPages = documentPages(nested, uiLanguage(), true);
		TEST_ASSERT(int(nestedPages.size()) > int(nested.definition(nested.root)->sheets().size()));
		TEST_COMPARE(panel.list().topLevelItemCount(), int(nestedPages.size()));
		int blockRows = 0;
		for (int row = 0; row < panel.list().topLevelItemCount(); ++row)
			if (cell(panel, row, PagesPanel::KindColumn) == QLatin1String("Block"))
			{
				++blockRows;
				TEST_ASSERT(cell(panel, row, PagesPanel::TitleColumn).contains(QStringLiteral(" / ")));
			}
		TEST_ASSERT(blockRows > 0);
	}

	// A click on a row opens its page: a sheet in the current view (no new tab), a report page in the report view.
	TEST_FUNCTION(clickOpensPage)
	{
		TEST_START;
		using namespace PagesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openWithPanel(window, QStringLiteral("stardelta-doc")));
		PagesPanel& panel = window.pagesPanel();
		const std::vector<DocumentPage> pages = panel.pages();
		TEST_ASSERT(pages.size() == 6);
		if (pages.size() != 6)
			return;

		TEST_ASSERT(UnitTest::Gui::clickCell(&panel.list(), 1, PagesPanel::TitleColumn));
		QApplication::processEvents();
		TEST_ASSERT(showsSheet(window, pages[1]));
		TEST_COMPARE(int(window.sheetViews().size()), 1);
		TEST_COMPARE(highlighted(panel), 1);
		TEST_COMPARE(panel.indicator().text(), QStringLiteral("Page 2 of 6"));

		TEST_ASSERT(UnitTest::Gui::clickCell(&panel.list(), 3, PagesPanel::TitleColumn));
		QApplication::processEvents();
		ReportPageView* report = window.reportView();
		TEST_ASSERT(report != nullptr && report->isVisible());
		if (!report)
			return;
		TEST_COMPARE(window.activePage(), static_cast<QWidget*>(report));
		TEST_COMPARE(report->number(), 4);
		TEST_COMPARE(report->reportName(), pages[3].report->name);
		TEST_COMPARE(highlighted(panel), 3);

		TEST_ASSERT(UnitTest::Gui::clickCell(&panel.list(), 0, PagesPanel::TitleColumn));
		QApplication::processEvents();
		TEST_ASSERT(showsSheet(window, pages[0]));
		TEST_COMPARE(int(window.sheetViews().size()), 1);
		TEST_COMPARE(highlighted(panel), 0);
		window.sheetView().back();	// the view's history has the steps
		TEST_COMPARE(window.sheetView().sheet(), pages[1].sheet);
	}

	// The selected row follows the shown page: Next, Last, a tab switch, the wheel over the report view (scrolling
	// through the pages), First, and the arrow keys in the list (the focus stays in the list).
	TEST_FUNCTION(highlightFollowsPaging)
	{
		TEST_START;
		using namespace PagesPanelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openWithPanel(window, QStringLiteral("stardelta-doc")));
		PagesPanel& panel = window.pagesPanel();
		const std::vector<DocumentPage> pages = panel.pages();
		TEST_ASSERT(pages.size() == 6);
		if (pages.size() != 6)
			return;
		ActionHub& hub = window.actionHub();
		TEST_ASSERT(!hub.action(QStringLiteral("view.previousPage"))->isEnabled());	// on the first page
		TEST_ASSERT(hub.action(QStringLiteral("view.nextPage"))->isEnabled());
		TEST_COMPARE(hub.action(QStringLiteral("view.nextPage"))->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_PageDown));

		TEST_ASSERT(run(window, "view.nextPage"));
		TEST_ASSERT(showsSheet(window, pages[1]));
		TEST_COMPARE(highlighted(panel), 1);

		// Another tab: the Lamps sheet in a new view, then back to the first one.
		SheetView* first = &window.sheetView();
		SheetView* lamps = window.showLocation(pages[2].block, pages[2].sheet);
		QApplication::processEvents();
		TEST_ASSERT(lamps != nullptr && lamps != first);
		TEST_COMPARE(highlighted(panel), 2);
		window.activateView(*first);
		QApplication::processEvents();
		TEST_COMPARE(highlighted(panel), 1);

		TEST_ASSERT(run(window, "view.lastPage"));
		TEST_ASSERT(window.reportView() != nullptr);
		if (!window.reportView())
			return;
		TEST_COMPARE(highlighted(panel), 5);
		TEST_COMPARE(panel.indicator().text(), QStringLiteral("Page 6 of 6"));
		TEST_ASSERT(!hub.action(QStringLiteral("view.nextPage"))->isEnabled());
		TEST_ASSERT(UnitTest::Gui::wheel(window.reportView(), 1));	// away from the user: back
		QApplication::processEvents();
		TEST_COMPARE(highlighted(panel), 4);
		TEST_COMPARE(window.reportView()->number(), 5);
		TEST_ASSERT(UnitTest::Gui::wheel(window.reportView(), -1));
		QApplication::processEvents();
		TEST_COMPARE(highlighted(panel), 5);
		TEST_ASSERT(UnitTest::Gui::keyClick(window.reportView(), Qt::Key_PageUp));
		QApplication::processEvents();
		TEST_COMPARE(highlighted(panel), 4);

		TEST_ASSERT(run(window, "view.firstPage"));
		TEST_COMPARE(highlighted(panel), 0);
		TEST_ASSERT(window.sheetView().sheet() == pages[0].sheet);

		// The keyboard in the list opens the next row; the focus stays in the list.
		panel.list().setFocus(Qt::OtherFocusReason);
		TEST_ASSERT(UnitTest::Gui::keyClick(&panel.list(), Qt::Key_Down));
		QApplication::processEvents();
		TEST_COMPARE(highlighted(panel), 1);
		TEST_ASSERT(window.sheetView().sheet() == pages[1].sheet);
		TEST_COMPARE(window.focusWidget(), static_cast<QWidget*>(&panel.list()));

		// Home and End only in the sheet views, the report view and the panel, not window-wide.
		for (const char* id : { "view.firstPage", "view.lastPage" })
		{
			QAction* action = hub.action(QString::fromLatin1(id));
			TEST_COMPARE(action->shortcutContext(), Qt::WidgetWithChildrenShortcut);
			TEST_ASSERT(!window.actions().contains(action));
			TEST_ASSERT(window.sheetView().actions().contains(action) && panel.actions().contains(action));
		}
	}
};

TEST_INSTANTIATE(TST_pagesPanel);
