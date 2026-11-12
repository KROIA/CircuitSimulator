// @file TST_sheetTabs.h
// @brief Sheet tabs and split view (T-065): two tabs on two sheets keep their own selections; undo of an edit made in
// tab 2 while tab 1 is current makes tab 2 current; ProjectSession::locationChanged activates or opens a tab;
// view.split puts two views side by side that both repaint on a simulation frame; view.closeTab keeps the last tab;
// the open tabs come back per project id.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QEvent>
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
		QDockWidget* dock1 = UnitTest::Gui::find<QDockWidget>("sheetTab.1");
		QDockWidget* dock2 = UnitTest::Gui::find<QDockWidget>("sheetTab.2");
		TEST_ASSERT(dock1 && dock2 && window.sheetArea().tabifiedDockWidgets(dock1).contains(dock2));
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
		QDockWidget* leftDock = UnitTest::Gui::find<QDockWidget>("sheetTab.1");
		QDockWidget* rightDock = UnitTest::Gui::find<QDockWidget>("sheetTab.2");
		TEST_ASSERT(leftDock && rightDock && !window.sheetArea().tabifiedDockWidgets(leftDock).contains(rightDock));
		TEST_ASSERT(left->isVisible() && right->isVisible());
		const QPoint leftAt = left->mapTo(&window, QPoint(0, 0));
		const QPoint rightAt = right->mapTo(&window, QPoint(0, 0));
		TEST_ASSERT_M(leftAt.x() + left->width() <= rightAt.x(), "side by side");
		TEST_COMPARE(leftAt.y(), rightAt.y());
		TEST_ASSERT_M(left->width() > 100 && right->width() > 100 && left->height() > 100, QStringLiteral("sizes %1x%2 %3x%4 area %5x%6").arg(left->width()).arg(left->height()).arg(right->width()).arg(right->height()).arg(window.sheetArea().width()).arg(window.sheetArea().height()).toStdString());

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
};
TEST_INSTANTIATE(TST_sheetTabs);
