// @file TST_m3Blocks.h
// @brief GUI M3 acceptance (T-090), block features: a new block with ports built and wired with the ribbon, keys and
// the wire tool, placed from the component browser and simulated (T-063 to T-068, T-070); the appearance editor moving a
// pin of a placed block (T-077); block parameters and formulas resolved per instance in the Properties panel and in
// the run (T-071 to T-073, T-078); Create Block from Selection and Dissolve from the context menu keeping the latch
// working (T-076); a bus type made in the Project panel, its fan-outs placed from the component browser, a bus wire drawn
// thick and a lamp lit through the bus, a mismatched pin refusing the start (T-079 to T-081). Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "KeyRouting.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/TST_m3Helpers.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QDockWidget>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>
#include <QMenu>
#include <QTreeWidget>
#include <cmath>
#include <memory>
#include <set>

namespace M3BlocksTestHelpers
{
	using namespace CircuitSimulator;

	// The new project's sheet and the sheets of new blocks without paper and frame, so content may go anywhere (T-136).
	inline bool withoutFrame(ProjectSession& session)
	{
		return session.run(QStringLiteral("project.setSettings"), { { "defaultSheetFormat", "none" } }).ok
			&& session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "none" } }).ok;
	}

	const QString kPortIn = QStringLiteral("9770506c-9e87-5429-8b56-89c1cbd148c5");
	const QString kPortOut = QStringLiteral("7995e1c7-2d99-5b38-be6a-a63079fbd221");

	// The Properties panel's widget `name` after the queued rebuild; null when there is none.
	template<typename T>
	T* panelField(MainWindow& window, const QString& name)
	{
		QApplication::processEvents();
		window.propertiesPanel().rebuild();
		return window.propertiesPanel().findChild<T*>(name);
	}

	// The resolved value label of `key` shows `number` (decimal point or comma).
	inline bool resolvedShows(MainWindow& window, const QString& key, const QString& number)
	{
		QLabel* label = panelField<QLabel>(window, QStringLiteral("properties.parameter.") + key + QStringLiteral(".resolved"));
		QString comma = number;
		comma.replace(QLatin1Char('.'), QLatin1Char(','));
		return label && !label->isHidden() && (label->text().contains(number) || label->text().contains(comma));
	}

	// Triggers the context-menu entry `command` of the select tool at `element` in the current view.
	inline bool contextCommand(MainWindow& window, Id element, const QString& command)
	{
		SheetView& view = window.sheetView();
		SelectTool* tool = dynamic_cast<SelectTool*>(&view.tool());
		const std::optional<QPointF> at = view.viewportPosition(element);
		if (!tool || !at)
			return false;
		std::unique_ptr<QMenu> menu(tool->contextMenu(view, *at));
		for (QAction* action : menu->actions())
			if (action->objectName() == command)
				return action->isEnabled() && UnitTest::Gui::triggerAction(action);
		return false;
	}

	// The root's instances on its first sheet.
	inline std::set<Id> rootInstances(const Project& project)
	{
		std::set<Id> ids;
		const Definition* root = project.definition(project.root);
		if (root)
			for (const Instance& instance : root->sheets().front().instances())
				ids.insert(instance.id());
		return ids;
	}

	inline Id rootTagged(const Project& project, const QString& tag)
	{
		const Definition* root = project.definition(project.root);
		return root ? NestedSliceUiTestHelpers::taggedId(*root, tag) : 0;
	}
}

