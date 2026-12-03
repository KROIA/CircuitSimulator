// @file TST_netScope.h
// @brief Nets in the Scope (T-232, D-071) on logic-contactor: in edit mode the sheet menu of a logic wire offers
// "Add @#<wire> to Scope" (sheet.menu.scope.net), a power wire's does not; a net label placed on the wire renames the
// lane to "@CLK" and renaming the label to "@TAKT" (the lane follows the net); the label's own menu offers the net. In
// simulation mode the operate tool's menu on the wire offers it (operate.menu.scope.net), on a power wire there is no
// menu; a click on the wire selects it (nothing else) and the Scope highlights its lane in the lane table (bold) and the
// diagram (TimingLane::highlighted); a click on a power wire clears the highlight; in edit mode the selection does too.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_scopeUi.h"
#include "tests/TST_selectTool.h"
#include <QMenu>
#include <QTreeWidget>

namespace NetScopeTestHelpers
{
	using namespace CircuitSimulator;

	// The first wire of the root whose net the Scope can show (`logic`) or cannot (a power net), with its sheet.
	inline std::pair<Id, Id> wireOf(const CommandContext& context, bool logic)
	{
		const Definition* root = context.project.definition(context.project.root);
		for (const Sheet& sheet : root->sheets())
			for (const Wire& wire : sheet.wires())
				if (ScopePanel::netNotation(context, context.project.root, {}, wire.id()).isEmpty() != logic)
					return { wire.id(), sheet.id() };
		return { 0, 0 };
	}

	inline void leftClick(SheetView& view, const QPointF& at)
	{
		SelectToolTestHelpers::mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		SelectToolTestHelpers::mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
	}
}

class TST_netScope : public UnitTest::Test
{
	TEST_CLASS(TST_netScope)
public:
	TST_netScope()
		: Test("TST_netScope")
	{
		ADD_TEST(TST_netScope::addInEditMode);
		ADD_TEST(TST_netScope::addAndHighlightInSimulation);
	}

private:
	TEST_FUNCTION(addInEditMode)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScopeUiTestHelpers;
		using namespace NetScopeTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/logic-contactor.csim")));
		ScopePanel& scope = window.scopePanel();
		window.actionHub().run(QStringLiteral("scope.clear"));	// the example's own lanes, if any
		const auto [logicWire, logicSheet] = wireOf(session.context(), true);
		const auto [powerWire, powerSheet] = wireOf(session.context(), false);
		TEST_ASSERT(logicWire != 0 && powerWire != 0);
		if (logicWire == 0 || powerWire == 0)
			return;
		const Project& project = session.context().project;
		const QString wireText = QStringLiteral("@#") + QString::number(logicWire);
		TEST_COMPARE(ScopePanel::netNotation(session.context(), project.root, {}, logicWire), wireText);

		// The wire's menu: Add @#<wire> to Scope.
		SheetView* view = window.showLocation(project.root, logicSheet);
		TEST_ASSERT(view != nullptr);
		if (!view)
			return;
		view->fit();
		QApplication::processEvents();
		SelectTool* select = dynamic_cast<SelectTool*>(&view->tool());
		TEST_ASSERT(select != nullptr);
		if (!select)
			return;
		QMenu* menu = select->contextMenu(*view, view->viewportPosition(logicWire).value_or(QPointF()));
		QAction* add = actionNamed(menu, QStringLiteral("sheet.menu.scope.net"));
		TEST_ASSERT(add != nullptr);
		if (add)
		{
			TEST_ASSERT(add->text().contains(wireText));
			add->trigger();
		}
		delete menu;
		TEST_COMPARE(scope.signalNames(), QStringList{ wireText });
		TEST_ASSERT(session.context().project.scope.traces.size() == 1 && session.context().project.scope.traces.front().kind == ScopeTrace::Kind::Net);
		// Selected by the right click: highlighted.
		TEST_ASSERT(session.context().selection == std::vector<Id>{ logicWire });
		TEST_ASSERT(scope.highlightedLanes() == std::vector<int>{ 0 });

		// A net label on the wire: the lane is named by it; renaming the label renames the lane.
		const Wire* wire = project.definition(project.root)->wire(logicWire);
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		const QPoint end = wire->points.front();
		TEST_ASSERT(session.run(QStringLiteral("edit.placeLabel"), { { "name", "CLK" }, { "x", end.x() }, { "y", end.y() } }).ok);
		TEST_COMPARE(scope.signalNames(), QStringList{ "@CLK" });
		const Id label = signalFromText(session.context().project, session.context().project.root, QStringLiteral("@CLK")).ref.instance;
		TEST_ASSERT(session.context().project.definition(project.root)->label(label) != nullptr);
		TEST_ASSERT(session.run(QStringLiteral("edit.renameLabel"), { { "label", qulonglong(label) }, { "name", "TAKT" } }).ok);
		TEST_COMPARE(scope.signalNames(), QStringList{ "@TAKT" });
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(scope.signalNames(), QStringList{ "@CLK" });
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(scope.signalNames(), QStringList{ "@TAKT" });

		// The label's menu offers the net too (adding it again changes nothing).
		const Label* placed = session.context().project.definition(project.root)->label(label);
		TEST_ASSERT(placed != nullptr);
		if (placed)
		{
			QMenu* labelMenu = select->contextMenu(*view, view->toViewport(labelBounds(*placed).center()));
			QAction* addLabel = actionNamed(labelMenu, QStringLiteral("sheet.menu.scope.net"));
			TEST_ASSERT(addLabel != nullptr && addLabel->text().contains(QStringLiteral("@TAKT")));
			if (addLabel)
				addLabel->trigger();
			delete labelMenu;
			TEST_COMPARE(scope.signalNames(), QStringList{ "@TAKT" });
		}

