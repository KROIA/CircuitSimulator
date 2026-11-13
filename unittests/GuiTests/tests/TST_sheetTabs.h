// @file TST_sheetTabs.h
// @brief Sheet tabs and split view (T-065): two tabs on two sheets keep their own selections; undo of an edit made in
// tab 2 while tab 1 is current makes tab 2 current; ProjectSession::locationChanged activates or opens a tab;
// view.split puts two views side by side that both repaint on a simulation frame; view.closeTab keeps the last tab;
// the open tabs come back per project id. T-126: the tabs are plain tab groups (QTabWidget) in nested splitters;
// view.splitDown, the tab menu (close, close others, split right/down, move to the other group), the empty group's
// collapse and addCentreTab.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QApplication>
#include <QDir>
#include <QTabWidget>
#include <QEvent>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QSplitter>
#include <QTemporaryDir>

namespace SheetTabsTestHelpers
{
	using namespace CircuitSimulator;

	// The latch example with a second, empty sheet in its root block, saved to `path`; the second sheet's id.
	inline Id saveTwoSheetProject(const QString& path, QUuid* root, Id* firstSheet)
	{
		Project project;
		Diagnostic problem;
		if (!loadProject(QStringLiteral(":/examples/latch.csim"), project, problem))
			return 0;
		Definition* block = project.definition(project.root);
		if (!block || block->sheets().empty())
			return 0;
		*root = project.root;
		*firstSheet = block->sheets().front().id();
		const Id second = block->addSheet(QStringLiteral("Second"));
		return saveProject(path, project, problem, false) ? second : 0;
	}

	// Triggers the action `name` ("close", "splitDown", ...) of `page`'s tab menu; false when disabled or missing.
	inline bool menuAction(CentreArea& area, QWidget* page, const char* name)
	{
		QMenu* menu = area.createMenu(page, &area);
		QAction* action = menu->findChild<QAction*>(QStringLiteral("tabGroup.menu.") + QString::fromLatin1(name));
		const bool run = action && action->isEnabled();
		if (run)
			action->trigger();
		delete menu;
		QApplication::processEvents();
		return run;
	}

	// Counts the paint events of a widget.
	class PaintCounter : public QObject
	{
	public:
		int paints = 0;

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override
		{
			if (event->type() == QEvent::Paint)
				++paints;
			return QObject::eventFilter(watched, event);
		}
	};
}

class TST_sheetTabs : public UnitTest::Test
{
	TEST_CLASS(TST_sheetTabs)
public:
	TST_sheetTabs()
		: Test("TST_sheetTabs")
	{
		ADD_TEST(TST_sheetTabs::separateSelections);
		ADD_TEST(TST_sheetTabs::undoActivatesTab);
		ADD_TEST(TST_sheetTabs::splitRepaints);
		ADD_TEST(TST_sheetTabs::tabsRestored);
		ADD_TEST(TST_sheetTabs::tabGroups);
	}

private:
	TEST_FUNCTION(separateSelections)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SheetTabsTestHelpers;

		QTemporaryDir folder;
		const QString path = QDir(folder.path()).filePath(QStringLiteral("tabs.csim"));
		QUuid root;
		Id first = 0;
		const Id second = saveTwoSheetProject(path, &root, &first);
		TEST_ASSERT(second != 0);

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		SheetView& tab1 = window.sheetView();
		TEST_ASSERT(UnitTest::Gui::find<SheetView>("sheetView.1") == &tab1);
		TEST_ASSERT(tab1.block() == root && tab1.sheet() == first);
		TEST_ASSERT(window.sheetViews().size() == 1);
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.closeTab")));	// the last tab stays

		// A part on sheet 1 selected in tab 1.
		const Definition* block = session.context().project.definition(root);
		TEST_ASSERT(block && !block->sheet(first)->instances().empty());
		const Id part1 = block->sheet(first)->instances().front().id();
		session.setSelection({ part1 });

