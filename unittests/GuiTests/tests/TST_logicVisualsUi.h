// @file TST_logicVisualsUi.h
// @brief Logic visuals in the window (T-201): a clock into a NOT gate K1 onto an indicator, simulated. Hovering K1's
// output wire shows the net's type and value; the Properties panel of K1 has live rows for its logic pins; the operate
// tool's menu adds K1.OUT to the Scope, whose lane is a logic bit lane that toggles with the clock. The Inputs row of an
// AND gate and the + and - keys on an OR gate set its input count (T-234). Unthreaded; sim.advance drives the time; no sleeps; menus are built and
// deleted, never shown; no dialog opens.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include "tests/ParityHelpers.h"
#include "tests/TST_logicParts.h"
#include "tests/TST_m3Helpers.h"
#include "tests/TST_scopeUi.h"
#include "render/TraceRenderer.h"
#include "ui/OperateTool.h"
#include "ui/ScopePanel.h"
#include <QAction>
#include <QApplication>
#include <QLabel>
#include <QMenu>
#include <QSpinBox>

namespace LogicVisualsUiTestHelpers
{
	using namespace CircuitSimulator;

	inline const QString kClock = QStringLiteral("e0af91b9-a046-5fdb-8b90-1bcec2f01542");
	inline const QString kNot = QStringLiteral("82f9f04a-2b17-5ed7-b6bd-4638659787ac");
	inline const QString kOr = QStringLiteral("46dd1f3e-7de6-5b51-9554-40a59dc5daf3");

	inline Id place(ProjectSession& session, const QString& definition, int x, int y)
	{
		return session.run(QStringLiteral("edit.place"), { { "definition", definition }, { "x", x }, { "y", y } }).data.toULongLong();
	}

	inline const Definition* partOf(MainWindow& window, Id instance)
	{
		const CommandContext& context = window.session().context();
		const Definition* block = context.project.definition(context.block);
		const Instance* placed = block ? block->instance(instance) : nullptr;
		return placed ? context.project.definition(placed->definition) : nullptr;
	}

	// The input count stored at `instance` (T-234; 0: the gate's own), -1 when there is none.
	inline int inputsAt(MainWindow& window, Id instance)
	{
		const CommandContext& context = window.session().context();
		const Definition* block = context.project.definition(context.block);
		const Instance* placed = block ? block->instance(instance) : nullptr;
		return placed ? placed->inputs : -1;
	}

	// The pins of the part `instance` shows (Project::definitionOf).
	inline std::size_t shownPins(MainWindow& window, Id instance)
	{
		const CommandContext& context = window.session().context();
		const Definition* block = context.project.definition(context.block);
		const Instance* placed = block ? block->instance(instance) : nullptr;
		const Definition* part = placed ? context.project.definitionOf(*placed) : nullptr;
		return part ? part->pins().size() : 0;
	}
}

class TST_logicVisualsUi : public UnitTest::Test
{
	TEST_CLASS(TST_logicVisualsUi)
public:
	TST_logicVisualsUi()
		: Test("TST_logicVisualsUi")
	{
		ADD_TEST(TST_logicVisualsUi::hoverPropertiesAndScope);
		ADD_TEST(TST_logicVisualsUi::inputsRow);
		ADD_TEST(TST_logicVisualsUi::plusMinusKeys);
	}

private:
	// Clock G (period 1 s, duty 0.5) at (8, 10), OUT (11, 10); NOT K1 at (20, 10), IN (17, 10), OUT (23, 10); indicator at
	// (30, 10), IN (28, 10). The clock is high in its first half period, so K1.OUT is 0 until 0.5 s, then 1 until 1 s.
	TEST_FUNCTION(hoverPropertiesAndScope)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace LogicVisualsUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.new")));
		SheetView& view = window.sheetView();
		view.setZoom(2, QPointF());
		view.setOrigin(QPointF(0, 0));
		QApplication::processEvents();