		// A power wire: no entry; scope.add refuses its net.
		SheetView* powerView = window.showLocation(project.root, powerSheet);
		TEST_ASSERT(powerView != nullptr);
		if (!powerView)
			return;
		powerView->fit();
		QApplication::processEvents();
		SelectTool* powerSelect = dynamic_cast<SelectTool*>(&powerView->tool());
		QMenu* powerMenu = powerSelect ? powerSelect->contextMenu(*powerView, powerView->viewportPosition(powerWire).value_or(QPointF())) : nullptr;
		TEST_ASSERT(powerMenu != nullptr && actionNamed(powerMenu, QStringLiteral("sheet.menu.scope.net")) == nullptr);
		TEST_ASSERT(powerMenu && actionNamed(powerMenu, QStringLiteral("edit.selectConnection")) != nullptr);	// the wire's menu
		delete powerMenu;
		const CommandResult refused = session.run(QStringLiteral("scope.add"), { { "signal", QStringLiteral("@#") + QString::number(powerWire) } });
		TEST_ASSERT(!refused.ok && firstCode(refused) == QLatin1String("scope.unsupportedSignal"));
		TEST_ASSERT(scope.highlightedLanes().empty());
	}

	TEST_FUNCTION(addAndHighlightInSimulation)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScopeUiTestHelpers;
		using namespace NetScopeTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/logic-contactor.csim")));
		ScopePanel& scope = window.scopePanel();
		window.actionHub().run(QStringLiteral("scope.clear"));	// the example's own lanes, if any
		TEST_ASSERT(session.run(QStringLiteral("view.panel.scope"), { { "visible", true } }).ok);
		const auto [logicWire, logicSheet] = wireOf(session.context(), true);
		const auto [powerWire, powerSheet] = wireOf(session.context(), false);
		TEST_ASSERT(logicWire != 0 && powerWire != 0);
		if (logicWire == 0 || powerWire == 0)
			return;
		session.run(QStringLiteral("scope.add"), { { "signal", "K1.actuated" } });	// another lane first, when the example has K1
		const int before = int(scope.signalNames().size());
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		const Project& project = session.context().project;
		SheetView* view = window.showLocation(project.root, logicSheet);
		TEST_ASSERT(view != nullptr);
		if (!view)
			return;
		view->fit();
		QApplication::processEvents();
		OperateTool* tool = dynamic_cast<OperateTool*>(&view->tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const QPointF onWire = view->viewportPosition(logicWire).value_or(QPointF());

		// The operate menu on the wire: Add @#<wire> to Scope.
		QMenu* menu = tool->contextMenu(*view, onWire);
		QAction* add = actionNamed(menu, QStringLiteral("operate.menu.scope.net"));
		TEST_ASSERT(add != nullptr);
		if (add)
			add->trigger();
		delete menu;
		const QString wireText = QStringLiteral("@#") + QString::number(logicWire);
		TEST_ASSERT(scope.signalNames().contains(wireText));
		const int lane = int(scope.signalNames().indexOf(wireText));
		TEST_COMPARE(lane, before);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.05 } }).ok);
		QApplication::processEvents();
		scope.refresh();
		TEST_ASSERT(!scope.renderer()->lanes().empty() && !scope.renderer()->lanes()[std::size_t(lane)].trace.empty());

		// A click on the wire selects it and highlights its lane, in the table and the diagram.
		TEST_ASSERT(session.run(QStringLiteral("view.panel.scope"), { { "visible", true } }).ok);
		session.setSelection({});
		leftClick(*view, onWire);
		TEST_ASSERT(session.context().selection == std::vector<Id>{ logicWire });
		TEST_ASSERT(scope.highlightedLanes() == std::vector<int>{ lane });
		scope.refresh();
		TEST_ASSERT(scope.renderer()->lanes()[std::size_t(lane)].highlighted);
		QTreeWidget* lanes = UnitTest::Gui::find<QTreeWidget>("scope.lanes");
		TEST_ASSERT(lanes && lanes->topLevelItem(lane) && lanes->topLevelItem(lane)->font(0).bold());
		if (lane > 0 && lanes)
			TEST_ASSERT(!lanes->topLevelItem(0)->font(0).bold());
		// The press operated nothing: the document is unchanged and still simulating.
		TEST_ASSERT(session.context().simulating());

		// A power wire: no menu; a click selects it and the highlight goes.
		SheetView* powerView = window.showLocation(project.root, powerSheet);
		TEST_ASSERT(powerView != nullptr);
		if (powerView)
		{
			powerView->fit();
			QApplication::processEvents();
			OperateTool* powerTool = dynamic_cast<OperateTool*>(&powerView->tool());
			const QPointF onPower = powerView->viewportPosition(powerWire).value_or(QPointF());
			QMenu* none = powerTool ? powerTool->contextMenu(*powerView, onPower) : nullptr;
			TEST_ASSERT(powerTool && none == nullptr);
			delete none;
			leftClick(*powerView, onPower);
			TEST_ASSERT(session.context().selection == std::vector<Id>{ powerWire });
			TEST_ASSERT(scope.highlightedLanes().empty());
		}
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();

		// Edit mode: the selection highlights too.
		SheetView* editView = window.showLocation(project.root, logicSheet);
		TEST_ASSERT(editView != nullptr);
		session.setSelection({ logicWire });
		TEST_ASSERT(scope.highlightedLanes() == std::vector<int>{ lane });
		session.setSelection({});
		TEST_ASSERT(scope.highlightedLanes().empty());
	}
};

TEST_INSTANTIATE(TST_netScope);