		// Tab 2 on sheet 2, tabbed with tab 1; it becomes current with its own (empty) selection.
		SheetView* tab2 = window.showLocation(root, second);
		QApplication::processEvents();
		TEST_ASSERT(tab2 && tab2 != &tab1 && &window.sheetView() == tab2);
		TEST_COMPARE(tab2->objectName(), QStringLiteral("sheetView.2"));
		// Plain document tabs (T-126): one group holds both views.
		QTabWidget* group = window.centreArea().groupOf(&tab1);
		TEST_ASSERT(group && group == window.centreArea().groupOf(tab2) && group->documentMode());
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("sheetTab.1") == nullptr);
		TEST_ASSERT(session.context().block == root && session.context().sheet == second);
		TEST_ASSERT(session.context().selection.empty());
		TEST_ASSERT(session.isEnabled(QStringLiteral("view.closeTab")));

		// A part placed in tab 2 goes to sheet 2 and is selected there.
		const CommandResult placed = window.actionHub().run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 10 }, { "y", 10 } });
		TEST_ASSERT(placed.ok);
		const Id part2 = Id(placed.data.toULongLong());
		block = session.context().project.definition(root);
		TEST_ASSERT(block->sheet(second)->instances().size() == 1 && block->sheet(second)->instances().front().id() == part2);
		session.setSelection({ part2 });

		// Back to tab 1: its selection and sheet are the session's again; tab 2 keeps its own.
		window.activateView(tab1);
		TEST_ASSERT(&window.sheetView() == &tab1);
		TEST_ASSERT(session.context().sheet == first);
		TEST_ASSERT(session.context().selection == std::vector<Id>{ part1 });
		TEST_ASSERT(tab1.selection() == std::vector<Id>{ part1 });
		TEST_ASSERT(tab2->selection() == std::vector<Id>{ part2 });
		window.activateView(*tab2);
		TEST_ASSERT(session.context().sheet == second);
		TEST_ASSERT(session.context().selection == std::vector<Id>{ part2 });
		TEST_ASSERT(tab1.selection() == std::vector<Id>{ part1 });

		// Each view keeps its own zoom.
		tab2->setZoom(2, QPointF());
		TEST_ASSERT(tab1.zoom() != tab2->zoom());

		// view.closeTab closes the current tab; the last one stays.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.closeTab")).ok);
		TEST_ASSERT(window.sheetViews().size() == 1 && &window.sheetView() == &tab1);
		TEST_ASSERT(session.context().sheet == first && session.context().selection == std::vector<Id>{ part1 });
		TEST_ASSERT(UnitTest::Gui::find<SheetView>("sheetView.2") == nullptr);
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("view.closeTab")).ok);
		TEST_ASSERT(window.sheetViews().size() == 1);
	}

	TEST_FUNCTION(undoActivatesTab)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SheetTabsTestHelpers;

		QTemporaryDir folder;
		const QString path = QDir(folder.path()).filePath(QStringLiteral("tabs.csim"));
		QUuid root;
		Id first = 0;
		const Id second = saveTwoSheetProject(path, &root, &first);
		TEST_ASSERT(second != 0);

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		SheetView& tab1 = window.sheetView();
		const Id part1 = session.context().project.definition(root)->sheet(first)->instances().front().id();
		session.setSelection({ part1 });
		SheetView* tab2 = window.showLocation(root, second);
		TEST_ASSERT(tab2 && &window.sheetView() == tab2);

		// An edit in tab 2, then tab 1 is current: undo goes back to tab 2.
		const CommandResult placed = window.actionHub().run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 10 }, { "y", 10 } });
		TEST_ASSERT(placed.ok);
		session.setSelection({ Id(placed.data.toULongLong()) });
		window.activateView(tab1);
		TEST_ASSERT(&window.sheetView() == &tab1 && session.context().sheet == first);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		QApplication::processEvents();
		TEST_ASSERT_M(&window.sheetView() == tab2, "undo makes the tab of the edit current");
		TEST_ASSERT(session.context().block == root && session.context().sheet == second);
		TEST_ASSERT(session.context().project.definition(root)->sheet(second)->instances().empty());
		TEST_ASSERT_M(session.context().selection.empty(), "the removed part left the selection");
		TEST_ASSERT(tab1.selection() == std::vector<Id>{ part1 });
		TEST_ASSERT(window.sheetViews().size() == 2);

		// Redo from tab 1 again: tab 2.
		window.activateView(tab1);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(&window.sheetView() == tab2);

		// locationChanged (T-064 emits it after view.open, undo and redo): the tab showing the location becomes
		// current; a location without a tab opens one.
		window.activateView(tab1);
		emit session.locationChanged(root, second, {});
		TEST_ASSERT(&window.sheetView() == tab2);
		emit session.locationChanged(root, first, {});
		TEST_ASSERT(&window.sheetView() == &tab1);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.closeTab")).ok);	// tab 1 goes
		TEST_ASSERT(&window.sheetView() == tab2 && window.sheetViews().size() == 1);
		emit session.locationChanged(root, first, {});
		TEST_ASSERT(window.sheetViews().size() == 2);
		SheetView* tab3 = &window.sheetView();
		TEST_ASSERT(tab3 != tab2 && tab3->block() == root && tab3->sheet() == first);
		TEST_COMPARE(tab3->objectName(), QStringLiteral("sheetView.3"));
		TEST_ASSERT(session.context().sheet == first);

		// A new project keeps one tab, the first view, on the new root.
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		TEST_ASSERT(window.sheetViews().size() == 1);
		TEST_ASSERT(window.sheetView().block() == session.context().project.root);
	}

	TEST_FUNCTION(splitRepaints)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SheetTabsTestHelpers;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.split")));	// no project
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("ribbon.view.split") != nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("ribbon.view.closeTab") != nullptr);

		SheetView* left = &window.sheetView();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.split")).ok);
		QApplication::processEvents();
		TEST_ASSERT(window.sheetViews().size() == 2);
		SheetView* right = &window.sheetView();
		TEST_ASSERT(right != left);
		TEST_ASSERT(right->block() == left->block() && right->sheet() == left->sheet());
		QTabWidget* leftGroup = window.centreArea().groupOf(left);
		QTabWidget* rightGroup = window.centreArea().groupOf(right);
		TEST_ASSERT(leftGroup && rightGroup && leftGroup != rightGroup);
		TEST_ASSERT(left->isVisible() && right->isVisible());
		const QPoint leftAt = left->mapTo(&window, QPoint(0, 0));
		const QPoint rightAt = right->mapTo(&window, QPoint(0, 0));
		TEST_ASSERT_M(leftAt.x() + left->width() <= rightAt.x(), "side by side");
		TEST_COMPARE(leftAt.y(), rightAt.y());
		TEST_ASSERT_M(left->width() > 100 && right->width() > 100 && left->height() > 100, QStringLiteral("sizes %1x%2 %3x%4 area %5x%6").arg(left->width()).arg(left->height()).arg(right->width()).arg(right->height()).arg(window.centreArea().width()).arg(window.centreArea().height()).toStdString());

		// Both views repaint on every frame.
		PaintCounter leftPaints;
		PaintCounter rightPaints;
		left->installEventFilter(&leftPaints);
		right->installEventFilter(&rightPaints);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		TEST_ASSERT(left->frame() && right->frame());
		TEST_ASSERT(&left->tool() == &right->tool());	// both operate
		leftPaints.paints = 0;
		rightPaints.paints = 0;
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		QApplication::processEvents();
		TEST_ASSERT(left->frame() && right->frame() && left->frame()->time > 0 && left->frame() == right->frame());
		TEST_ASSERT_M(leftPaints.paints > 0 && rightPaints.paints > 0, "both views repainted");
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(!left->frame() && !right->frame());
		left->removeEventFilter(&leftPaints);
		right->removeEventFilter(&rightPaints);
	}

	TEST_FUNCTION(tabsRestored)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SheetTabsTestHelpers;

		QTemporaryDir folder;
		const QString path = QDir(folder.path()).filePath(QStringLiteral("tabs.csim"));
		QUuid root;
		Id first = 0;
		const Id second = saveTwoSheetProject(path, &root, &first);
		TEST_ASSERT(second != 0);
		{
			MainWindow window;
			window.restoreLayout();	// saves the layout and the tabs on close
			TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
			TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", path } }).ok);
			TEST_ASSERT(window.showLocation(root, second) != nullptr);
			TEST_ASSERT(window.close());
		}
		MainWindow window;
		window.restoreLayout();
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", path } }).ok);
		TEST_ASSERT(window.sheetViews().size() == 2);
		TEST_ASSERT(window.sheetViews().front()->sheet() == first);
		TEST_ASSERT(window.sheetView().sheet() == second && window.session().context().sheet == second);
	}

	TEST_FUNCTION(tabGroups)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SheetTabsTestHelpers;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		CentreArea& area = window.centreArea();
		TEST_COMPARE(area.objectName(), QStringLiteral("centreArea"));
		TEST_ASSERT(area.groups().size() == 1);
		QTabWidget* first = area.groups().front();
		TEST_ASSERT(first->documentMode() && first->tabsClosable() && first->isMovable());
		TEST_ASSERT(first->objectName().startsWith(QStringLiteral("tabGroup.")));
		SheetView* top = &window.sheetView();
		TEST_ASSERT(!area.isClosable(top));	// the last view stays
		TEST_ASSERT(!menuAction(area, top, "close"));
		TEST_ASSERT(!menuAction(area, top, "moveToOther"));	// one group

		// view.splitDown: a new group below.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.splitDown")).ok);
		QApplication::processEvents();
		SheetView* bottom = &window.sheetView();
		TEST_ASSERT(bottom != top && area.groups().size() == 2);
		TEST_ASSERT(area.groupOf(bottom) != area.groupOf(top));
		TEST_ASSERT_M(top->mapTo(&window, QPoint(0, 0)).y() + top->height() <= bottom->mapTo(&window, QPoint(0, 0)).y(), "one below the other");
		TEST_ASSERT(area.isClosable(top) && area.isClosable(bottom));

		// Split right from the bottom group's menu: the bottom row gets a splitter of its own.
		TEST_ASSERT(menuAction(area, bottom, "splitRight"));
		SheetView* right = &window.sheetView();
		TEST_ASSERT(right != bottom && area.groups().size() == 3 && window.sheetViews().size() == 3);
		TEST_ASSERT(area.groups()[1] == area.groupOf(bottom) && area.groups()[2] == area.groupOf(right));
		const QPoint bottomAt = bottom->mapTo(&window, QPoint(0, 0));
		const QPoint rightAt = right->mapTo(&window, QPoint(0, 0));
		TEST_ASSERT_M(bottomAt.x() + bottom->width() <= rightAt.x() && bottomAt.y() == rightAt.y(), "side by side below");

		// Move to the other group: the right view goes to the next group (cyclic: the first); its group goes.
		TEST_ASSERT(menuAction(area, right, "moveToOther"));
		TEST_ASSERT(area.groups().size() == 2 && area.groupOf(right) == area.groupOf(top));
		TEST_ASSERT(area.pages(area.groupOf(top)).size() == 2);
		TEST_ASSERT(&window.sheetView() == right);

		// Close others in the top group: top goes, right stays. Close on the bottom view: its group collapses.
		TEST_ASSERT(menuAction(area, right, "closeOthers"));
		TEST_ASSERT(window.sheetViews().size() == 2 && area.pages(area.groupOf(right)).size() == 1);
		TEST_ASSERT(menuAction(area, bottom, "close"));
		TEST_ASSERT(window.sheetViews().size() == 1 && area.groups().size() == 1);
		TEST_ASSERT(&window.sheetView() == right && area.groupOf(right) != nullptr);
		QSplitter* rootSplitter = UnitTest::Gui::find<QSplitter>("centreArea.splitter");
		TEST_ASSERT(rootSplitter && rootSplitter->count() == 1 && rootSplitter->widget(0) == area.groupOf(right));

		// addCentreTab (for editors): a page in the current view's group, made current. Split down moves it (it is not a
		// view); Close removes it and its group.
		QLabel* page = new QLabel(QStringLiteral("editor"));
		QPointer<QLabel> watch(page);
		window.addCentreTab(page, QStringLiteral("Editor"));
		QTabWidget* group = area.groupOf(page);
		TEST_ASSERT(group == area.groupOf(right) && group->currentWidget() == page);
		TEST_COMPARE(group->tabText(group->indexOf(page)), QStringLiteral("Editor"));
		TEST_ASSERT(menuAction(area, page, "splitDown"));
		TEST_ASSERT(area.groups().size() == 2 && area.groupOf(page) != area.groupOf(right));
		TEST_ASSERT(menuAction(area, page, "close"));
		QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		TEST_ASSERT(watch.isNull() && area.groups().size() == 1 && window.sheetViews().size() == 1);
	}
};
TEST_INSTANTIATE(TST_sheetTabs);
