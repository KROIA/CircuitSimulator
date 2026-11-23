// @file TST_m3Navigation.h
// @brief GUI M3 acceptance (T-090), navigation features on the nested example opened through File > Open Example: tabs
// and split view (T-065), the Project panel (T-074), the breadcrumb and back / forward history with live values
// (T-075), Find (T-087, a device listed once per instance path: I-012) and the nested Messages jump (T-086). Each test
// drives the MainWindow through its ribbon, panels, keys and mouse as a user does. Unthreaded (sim.advance drives the
// time), no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "KeyRouting.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/TST_m3Helpers.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QSet>
#include <QTableWidget>
#include <QTreeWidget>
#include <memory>
#include <set>

class TST_m3Navigation : public UnitTest::Test
{
	TEST_CLASS(TST_m3Navigation)
public:
	TST_m3Navigation()
		: Test("TST_m3Navigation")
	{
		ADD_TEST(TST_m3Navigation::tabsAndSplit);
		ADD_TEST(TST_m3Navigation::projectNavigator);
		ADD_TEST(TST_m3Navigation::breadcrumbAndHistory);
		ADD_TEST(TST_m3Navigation::findAcrossBlocks);
		ADD_TEST(TST_m3Navigation::nestedMessageJump);
		ADD_TEST(TST_m3Navigation::findListsDeviceOnce);
	}

private:
	// View > Split shows the root twice side by side; Insert > Sheet adds a sheet, opened in a tab of its own; a lamp
	// placed there with its key; each view keeps its own selection; Ctrl+Z in the left view undoes that edit and makes
	// its view current; View > Close Tab closes tabs until the last, which stays.
	TEST_FUNCTION(tabsAndSplit)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using NavigationTestHelpers::at;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView* left = &window.sheetView();
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.closeTab")));

		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.view"), QStringLiteral("view.split")));
		SheetView* right = &window.sheetView();
		TEST_ASSERT(right != left);
		if (right == left)
			return;
		TEST_ASSERT(at(*right, ids.root, {}) && right->sheet() == ids.rootSheet);
		TEST_ASSERT(left->mapTo(&window, QPoint(0, 0)).x() + left->width() <= right->mapTo(&window, QPoint(0, 0)).x());

		// Insert > Sheet: a second root sheet, opened in a tab of its own; the split views keep the first sheet.
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.insert"), QStringLiteral("sheet.add")));
		TEST_COMPARE(project.definition(ids.root)->sheets().size(), std::size_t(2));
		const Id second = project.definition(ids.root)->sheets().back().id();
		SheetView* added = &window.sheetView();
		TEST_COMPARE(window.sheetViews().size(), std::size_t(3));
		TEST_ASSERT(added != left && added != right);
		if (added == left || added == right)
			return;
		TEST_ASSERT(added->block() == ids.root && added->sheet() == second);
		TEST_ASSERT(left->sheet() == ids.rootSheet && right->sheet() == ids.rootSheet);
		TEST_ASSERT(session.context().sheet == second);