		const Id clock = place(session, kClock, 8, 10);
		const Id gate = place(session, kNot, 20, 10);
		const Id lamp = place(session, LogicPartsTestHelpers::kIndicator, 30, 10);
		TEST_ASSERT(clock && gate && lamp);
		if (!clock || !gate || !lamp)
			return;
		for (const QVariantList& wire : { LogicPartsTestHelpers::points({ { 11, 10 }, { 17, 10 } }), LogicPartsTestHelpers::points({ { 23, 10 }, { 28, 10 } }) })
			TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", wire } }).ok);
		const QString tag = ParityTestHelpers::tagOf(window, gate);
		TEST_COMPARE(tag, QStringLiteral("K1"));
		window.scopePanel().clear();

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.2));
		TEST_COMPARE(ParityTestHelpers::signal(session, tag + QStringLiteral(".OUT")).toBool(), false);

		// Hover on K1's output wire: "Logic (bit): 0"; on the clock's wire: 1.
		OperateTool* tool = dynamic_cast<OperateTool*>(&view.tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const QString outText = tool->toolTip(view, view.toViewport(QPointF(25.5, 10)));
		TEST_ASSERT_M(outText.contains(QStringLiteral("Logic (bit): 0")), outText.toStdString());
		TEST_ASSERT_M(!outText.contains(QStringLiteral(" V")), outText.toStdString());	// no potential
		const QString inText = tool->toolTip(view, view.toViewport(QPointF(14.5, 10)));
		TEST_ASSERT_M(inText.contains(QStringLiteral("Logic (bit): 1")), inText.toStdString());

		// The operate tool's menu on K1 selects it and offers its pins for the Scope.
		const Instance* placed = ParityTestHelpers::rootBlock(window) ? ParityTestHelpers::rootBlock(window)->instance(gate) : nullptr;
		TEST_ASSERT(placed != nullptr);
		if (!placed)
			return;
		QMenu* menu = tool->contextMenu(view, view.toViewport(instanceBounds(session.context().project, *placed).center()));
		TEST_ASSERT(menu != nullptr);
		QAction* addOut = ScopeUiTestHelpers::actionNamed(menu, QStringLiteral("operate.menu.scope.pin.OUT"));
		TEST_ASSERT(addOut != nullptr && addOut->text() == tag + QStringLiteral(".OUT"));
		TEST_ASSERT(ScopeUiTestHelpers::actionNamed(menu, QStringLiteral("operate.menu.scope.pin.IN")) != nullptr);
		if (addOut)
			addOut->trigger();
		delete menu;
		QApplication::processEvents();
		TEST_COMPARE(window.scopePanel().signalNames(), QStringList{ tag + QStringLiteral(".OUT") });

		// Properties of K1: live rows for IN and OUT.
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.01));
		QLabel* outRow = UnitTest::Gui::find<QLabel>("properties.live.pin.OUT");
		QLabel* inRow = UnitTest::Gui::find<QLabel>("properties.live.pin.IN");
		TEST_ASSERT(outRow != nullptr && inRow != nullptr);
		if (outRow && inRow)
		{
			TEST_COMPARE(outRow->text(), QStringLiteral("0"));
			TEST_COMPARE(inRow->text(), QStringLiteral("1"));
		}

		// Run to 2.5 s: the lane is a bit lane and follows NOT(clock).
		TEST_ASSERT(ParityTestHelpers::advance(session, 2.29));
		if (outRow)
			TEST_COMPARE(outRow->text(), QStringLiteral("0"));
		ScopePanel& scope = window.scopePanel();
		scope.refresh();
		TEST_ASSERT(scope.renderer() != nullptr && scope.renderer()->lanes().size() == 1);
		if (scope.renderer() && scope.renderer()->lanes().size() == 1)
		{
			const TraceRenderer& renderer = *scope.renderer();
			TEST_COMPARE(renderer.lanes().front().logic, QStringLiteral("bit"));
			TEST_ASSERT(renderer.lanes().front().trace.size() >= 5);
			for (const double time : { 0.25, 1.25, 2.25 })
				TEST_COMPARE(renderer.valueText(0, time), QStringLiteral("0"));
			for (const double time : { 0.75, 1.75 })
				TEST_COMPARE(renderer.valueText(0, time), QStringLiteral("1"));
		}
		TEST_ASSERT(!scope.diagram().image().isNull());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
	}

	// An AND selected: Properties shows Inputs 2 (2 to 8); 5 gives the gate 5 inputs (Instance::inputs, the definition
	// stays the library's AND) in one undo step; undo returns to 2.
	TEST_FUNCTION(inputsRow)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace LogicVisualsUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.new")));
		SheetView& view = window.sheetView();
		view.setZoom(2, QPointF());
		view.setOrigin(QPointF(0, 0));
		QApplication::processEvents();
		const Id gate = place(session, LogicPartsTestHelpers::kAnd2, 20, 10);
		TEST_ASSERT(gate != 0);
		TEST_ASSERT(ParityTestHelpers::clickInstance(view, gate));
		QApplication::processEvents();
		TEST_ASSERT(session.context().selection == std::vector<Id>{ gate });
		QSpinBox* inputs = UnitTest::Gui::find<QSpinBox>("properties.inputs");
		TEST_ASSERT(inputs != nullptr);
		if (!inputs)
			return;
		TEST_COMPARE(inputs->value(), 2);
		TEST_COMPARE(inputs->minimum(), 2);
		TEST_COMPARE(inputs->maximum(), 8);
		const int steps = session.undoStack().count();
		inputs->setValue(5);
		QApplication::processEvents();
		TEST_COMPARE(inputsAt(window, gate), 5);
		TEST_COMPARE(shownPins(window, gate), std::size_t(6));
		const Definition* part = partOf(window, gate);
		TEST_ASSERT(part != nullptr && part->id() == QUuid::fromString(LogicPartsTestHelpers::kAnd2));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("edit.setInputs"));
		inputs = UnitTest::Gui::find<QSpinBox>("properties.inputs");
		TEST_ASSERT(inputs != nullptr && inputs->value() == 5);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		QApplication::processEvents();
		TEST_COMPARE(inputsAt(window, gate), 0);
		TEST_COMPARE(shownPins(window, gate), std::size_t(3));
		inputs = UnitTest::Gui::find<QSpinBox>("properties.inputs");
		TEST_ASSERT(inputs != nullptr && inputs->value() == 2);
		session.setSelection({});
		QApplication::processEvents();
	}

	// + and - on the sheet (edit.addContact, edit.removeContact) step a selected OR gate's inputs: enabled for it, +
	// twice gives 4 inputs, - once 3, three undo steps; a NOT gate selected leaves them disabled.
	TEST_FUNCTION(plusMinusKeys)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace LogicVisualsUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.new")));
		const Id gate = place(session, kOr, 20, 10);
		const Id inverter = place(session, kNot, 20, 30);
		TEST_ASSERT(gate != 0 && inverter != 0);
		QAction* add = window.actionHub().action(QStringLiteral("edit.addContact"));
		QAction* remove = window.actionHub().action(QStringLiteral("edit.removeContact"));
		TEST_ASSERT(add && remove);
		if (!add || !remove)
			return;
		session.setSelection({ inverter });
		QApplication::processEvents();
		TEST_ASSERT(!add->isEnabled() && !remove->isEnabled());

		session.setSelection({ gate });
		QApplication::processEvents();
		TEST_ASSERT(add->isEnabled() && remove->isEnabled());
		const int steps = session.undoStack().count();
		TEST_ASSERT(KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_Plus));
		TEST_ASSERT(KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_Plus));
		TEST_COMPARE(inputsAt(window, gate), 4);
		TEST_COMPARE(shownPins(window, gate), std::size_t(5));
		QSpinBox* inputs = UnitTest::Gui::find<QSpinBox>("properties.inputs");
		TEST_ASSERT(inputs != nullptr && inputs->value() == 4);
		TEST_ASSERT(KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_Minus));
		TEST_COMPARE(inputsAt(window, gate), 3);
		TEST_COMPARE(session.undoStack().count(), steps + 3);
		TEST_COMPARE(session.undoStack().text(steps), QString("edit.addContact"));
		TEST_COMPARE(session.undoStack().text(steps + 2), QString("edit.removeContact"));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ gate });
		session.setSelection({});
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_logicVisualsUi);