class TST_m3Blocks : public UnitTest::Test
{
	TEST_CLASS(TST_m3Blocks)
public:
	TST_m3Blocks()
		: Test("TST_m3Blocks")
	{
		ADD_TEST(TST_m3Blocks::blockWithPortsBuiltAndRun);
		ADD_TEST(TST_m3Blocks::appearanceMovesInstancePin);
		ADD_TEST(TST_m3Blocks::parametersAndFormulas);
		ADD_TEST(TST_m3Blocks::fromSelectionAndDissolve);
		ADD_TEST(TST_m3Blocks::busTypeFanOutAndRun);
	}

private:
	// File > New; Insert > New Block "Lamp unit" opens it; Insert's port buttons place an input and an output port
	// (named IN1 and OUT1), key L a lamp, the wire tool joins them. Back at the root (Alt+Up) the block is placed from
	// the component browser: its instance A1 has the pins IN1 left and OUT1 right; a supply (key 1) wired to them lights
	// the lamp inside A1 in the run, also in the view pushed into A1.
	TEST_FUNCTION(blockWithPortsBuiltAndRun)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace M3BlocksTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.new")));
		TEST_ASSERT(withoutFrame(session));
		const Project& project = session.context().project;
		const QUuid root = project.root;

		// Insert > New Block, named in the dialog: the view shows the new block, the Block tab appears.
		bool asked = false;
		BlockRibbonTestHelpers::answerName(QStringLiteral("Lamp unit"), asked);
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.insert"), QStringLiteral("block.new")));
		TEST_ASSERT(asked);
		const Definition* unit = BlockRibbonTestHelpers::definitionNamed(project, QStringLiteral("Lamp unit"));
		TEST_ASSERT(unit != nullptr);
		if (!unit)
			return;
		const QUuid unitId = unit->id();
		SheetView& view = window.sheetView();
		TEST_COMPARE(view.block(), unitId);
		TEST_ASSERT(CommandFrontEndTestHelpers::tabVisible(QStringLiteral("ribbon.tab.block")));
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -2));

		// Ports and a lamp: input pin (6, 8), lamp pins (12, 8) and (12, 12), output pin (18, 12).
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.insert"), QStringLiteral("tool.place.") + kPortIn));
		ParityTestHelpers::clickGrid(view, QPointF(4, 8));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.insert"), QStringLiteral("tool.place.") + kPortOut));
		ParityTestHelpers::clickGrid(view, QPointF(20, 12));
		TEST_ASSERT(ParityTestHelpers::key(window, QKeySequence(Qt::Key_L)));
		ParityTestHelpers::clickGrid(view, QPointF(12, 10));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		unit = project.definition(unitId);
		TEST_COMPARE(unit->sheets().front().instances().size(), std::size_t(3));
		std::vector<PinDecl> pins = pinsOf(project, *unit);
		TEST_COMPARE(pins.size(), std::size_t(2));
		QStringList names;
		for (const PinDecl& pin : pins)
			names.append(pin.name);
		names.sort();
		TEST_COMPARE(names, (QStringList{ QStringLiteral("IN1"), QStringLiteral("OUT1") }));
		Id lamp = 0;
		for (const Instance& instance : unit->sheets().front().instances())
			if (instance.position == QPoint(12, 10))
				lamp = instance.id();
		TEST_ASSERT(lamp != 0);
		const QString lampTag = tagIn(*unit, lamp);
		TEST_ASSERT(!lampTag.isEmpty());

		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("tool.wire")));
		TEST_ASSERT(drawWire(window, { { 6, 8 }, { 12, 8 } }));
		TEST_ASSERT(drawWire(window, { { 12, 12 }, { 18, 12 } }));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_COMPARE(project.definition(unitId)->sheets().front().wires().size(), std::size_t(2));

		// Alt+Up to the root; the component browser's "This project" places the block.
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::ALT | Qt::Key_Up)));
		TEST_COMPARE(view.block(), root);
		TEST_ASSERT(!CommandFrontEndTestHelpers::tabVisible(QStringLiteral("ribbon.tab.block")));
		TEST_ASSERT(showPanel(window, QStringLiteral("library")));
		QApplication::processEvents();
		QToolButton* entry = NestedSliceUiTestHelpers::projectEntry(window, QStringLiteral("Lamp unit"));
		TEST_ASSERT(entry != nullptr);
		if (!entry)
			return;
		TEST_ASSERT(UnitTest::Gui::click(entry));
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -2));
		ParityTestHelpers::clickGrid(view, QPointF(20, 10));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		const std::vector<Id> placed = instancesOf(window, unitId);
		TEST_COMPARE(placed.size(), std::size_t(1));
		if (placed.size() != 1)
			return;
		const Id a1 = placed.front();
		const Definition* rootBlock = project.definition(root);
		TEST_COMPARE(tagIn(*rootBlock, a1), QStringLiteral("A1"));

		// The instance's pins: IN1 on the left edge, OUT1 on the right edge of its box.
		const QRectF box = instanceBounds(project, *rootBlock->instance(a1));
		const QPoint in = pinAt(project, *rootBlock, a1, QStringLiteral("IN1"));
		const QPoint out = pinAt(project, *rootBlock, a1, QStringLiteral("OUT1"));
		TEST_ASSERT_M(in.x() <= box.left() && out.x() >= box.right(), QStringLiteral("IN1 %1,%2 OUT1 %3,%4 box %5..%6").arg(in.x()).arg(in.y()).arg(out.x()).arg(out.y()).arg(box.left()).arg(box.right()).toStdString());
		const std::optional<QPointF> drawnIn = view.viewportPosition(a1, QStringLiteral("IN1"));
		TEST_ASSERT(drawnIn.has_value() && (view.toGrid(*drawnIn) - QPointF(in)).manhattanLength() < 0.1);

		// A supply (key 1) at (4, 10): L+ (4, 8) to IN1 over the top, OUT1 to M (4, 12) under the bottom.
		TEST_ASSERT(ParityTestHelpers::key(window, QKeySequence(Qt::Key_1)));
		ParityTestHelpers::clickGrid(view, QPointF(4, 10));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		const int top = int(std::floor(box.top())) - 4;	// above the supply's L+ (4, 8)
		const int bottom = int(std::ceil(box.bottom())) + 4;
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("tool.wire")));
		TEST_ASSERT(drawWire(window, { { 4, 8 }, { 4, top }, { in.x() - 2, top }, { in.x() - 2, in.y() }, in }));
		TEST_ASSERT(drawWire(window, { out, { out.x() + 2, out.y() }, { out.x() + 2, bottom }, { 4, bottom }, { 4, 12 } }));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));

		// The run: the lamp inside A1 lights.
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.1));
		{
			QString wires;
			for (const Wire& wire : project.definition(root)->sheets().front().wires())
			{
				wires += QStringLiteral(" |");
				for (const QPoint& p : wire.points)
					wires += QStringLiteral(" %1,%2").arg(p.x()).arg(p.y());
			}
			TEST_ASSERT_M(ParityTestHelpers::flag(session, QStringLiteral("A1/") + lampTag + QStringLiteral(".on")),
						  QStringLiteral("the lamp in A1 is lit; in %1,%2 out %3,%4 top %5 bottom %6 wires%7").arg(in.x()).arg(in.y()).arg(out.x()).arg(out.y()).arg(top).arg(bottom).arg(wires).toStdString());
		}
		TEST_ASSERT(NestedSliceUiTestHelpers::doubleClickOn(view, QStringLiteral("A1")));
		TEST_ASSERT(NavigationTestHelpers::at(view, unitId, { a1 }));
		TEST_ASSERT(NestedSliceUiTestHelpers::viewFlag(view, lamp, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));
	}

	// In A1 (edit mode) Block > Appearance opens the editor of "Delayed light"; its pin "start" dragged from the top
	// to the left side moves A1's and A2's pin on the root sheet (as drawn); the title field sets the title; Home >
	// Undo twice brings both back.
	TEST_FUNCTION(appearanceMovesInstancePin)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView* rootView = &window.sheetView();
		constexpr Id kStartPort = 2;	// Delayed light's port "start"
		const QPoint startBefore = pinAt(project, *project.definition(ids.root), ids.a1, QStringLiteral("start"));
		TEST_ASSERT(BlockRibbonTestHelpers::placementOf(window, ids.light, kStartPort).side == PinSide::Top);

		TEST_ASSERT(doubleClickOn(*rootView, QStringLiteral("A1")));
		TEST_ASSERT(NavigationTestHelpers::at(*rootView, ids.light, { ids.a1 }));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.block"), QStringLiteral("dialog.blockAppearance")));
		QApplication::processEvents();
		AppearanceEditor* editor = window.appearanceEditor(ids.light);
		TEST_ASSERT(editor != nullptr && editor->isVisible());
		if (!editor)
			return;
		const int steps = session.undoStack().count();

		// Drag the pin to the left of the body.
		const std::optional<QPointF> from = editor->pinPosition(kStartPort);
		TEST_ASSERT(from.has_value());
		if (!from)
			return;
		const QSize size = blockSize(project, *project.definition(ids.light));
		TEST_ASSERT(UnitTest::Gui::drag(&editor->canvas(), from->toPoint(), editor->canvasPosition(QPointF(-1.2, size.height() / 2.0)).toPoint()));
		TEST_ASSERT(BlockRibbonTestHelpers::placementOf(window, ids.light, kStartPort).side == PinSide::Left);
		TEST_COMPARE(session.undoStack().count(), steps + 1);

		// The title field.
		QLineEdit* title = UnitTest::Gui::find<QLineEdit>(editor->objectName() + QStringLiteral(".title"));
		TEST_ASSERT(title != nullptr);
		if (!title)
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(title, QStringLiteral("Delay unit")));
		TEST_ASSERT(UnitTest::Gui::keyClick(title, Qt::Key_Return));
		TEST_COMPARE(localized(project.definition(ids.light)->appearance.title, QStringLiteral("en")), QStringLiteral("Delay unit"));
		TEST_COMPARE(session.undoStack().count(), steps + 2);

		// On the root sheet both instances have the pin on their left side, where the view draws it.
		TEST_ASSERT(rootView->openParent());
		TEST_ASSERT(focusAndFit(window, *rootView));
		for (const Id instance : { ids.a1, ids.a2 })
		{
			const Definition* root = project.definition(ids.root);
			const QPoint start = pinAt(project, *root, instance, QStringLiteral("start"));
			const QRectF box = instanceBounds(project, *root->instance(instance));
			TEST_ASSERT_M(start.x() <= box.left() && start.y() > box.top(), QStringLiteral("start %1,%2").arg(start.x()).arg(start.y()).toStdString());
			const std::optional<QPointF> drawn = rootView->viewportPosition(instance, QStringLiteral("start"));
			TEST_ASSERT(drawn && (rootView->toGrid(*drawn) - QPointF(start)).manhattanLength() < 0.1);
		}

		// Home > Undo twice: the title and the pin go back.
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("edit.undo")));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("edit.undo")));
		TEST_ASSERT(project.definition(ids.light)->appearance.title.empty()
					|| localized(project.definition(ids.light)->appearance.title, QStringLiteral("en")) != QStringLiteral("Delay unit"));
		TEST_COMPARE(pinAt(project, *project.definition(ids.root), ids.a1, QStringLiteral("start")), startBefore);
	}

	// View > Properties: A1's delay set to the formula =1+0.5 shows its resolved value; inside A1 and A2 the timer
	// stage A3 (delay =delay) resolves to each instance's value (1.5 and 5). A bad formula (=5*) is refused inline; an
	// unknown name (=speed) is taken but blocks the start (Messages), and Ctrl+Z takes it back. The run lights A1's
	// lamp after 1.5 s and A2's after 5 s.
	TEST_FUNCTION(parametersAndFormulas)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace M3BlocksTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView* view = &window.sheetView();
		TEST_ASSERT(showPanel(window, QStringLiteral("properties")));
		TEST_ASSERT(focusAndFit(window, *view));

		// A1: =1+0.5.
		TEST_ASSERT(ParityTestHelpers::clickInstance(*view, ids.a1));
		QLineEdit* delay = panelField<QLineEdit>(window, QStringLiteral("properties.parameter.delay"));
		TEST_ASSERT(delay != nullptr && delay->isEnabled());
		TEST_ASSERT(BlockParametersUiTestHelpers::enter(delay, QStringLiteral("=1+0.5")));
		TEST_ASSERT(project.definition(ids.root)->instance(ids.a1)->parameters.at(QStringLiteral("delay")) == ParameterValue(Formula{ QStringLiteral("1+0.5") }));
		TEST_ASSERT(resolvedShows(window, QStringLiteral("delay"), QStringLiteral("1.5")));

		// Inside A1 and A2 the stage's =delay resolves per instance.
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(ParityTestHelpers::clickInstance(*view, ids.a3));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ ids.a3 });
		TEST_ASSERT_M(resolvedShows(window, QStringLiteral("delay"), QStringLiteral("1.5")), "A1/A3 resolves to 1.5");
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(Qt::ALT | Qt::Key_Up)));
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A2")));
		TEST_ASSERT(ParityTestHelpers::clickInstance(*view, ids.a3));
		TEST_ASSERT_M(resolvedShows(window, QStringLiteral("delay"), QStringLiteral("5")), "A2/A3 resolves to 5");
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(Qt::ALT | Qt::Key_Up)));

		// A2: =5* does not parse: refused without a command.
		TEST_ASSERT(ParityTestHelpers::clickInstance(*view, ids.a2));
		const int steps = session.undoStack().count();
		delay = panelField<QLineEdit>(window, QStringLiteral("properties.parameter.delay"));
		TEST_ASSERT(delay && UnitTest::Gui::clearAndType(delay, QStringLiteral("=5*")));
		QLabel* error = window.propertiesPanel().findChild<QLabel*>(QStringLiteral("properties.parameter.delay.error"));
		TEST_ASSERT(error && !error->isHidden());
		TEST_ASSERT(UnitTest::Gui::keyClick(delay, Qt::Key_Return));
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(project.definition(ids.root)->instance(ids.a2)->parameters.at(QStringLiteral("delay")) == ParameterValue(5.0));

		// =speed parses but names nothing: taken, then the start is refused with the reason in the Messages panel.
		delay = panelField<QLineEdit>(window, QStringLiteral("properties.parameter.delay"));
		TEST_ASSERT(BlockParametersUiTestHelpers::enter(delay, QStringLiteral("=speed")));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		QToolButton* start = UnitTest::Gui::find<QToolButton>("ribbon.sim.start");
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.simulation")) && start);
		if (start)
			UnitTest::Gui::click(start);
		TEST_ASSERT(!session.context().simulating());
		TEST_ASSERT_M(MessagesPanelTestHelpers::rowOf(QStringLiteral("compile.unknownVariable")) >= 0, "the unknown name is listed");
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, *view, QKeySequence(Qt::CTRL | Qt::Key_Z)));
		TEST_ASSERT(project.definition(ids.root)->instance(ids.a2)->parameters.at(QStringLiteral("delay")) == ParameterValue(5.0));

		// The run with both switches closed at once: A1 at 1.5 s, A2 at 5 s.
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(focusAndFit(window, *view));
		for (const Id input : { ids.s1, ids.s2 })
		{
			const std::optional<QPointF> at = view->viewportPosition(input);
			TEST_ASSERT(at && UnitTest::Gui::clickAt(view, at->toPoint()));
		}
		TEST_ASSERT(ParityTestHelpers::advance(session, 1.4));
		TEST_ASSERT(!ParityTestHelpers::flag(session, QStringLiteral("A1/H1.on")));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.2));
		TEST_ASSERT(ParityTestHelpers::flag(session, QStringLiteral("A1/H1.on")) && !ParityTestHelpers::flag(session, QStringLiteral("A2/H1.on")));
		TEST_ASSERT(ParityTestHelpers::advance(session, 3.5));
		TEST_ASSERT(ParityTestHelpers::flag(session, QStringLiteral("A2/H1.on")));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));
	}

	// The latch: M1's context menu > Create Block from Selection, named "Motor unit": M1 moves into the new block A1
	// with one port per wire that left the selection; holding S2 still runs the motor, now A1/M1. A1's context menu >
	// Dissolve puts M1 back on the root sheet, and the latch runs it as before. K1's coil alone is refused
	// (edit.deviceSplit, listed in the Messages panel).
	TEST_FUNCTION(fromSelectionAndDissolve)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace M3BlocksTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));	// File > Open Example
		const Project& project = session.context().project;
		SheetView& view = window.sheetView();
		view.fit();
		const Id m1 = rootTagged(project, QStringLiteral("M1"));
		TEST_ASSERT(m1 != 0);
		const int steps = session.undoStack().count();

		// Create Block from Selection on M1.
		TEST_ASSERT(ParityTestHelpers::clickInstance(view, m1));
		bool asked = false;
		BlockRibbonTestHelpers::answerName(QStringLiteral("Motor unit"), asked);
		TEST_ASSERT(contextCommand(window, m1, QStringLiteral("block.fromSelection")));
		TEST_ASSERT(asked);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const Definition* unit = BlockRibbonTestHelpers::definitionNamed(project, QStringLiteral("Motor unit"));
		TEST_ASSERT(unit != nullptr && unit->kind() == Definition::Kind::Block);
		if (!unit)
			return;
		const QUuid unitId = unit->id();
		TEST_COMPARE(pinsOf(project, *unit).size(), std::size_t(2));
		TEST_ASSERT(rootTagged(project, QStringLiteral("M1")) == 0);
		const Id a1 = rootTagged(project, QStringLiteral("A1"));
		TEST_ASSERT(a1 != 0 && project.definition(project.root)->instance(a1)->definition == unitId);
		TEST_COMPARE(NestedSliceUiTestHelpers::taggedId(*unit, QStringLiteral("M1")) != 0, true);

		// The latch still runs the motor, now inside A1.
		const auto holdS2 = [&window, &session]() {
			SheetView& shown = window.sheetView();
			shown.fit();
			QApplication::processEvents();
			const std::optional<QPointF> s2 = shown.viewportPosition(QStringLiteral("S2"));
			if (!s2)
				return false;
			ParityTestHelpers::press(shown, *s2);
			const bool advanced = ParityTestHelpers::advance(session, 0.2);
			ParityTestHelpers::release(shown, *s2);
			return advanced && ParityTestHelpers::advance(session, 0.2);
		};
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(holdS2());
		TEST_ASSERT(ParityTestHelpers::flag(session, QStringLiteral("K1.on")));
		TEST_ASSERT_M(ParityTestHelpers::flag(session, QStringLiteral("A1/M1.on")), "the motor in A1 runs");
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));

		// Dissolve: M1 is back on the root sheet, the block instance gone; the latch runs it.
		TEST_ASSERT(ParityTestHelpers::clickInstance(view, a1));
		TEST_ASSERT(contextCommand(window, a1, QStringLiteral("block.dissolve")));
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		TEST_ASSERT(project.definition(project.root)->instance(a1) == nullptr);
		TEST_ASSERT(rootTagged(project, QStringLiteral("M1")) != 0);
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(holdS2());
		TEST_ASSERT(ParityTestHelpers::flag(session, QStringLiteral("K1.on")) && ParityTestHelpers::flag(session, QStringLiteral("M1.on")));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));

		// K1's coil alone splits the device K1: refused, nothing changes, the reason in the Messages panel.
		const Id coil = SelectToolTestHelpers::elementOf(window, QStringLiteral("K1"));
		TEST_ASSERT(coil != 0);
		TEST_ASSERT(ParityTestHelpers::clickInstance(view, coil));
		const std::size_t now = project.definitions().size();
		BlockRibbonTestHelpers::answerName(QStringLiteral("Coil unit"), asked);
		TEST_ASSERT(contextCommand(window, coil, QStringLiteral("block.fromSelection")));
		TEST_COMPARE(project.definitions().size(), now);
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		TEST_ASSERT_M(MessagesPanelTestHelpers::rowOf(QStringLiteral("edit.deviceSplit")) >= 0, "edit.deviceSplit listed");
	}

	// File > New; the Project panel's Bus types > New Bus Type makes "3P" (L1..L3); its fan-out, listed in the Library
	// panel, is placed twice; the wire tool joins their bus pins (drawn with the bus width), a supply feeds L1 of the
	// first, a lamp hangs on L1 of the second: the run lights the lamp through the bus. A second lamp wired onto the bus
	// wire refuses the start with compile.busMismatch in the Messages panel.
	TEST_FUNCTION(busTypeFanOutAndRun)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.new")));
		TEST_ASSERT(M3BlocksTestHelpers::withoutFrame(session));
		const Project& project = session.context().project;
		SheetView& view = window.sheetView();

		// The bus type, through the Project panel's dialog.
		TEST_ASSERT(showPanel(window, QStringLiteral("project")));
		ProjectNavigator& navigator = window.projectNavigator();
		ProjectNavigatorTestHelpers::settle(navigator);
		std::unique_ptr<QMenu> menu(navigator.contextMenu(navigator.section(ProjectNavigator::Section::BusTypes)));
		QAction* create = ProjectNavigatorTestHelpers::menuAction(*menu, QStringLiteral("newBusType"));
		TEST_ASSERT(create && UnitTest::Gui::triggerAction(create));
		BusTypeDialog* dialog = navigator.findChild<BusTypeDialog*>(QStringLiteral("dialog.busType"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(BusUiTestHelpers::fillAndOk(*dialog, QStringLiteral("3P"), { QStringLiteral("L1"), QStringLiteral("L2"), QStringLiteral("L3") }));
		QApplication::processEvents();
		const BusType* bus = nullptr;
		for (const BusType& defined : project.busTypes)
			if (defined.name == QStringLiteral("3P"))
				bus = &defined;
		TEST_ASSERT(bus != nullptr);
		if (!bus)
			return;
		const QUuid fanOut = fanOutId(bus->id);

		// The fan-out from the component browser, twice.
		TEST_ASSERT(showPanel(window, QStringLiteral("library")));
		QApplication::processEvents();
		view.setZoom(0.8, QPointF());
		view.setOrigin(QPointF(-2, -2));
		for (const QPoint at : { QPoint(10, 10), QPoint(10, 30) })
		{
			QToolButton* entry = BusUiTestHelpers::libraryItem(window, idText(fanOut));
			TEST_ASSERT(entry != nullptr);
			if (!entry)
				return;
			TEST_ASSERT(UnitTest::Gui::click(entry));
			ParityTestHelpers::clickGrid(view, QPointF(at));
		}
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		const std::vector<Id> fanOuts = instancesOf(window, fanOut);
		TEST_COMPARE(fanOuts.size(), std::size_t(2));
		if (fanOuts.size() != 2)
			return;
		const Definition* root = project.definition(project.root);
		QPoint busPin[2];
		QPoint l1[2];
		for (int k = 0; k < 2; ++k)
		{
			const Instance* placed = root->instance(fanOuts[std::size_t(k)]);
			for (const PinDecl& pin : pinsOf(project, *project.definition(placed->definition)))
			{
				if (!pin.busType.isEmpty())
					busPin[k] = placed->pinPosition(pin);
				else if (pin.name == QStringLiteral("L1"))
					l1[k] = placed->pinPosition(pin);
			}
		}
		if (l1[0].y() > l1[1].y())
		{
			std::swap(l1[0], l1[1]);
			std::swap(busPin[0], busPin[1]);
		}

		// The bus wire between the bus pins: drawn with the bus width.
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("tool.wire")));
		std::set<Id> wiresBefore;
		for (const Wire& wire : root->sheets().front().wires())
			wiresBefore.insert(wire.id());
		const int lane = std::min(busPin[0].x(), busPin[1].x()) - 2;
		TEST_ASSERT(drawWire(window, { busPin[0], { lane, busPin[0].y() }, { lane, busPin[1].y() }, busPin[1] }));
		root = project.definition(project.root);
		std::vector<Id> busWires;
		for (const Wire& wire : root->sheets().front().wires())
			if (!wiresBefore.count(wire.id()))
				busWires.push_back(wire.id());
		TEST_ASSERT(!busWires.empty());
		{
			const Theme& theme = ParityTestHelpers::themeOf(view);
			const SheetRenderer renderer(project, *root, view.sheet(), theme);
			for (const Id wire : busWires)
				TEST_COMPARE(renderer.wireWidth(wire), theme.busWidth);
		}

		// Supply (key 1) beside the first fan-out, a lamp (key L) beside the second.
		const QPoint supply(l1[0].x() + 16, l1[0].y() + 8);	// L+ (x, y - 2), M (x, y + 2)
		const QPoint lampAt(l1[1].x() + 8, l1[1].y() + 2);	// X1 on L1's row, X2 two below
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(ParityTestHelpers::key(window, QKeySequence(Qt::Key_1)));
		ParityTestHelpers::clickGrid(view, QPointF(supply));
		TEST_ASSERT(ParityTestHelpers::key(window, QKeySequence(Qt::Key_L)));
		ParityTestHelpers::clickGrid(view, QPointF(lampAt));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		const Id lamp = ParityTestHelpers::instanceAt(window, lampAt);
		TEST_ASSERT(lamp != 0 && ParityTestHelpers::instanceAt(window, supply) != 0);
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("tool.wire")));
		TEST_ASSERT(drawWire(window, { l1[0], { supply.x(), l1[0].y() }, { supply.x(), supply.y() - 2 } }));
		TEST_ASSERT(drawWire(window, { l1[1], { lampAt.x(), l1[1].y() } }));
		TEST_ASSERT(drawWire(window, { { lampAt.x(), lampAt.y() + 2 }, { supply.x(), lampAt.y() + 2 }, { supply.x(), supply.y() + 2 } }));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));

		const QString lampTag = ParityTestHelpers::tagOf(window, lamp);
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT_M(session.context().simulating(), "the bus circuit starts");
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.1));
		TEST_ASSERT_M(ParityTestHelpers::flag(session, lampTag + QStringLiteral(".on")), "the lamp is lit through the bus");
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));

		// A lamp pin on the bus wire: a single conductor on a bus net; the start is refused and says why.
		const QPoint second(lane - 6, (busPin[0].y() + busPin[1].y()) / 2 + 2);	// X1 two above
		TEST_ASSERT(ParityTestHelpers::key(window, QKeySequence(Qt::Key_L)));
		ParityTestHelpers::clickGrid(view, QPointF(second));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("tool.wire")));
		TEST_ASSERT(drawWire(window, { { second.x(), second.y() - 2 }, { lane, second.y() - 2 } }));	// ends on the bus wire
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		QToolButton* start = UnitTest::Gui::find<QToolButton>("ribbon.sim.start");
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.simulation")) && start);
		if (start)
			UnitTest::Gui::click(start);
		TEST_ASSERT(!session.context().simulating());
		TEST_ASSERT_M(MessagesPanelTestHelpers::rowOf(QStringLiteral("compile.busMismatch")) >= 0, "compile.busMismatch listed");
	}
};

TEST_INSTANTIATE(TST_m3Blocks);