		// A lamp (key L, a click) on the new sheet.
		TEST_ASSERT(focusAndFit(window, *added));
		TEST_ASSERT(ParityTestHelpers::key(window, QKeySequence(Qt::Key_L)));
		TEST_ASSERT(dynamic_cast<PlaceTool*>(&added->tool()) != nullptr);
		const int steps = session.undoStack().count();
		ParityTestHelpers::clickGrid(*added, QPointF(10, 10));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const std::vector<Instance>& placed = project.definition(ids.root)->sheet(second)->instances();
		TEST_COMPARE(placed.size(), std::size_t(1));
		if (placed.size() != 1)
			return;
		const Id lamp = placed.front().id();
		TEST_ASSERT(UnitTest::Gui::keyClick(added, Qt::Key_Escape));
		TEST_ASSERT(ParityTestHelpers::clickInstance(*added, lamp));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ lamp });

		// The left view: S1 selected there; the new sheet's view keeps the lamp.
		TEST_ASSERT(focusAndFit(window, *left));
		TEST_ASSERT(session.context().sheet == ids.rootSheet);
		TEST_ASSERT(ParityTestHelpers::clickInstance(*left, ids.s1));
		TEST_ASSERT(left->selection() == std::vector<Id>{ ids.s1 });
		TEST_ASSERT(added->selection() == std::vector<Id>{ lamp });

		// Ctrl+Z in the left view: the lamp goes, and the view of the edit becomes current.
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *left, QKeySequence(Qt::CTRL | Qt::Key_Z)));
		QApplication::processEvents();
		TEST_ASSERT(project.definition(ids.root)->sheet(second)->instances().empty());
		TEST_ASSERT_M(&window.sheetView() == added, "undo shows the tab of the edit");
		TEST_ASSERT(session.context().sheet == second);

		// View > Close Tab twice (the new sheet's tab, then the right view): the left view stays, the last tab.
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.view"), QStringLiteral("view.closeTab")));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
		TEST_ASSERT(focusAndFit(window, *right));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.view"), QStringLiteral("view.closeTab")));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
		TEST_ASSERT(&window.sheetView() == left);
		TEST_ASSERT(session.context().sheet == ids.rootSheet && session.context().selection == std::vector<Id>{ ids.s1 });
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.closeTab")));
	}

	// View > Project panel: the blocks with instance counts and where-used rows, the devices; a where-used row opens
	// "Timer stage" at A2/A3 in a new tab and the panel follows to that block (its sheet, its device T1, which pulses);
	// New Block from the context menu lists "Block 1"; a rename in place shows in the open tab's breadcrumb; Ctrl+Z
	// takes it back.
	TEST_FUNCTION(projectNavigator)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace ProjectNavigatorTestHelpers;
		using NavigationTestHelpers::at;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.project"));
		TEST_ASSERT(dock != nullptr);
		if (!dock)
			return;
		TEST_ASSERT(showPanel(window, QStringLiteral("project")));
		TEST_ASSERT(!dock->isHidden());
		ProjectNavigator& navigator = window.projectNavigator();
		settle(navigator);

		const QString lightName = ProjectNavigator::definitionName(*project.definition(ids.light), uiLanguage());
		const QString stageName = ProjectNavigator::definitionName(*project.definition(ids.stage), uiLanguage());
		QTreeWidgetItem* blocks = navigator.section(ProjectNavigator::Section::Blocks);
		TEST_ASSERT(blocks != nullptr);
		if (!blocks)
			return;
		QTreeWidgetItem* light = child(blocks, lightName);
		QTreeWidgetItem* stage = child(blocks, stageName);
		TEST_ASSERT(light && stage);
		if (!light || !stage)
			return;
		TEST_COMPARE(light->text(1), QStringLiteral("2"));
		TEST_COMPARE(stage->text(1), QStringLiteral("2"));
		TEST_COMPARE(texts(light), (QStringList{ QStringLiteral("A1"), QStringLiteral("A2") }));
		TEST_COMPARE(texts(stage), (QStringList{ QStringLiteral("A1/A3"), QStringLiteral("A2/A3") }));
		TEST_COMPARE(texts(navigator.section(ProjectNavigator::Section::Devices)),
					 (QStringList{ QStringLiteral("A1"), QStringLiteral("A2"), QStringLiteral("G1"), QStringLiteral("S1"), QStringLiteral("S2") }));

		// The where-used row A2/A3 opens Timer stage there, in a new tab beside the root's.
		stage->setExpanded(true);
		TEST_ASSERT(doubleClickItem(navigator.tree(), stage->child(1)));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
		SheetView* stageView = &window.sheetView();
		TEST_ASSERT(at(*stageView, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(session.context().block == ids.stage && session.context().instancePath == (InstancePath{ ids.a2, ids.a3 }));

		// The panel follows the current block: its sheet and its device T1; T1 pulses on a double click.
		settle(navigator);
		TEST_COMPARE(texts(navigator.section(ProjectNavigator::Section::Sheets)), QStringList{ project.definition(ids.stage)->sheets().front().name });
		QTreeWidgetItem* t1 = child(navigator.section(ProjectNavigator::Section::Devices), QStringLiteral("T1"));
		TEST_ASSERT(t1 != nullptr);
		TEST_ASSERT(doubleClickItem(navigator.tree(), t1));
		TEST_COMPARE(stageView->attention(), ids.t1);
		TEST_ASSERT(&window.sheetView() == stageView);

		// New Block from the context menu.
		std::unique_ptr<QMenu> menu(navigator.contextMenu(navigator.section(ProjectNavigator::Section::Blocks)));
		QAction* newBlock = menuAction(*menu, QStringLiteral("newBlock"));
		TEST_ASSERT(newBlock && newBlock->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(newBlock));
		settle(navigator);
		TEST_ASSERT(child(navigator.section(ProjectNavigator::Section::Blocks), QStringLiteral("Block 1")) != nullptr);

		// A rename in place: the open tab's breadcrumb follows; Ctrl+Z takes it back.
		stage = child(navigator.section(ProjectNavigator::Section::Blocks), stageName);
		TEST_ASSERT(stage != nullptr);
		if (!stage)
			return;
		navigator.tree().setCurrentItem(stage);	// closes the new block's name editor unchanged
		QApplication::processEvents();
		stage->setText(0, QStringLiteral("Delay stage"));
		QApplication::processEvents();
		TEST_COMPARE(localized(project.definition(ids.stage)->name, QStringLiteral("en")), QStringLiteral("Delay stage"));
		TEST_ASSERT_M(stageView->breadcrumbText().endsWith(QStringLiteral("A3 (Delay stage)")), stageView->breadcrumbText().toStdString());
		window.activateView(*stageView);
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *stageView, QKeySequence(Qt::CTRL | Qt::Key_Z)));
		QApplication::processEvents();
		TEST_COMPARE(nameOf(project, ids.stage), stageName);
		TEST_ASSERT_M(stageView->breadcrumbText().endsWith(QStringLiteral("A3 (") + stageName + QStringLiteral(")")), stageView->breadcrumbText().toStdString());
	}

	// While simulating, S2 drives A2: double clicks push into A2 and its Timer stage, where T1 is energised (A2's
	// values); the breadcrumb shows the path and its level button pops out; Alt+Left and Alt+Right walk the history,
	// Alt+Up pops out to the root. Timer stage opened from the Project panel without a path shows the instance chooser:
	// A1/A3 first (T1 off there), A2/A3 on choosing it.
	TEST_FUNCTION(breadcrumbAndHistory)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using NavigationTestHelpers::at;
		using NavigationTestHelpers::crumb;
		using NestedSliceUiTestHelpers::doubleClickOn;
		using NestedSliceUiTestHelpers::viewFlag;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		SheetView* view = &window.sheetView();
		TEST_ASSERT(focusAndFit(window, *view));
		const std::optional<QPointF> s2 = view->viewportPosition(ids.s2);
		TEST_ASSERT(s2.has_value());
		if (!s2)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(view, s2->toPoint()));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.1));

		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A2")));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A3")));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(viewFlag(*view, ids.t1, QStringLiteral("on")) == std::optional<bool>(true));
		const QString separator = QStringLiteral(" ") + QChar(0x203A) + QStringLiteral(" ");
		TEST_COMPARE(view->breadcrumbText(), nameOf(project, ids.root) + separator + QStringLiteral("A2 (") + nameOf(project, ids.light) + QStringLiteral(")") + separator
												 + QStringLiteral("A3 (") + nameOf(project, ids.stage) + QStringLiteral(")"));

		// The level button of A2 pops out to Delayed light at A2: its lamp is still dark (5 s).
		QToolButton* level1 = crumb(*view, 1);
		TEST_ASSERT(level1 && level1->isVisible());
		if (!level1)
			return;
		TEST_ASSERT(UnitTest::Gui::click(level1));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		TEST_ASSERT(viewFlag(*view, ids.h1, QStringLiteral("on")) == std::optional<bool>(false));

		// History: back to the stage, back to Delayed light, forward again; Alt+Up to the root.
		const auto altKey = [&window, view](Qt::Key key) { return KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(Qt::ALT | key)); };
		TEST_ASSERT(altKey(Qt::Key_Left));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(viewFlag(*view, ids.t1, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT(altKey(Qt::Key_Left));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		TEST_ASSERT(altKey(Qt::Key_Right));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(altKey(Qt::Key_Up));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		TEST_ASSERT(altKey(Qt::Key_Up));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(view->breadcrumbText().isEmpty());
		TEST_ASSERT(view->frame() != nullptr && view->framePath().empty());

		// Timer stage from the Project panel: the chooser, A1/A3 first; choosing A2/A3 shows A2's values.
		TEST_ASSERT(showPanel(window, QStringLiteral("project")));
		ProjectNavigator& navigator = window.projectNavigator();
		ProjectNavigatorTestHelpers::settle(navigator);
		QTreeWidgetItem* stage = ProjectNavigatorTestHelpers::child(navigator.section(ProjectNavigator::Section::Blocks),
																	 ProjectNavigator::definitionName(*project.definition(ids.stage), uiLanguage()));
		TEST_ASSERT(stage != nullptr);
		TEST_ASSERT(ProjectNavigatorTestHelpers::doubleClickItem(navigator.tree(), stage));
		SheetView* chosen = &window.sheetView();
		TEST_ASSERT(chosen != view && chosen->choosesInstance());
		TEST_ASSERT(at(*chosen, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		TEST_ASSERT(viewFlag(*chosen, ids.t1, QStringLiteral("on")) == std::optional<bool>(false));
		QComboBox* chooser = UnitTest::Gui::find<QComboBox>(chosen->objectName() + QStringLiteral(".breadcrumb.instances"));
		TEST_ASSERT(chooser && chooser->isVisible() && chooser->count() == 2);
		if (!chooser)
			return;
		TEST_ASSERT(UnitTest::Gui::selectComboIndex(chooser, 1));
		TEST_ASSERT(at(*chosen, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(viewFlag(*chosen, ids.t1, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));
	}

	// Home > Find (Ctrl+F) while simulating: "T1" lists the timer in both instance paths; a double click on the A2 row
	// opens Timer stage at A2/A3 in a new tab with T1's parts selected, its first pulsed and showing A2's live state;
	// "Timer" also finds the definition and sheet names; Esc closes the bar.
	TEST_FUNCTION(findAcrossBlocks)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using NavigationTestHelpers::at;
		using NestedSliceUiTestHelpers::viewFlag;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		SheetView* rootView = &window.sheetView();
		TEST_ASSERT(focusAndFit(window, *rootView));
		const std::optional<QPointF> s2 = rootView->viewportPosition(ids.s2);
		TEST_ASSERT(s2.has_value());
		if (!s2)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(rootView, s2->toPoint()));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.1));

		QWidget* bar = window.findChild<QWidget*>(QStringLiteral("findBar"));
		QLineEdit* text = window.findChild<QLineEdit*>(QStringLiteral("findBar.text"));
		QListWidget* list = window.findChild<QListWidget*>(QStringLiteral("findBar.results"));
		TEST_ASSERT(bar && text && list);
		if (!bar || !text || !list)
			return;
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *rootView, QKeySequence(Qt::CTRL | Qt::Key_F)));
		TEST_ASSERT(UnitTest::Gui::waitFor([bar]() { return bar->isVisible(); }));

		TEST_ASSERT(UnitTest::Gui::clearAndType(text, QStringLiteral("T1")));
		const QString stageName = nameOf(project, ids.stage);
		// Each instance path is listed once (the timer's coil and its contact are one device, see findListsDeviceOnce).
		const QString a1Row = QStringLiteral("A1/A3/T1 (%1)").arg(stageName);
		const QString a2Row = QStringLiteral("A2/A3/T1 (%1)").arg(stageName);
		const QStringList rows = FindBarTestHelpers::rowTexts(*list);
		TEST_COMPARE(rows, QStringList({ a1Row, a2Row }));
		const int a2Index = int(rows.indexOf(a2Row));
		if (a2Index < 0)
			return;
		list->scrollToItem(list->item(a2Index));
		TEST_ASSERT(UnitTest::Gui::doubleClickCell(list, a2Index));
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, &ids]() { return at(window.sheetView(), ids.stage, (InstancePath{ ids.a2, ids.a3 })); }));
		SheetView* found = &window.sheetView();
		TEST_ASSERT(found != rootView);
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
		// Both parts of T1 (coil, contact) are selected; the coil, the first, is pulsed.
		const std::vector<Id> hit = session.context().selection;
		TEST_COMPARE(hit.size(), std::size_t(2));
		for (Id part : hit)
			TEST_COMPARE(tagIn(*project.definition(ids.stage), part), QStringLiteral("T1"));
		if (hit.size() != 2)
			return;
		TEST_COMPARE(hit.front(), ids.t1);
		TEST_COMPARE(found->attention(), ids.t1);
		TEST_ASSERT(viewFlag(*found, ids.t1, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT(at(*rootView, ids.root, {}));

		// Names: the sheet of Timer stage ("A1/A3: <sheet> (<block>)") and the definition, at the instances A3
		// ("A1/A3 (<holder>): <name>"), in both paths.
		const auto hits = [list](const QString& prefix) {
			QStringList found;
			for (const QString& row : FindBarTestHelpers::rowTexts(*list))
				if (row.startsWith(prefix))
					found.append(row);
			return found;
		};
		TEST_ASSERT(UnitTest::Gui::clearAndType(text, project.definition(ids.stage)->sheets().front().name));
		TEST_ASSERT_M(hits(QStringLiteral("A1/A3: ")).size() == 1 && hits(QStringLiteral("A2/A3: ")).size() == 1,
					  FindBarTestHelpers::rowTexts(*list).join(QLatin1Char('|')).toStdString());
		TEST_ASSERT(UnitTest::Gui::clearAndType(text, stageName));
		TEST_ASSERT_M(hits(QStringLiteral("A1/A3 (")).size() == 1 && hits(QStringLiteral("A2/A3 (")).size() == 1,
					  FindBarTestHelpers::rowTexts(*list).join(QLatin1Char('|')).toStdString());

		TEST_ASSERT(UnitTest::Gui::keyClick(text, Qt::Key_Escape));
		TEST_ASSERT(UnitTest::Gui::waitFor([bar]() { return !bar->isVisible(); }));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));
	}

	// Timer stage pushed into at A1/A3 and split, the left view back at the root (breadcrumb); in the right view the
	// wire tool draws a short circuit from the stage's "start" port to its "M" port. Running with S2 closed (A2 only)
	// lists the short at A2/A3; a double click in the Messages panel moves the right view (the tab that shows Timer
	// stage) to A2/A3 and selects and pulses the wire; the left view stays at the root.
	TEST_FUNCTION(nestedMessageJump)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using NavigationTestHelpers::at;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView* left = &window.sheetView();
		TEST_ASSERT(doubleClickOn(*left, QStringLiteral("A1")));
		TEST_ASSERT(doubleClickOn(*left, QStringLiteral("A3")));
		TEST_ASSERT(at(*left, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.view"), QStringLiteral("view.split")));
		SheetView* right = &window.sheetView();
		TEST_ASSERT(right != left && at(*right, ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		TEST_ASSERT(focusAndFit(window, *left));
		TEST_ASSERT(UnitTest::Gui::click(NavigationTestHelpers::crumb(*left, 0)));
		TEST_ASSERT(at(*left, ids.root, {}));

		// The short: start port pin (4, 4) up and around to the M port pin (22, 20).
		TEST_ASSERT(focusAndFit(window, *right));
		std::set<Id> before;
		for (const Wire& wire : project.definition(ids.stage)->sheet(ids.stageSheet)->wires())
			before.insert(wire.id());
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("tool.wire")));
		TEST_ASSERT(drawWire(window, { { 4, 4 }, { 4, 1 }, { 30, 1 }, { 30, 22 }, { 22, 22 }, { 22, 20 } }));
		std::set<Id> drawn;
		for (const Wire& wire : project.definition(ids.stage)->sheet(ids.stageSheet)->wires())
			if (!before.count(wire.id()))
				drawn.insert(wire.id());
		TEST_ASSERT(!drawn.empty());
		TEST_ASSERT(UnitTest::Gui::keyClick(right, Qt::Key_Escape));

		// Run; S2 in the left view.
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(focusAndFit(window, *left));
		const std::optional<QPointF> s2 = left->viewportPosition(ids.s2);
		TEST_ASSERT(s2.has_value());
		if (!s2)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(left, s2->toPoint()));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.05));
		TEST_ASSERT(UnitTest::Gui::waitFor([]() { return MessagesPanelTestHelpers::rowOf(QStringLiteral("runtime.shortCircuit")) >= 0; }));
		QTableWidget* table = MessagesPanelTestHelpers::table();
		TEST_ASSERT(table != nullptr);
		if (!table)
			return;
		int row = -1;
		for (int r = 0; r < table->rowCount(); ++r)
			if (table->item(r, 0) && table->item(r, 0)->data(Qt::UserRole).toString() == QStringLiteral("runtime.shortCircuit")
				&& drawn.count(Id(table->item(r, 0)->data(MessagesPanel::kElementRole).toULongLong())))
				row = r;
		TEST_ASSERT(row >= 0);
		if (row < 0)
			return;
		const QString location = table->item(row, 2) ? table->item(row, 2)->text() : QString();
		TEST_ASSERT_M(location.contains(QStringLiteral("A2/A3/wire #")) && !location.contains(QStringLiteral("A1/")), location.toStdString());
		const Id shortWire = Id(table->item(row, 0)->data(MessagesPanel::kElementRole).toULongLong());

		TEST_ASSERT(showPanel(window, QStringLiteral("messages")));	// View > Messages
		table->scrollToItem(table->item(row, 1));
		TEST_ASSERT(UnitTest::Gui::doubleClickCell(table, row, 1));
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, right]() { return &window.sheetView() == right; }));
		TEST_ASSERT(at(*right, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ shortWire });
		TEST_COMPARE(right->attention(), shortWire);
		TEST_ASSERT(right->framePath() == (InstancePath{ ids.a2, ids.a3 }));
		TEST_ASSERT(at(*left, ids.root, {}));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));
	}

	// I-012: the timer T1 has two parts (its coil and its contact); "T1" lists it once per instance path, so two rows
	// that differ: A1/A3/T1 (Timer stage) and A2/A3/T1 (Timer stage).
	TEST_FUNCTION(findListsDeviceOnce)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		QWidget* bar = window.findChild<QWidget*>(QStringLiteral("findBar"));
		QLineEdit* text = window.findChild<QLineEdit*>(QStringLiteral("findBar.text"));
		QListWidget* list = window.findChild<QListWidget*>(QStringLiteral("findBar.results"));
		TEST_ASSERT(bar && text && list);
		if (!bar || !text || !list)
			return;
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, window.sheetView(), QKeySequence(Qt::CTRL | Qt::Key_F)));
		TEST_ASSERT(UnitTest::Gui::waitFor([bar]() { return bar->isVisible(); }));
		TEST_ASSERT(UnitTest::Gui::clearAndType(text, QStringLiteral("T1")));
		const QStringList rows = FindBarTestHelpers::rowTexts(*list);
		TEST_ASSERT_M(rows.size() == 2 && QSet<QString>(rows.begin(), rows.end()).size() == 2, rows.join(QLatin1Char('|')).toStdString());
	}
};

TEST_INSTANTIATE(TST_m3Navigation);
