// @file TST_scopeUi.h
// @brief The Scope panel (T-173): Q1.output added from the operate tool's menu and K1.output from a Properties live row
// show as two lanes in dock.scope; after the star-delta start the cursors, set by clicks that snap to the edges, read
// Δt = 3.0 s within one step; the lane list moves and removes; scope.export writes the SVG; scope.clear and another
// project empty it. T-174: the example opens with its eight saved lanes, which scope.clear removes first; F1 and Q0
// are switched on before S1. Unthreaded runs; no dialog opens (the export names its file).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "render/HitTest.h"
#include "render/TraceRenderer.h"
#include "ui/ScopePanel.h"
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QFile>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QTreeWidget>

namespace ScopeUiTestHelpers
{
	using namespace CircuitSimulator;

	inline QAction* actionNamed(QMenu* menu, const QString& name)
	{
		if (!menu)
			return nullptr;
		for (QAction* action : menu->actions())
		{
			if (action->objectName() == name)
				return action;
			if (QAction* inner = action->menu() ? actionNamed(action->menu(), name) : nullptr)
				return inner;
		}
		return nullptr;
	}

	// The first time `trace` turns true after `after`; -1 when never.
	inline double risesAt(const Trace* trace, double after)
	{
		if (trace)
			for (const TracePoint& point : *trace)
				if (point.time > after && point.value == LiteralValue(true))
					return point.time;
		return -1.0;
	}

	inline void click(QWidget& widget, const QPointF& position, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QMouseEvent press(QEvent::MouseButtonPress, position, widget.mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, modifiers);
		QApplication::sendEvent(&widget, &press);
		QMouseEvent release(QEvent::MouseButtonRelease, position, widget.mapToGlobal(position), Qt::LeftButton, Qt::NoButton, modifiers);
		QApplication::sendEvent(&widget, &release);
	}
}

class TST_scopeUi : public UnitTest::Test
{
	TEST_CLASS(TST_scopeUi)
public:
	TST_scopeUi()
		: Test("TST_scopeUi")
	{
		ADD_TEST(TST_scopeUi::cursorsReadTimerDelay);
	}

private:
	// stardelta-doc: the operate tool's menu on the Q1 coil adds Q1.output, the Properties live row of the K1 timer adds
	// K1.output; S1 starts; clicks near the rising edges snap cursor 1 to Q1 and (Shift) cursor 2 to K1: Δt = 3.0 s.
	TEST_FUNCTION(cursorsReadTimerDelay)
	{
		TEST_START;
		using namespace ScopeUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/stardelta-doc.csim")));
		ScopePanel& scope = window.scopePanel();
		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>("dock.scope");
		TEST_ASSERT(dock != nullptr && !dock->isVisible());
		TEST_COMPARE(scope.signalNames().size(), 8);	// the example's saved lanes (T-174)
		TEST_ASSERT(window.actionHub().run(QStringLiteral("scope.clear")).ok);
		TEST_ASSERT(scope.signalNames().isEmpty());
		scope.setTimeWindow(10.0);	// the example saves "All"; this test reads a 10 s window
		TEST_ASSERT(window.actionHub().action(QStringLiteral("view.panel.scope")) != nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("ribbon.view.panel.scope") != nullptr || UnitTest::Gui::find<QWidget>("ribbon.scope.clear") != nullptr);

		const Project& project = session.context().project;
		const Definition* root = project.definition(project.root);
		const SignalRef q1 = signalFromText(project, project.root, QStringLiteral("Q1.output")).ref;
		const SignalRef k1 = signalFromText(project, project.root, QStringLiteral("K1.output")).ref;
		const Instance* coil = root ? root->instance(q1.instance) : nullptr;
		const Sheet* sheet = root ? root->sheetOf(q1.instance) : nullptr;
		TEST_ASSERT(coil && sheet && k1.instance != 0);
		if (!coil || !sheet || !dock)
			return;
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		SheetView* view = window.showLocation(project.root, sheet->id());
		TEST_ASSERT(view != nullptr);
		if (!view)
			return;
		view->fit();
		QApplication::processEvents();

		// The operate tool's menu on Q1's coil: Add to Scope > output.
		OperateTool* tool = dynamic_cast<OperateTool*>(&view->tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		QMenu* menu = tool->contextMenu(*view, view->toViewport(instanceBounds(project, *coil).center()));
		TEST_ASSERT(menu != nullptr);
		QAction* addQ1 = actionNamed(menu, QStringLiteral("operate.menu.scope.output"));
		TEST_ASSERT(addQ1 != nullptr && addQ1->text() == QStringLiteral("Q1.output"));
		if (addQ1)
			addQ1->trigger();
		delete menu;
		QApplication::processEvents();
		TEST_COMPARE(scope.signalNames(), QStringList{ "Q1.output" });
		TEST_ASSERT(dock->isVisible());

		// The Properties live row of K1: its menu adds K1.output.
		// The operate tool's menu selects the part it opens on: the K1 timer, for the Properties panel.
		const Sheet* timerSheet = root->sheetOf(k1.instance);
		SheetView* timerView = timerSheet ? window.showLocation(project.root, timerSheet->id()) : nullptr;
		TEST_ASSERT(timerView != nullptr && root->instance(k1.instance) != nullptr);
		if (!timerView || !root->instance(k1.instance))
			return;
		timerView->fit();
		QApplication::processEvents();
		OperateTool* timerTool = dynamic_cast<OperateTool*>(&timerView->tool());
		if (timerTool)
			delete timerTool->contextMenu(*timerView, timerView->toViewport(instanceBounds(project, *root->instance(k1.instance)).center()));
		session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } });
		QApplication::processEvents();
		TEST_ASSERT(session.context().selection == std::vector<Id>{ k1.instance });
		QLabel* row = UnitTest::Gui::find<QLabel>("properties.live.output");
		TEST_ASSERT(row != nullptr);
		QMenu* rowMenu = row ? ScopePanel::signalMenu(row) : nullptr;
		QAction* addK1 = actionNamed(rowMenu, QStringLiteral("scope.menu.add"));
		TEST_ASSERT(addK1 != nullptr && addK1->text().contains(QStringLiteral("K1.output")));
		if (addK1)
			addK1->trigger();
		delete rowMenu;
		QApplication::processEvents();
		TEST_COMPARE(scope.signalNames(), QStringList({ "Q1.output", "K1.output" }));
		TEST_COMPARE(session.run(QStringLiteral("scope.add"), { { "signal", "k1.output" } }).data.toString(), QString("K1.output"));	// once
		TEST_COMPARE(scope.signalNames().size(), 2);

		// F1 and Q0 switched on, S1 starts the star-delta sequence; K1's on-delay closes 3 s after Q1.
		// (The run is at 0 s: the inputs apply now, the advance to 0.02 s takes the clicks.)
		for (const bool down : { true, false })
		{
			for (const char* target : { "F1.switchManual", "Q0.switchManual" })
				TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", down } }).ok);
			TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok);
		}
		TEST_ASSERT(session.run(QStringLiteral("query.signal"), { { "signal", "Q0.closed" } }).data.toBool());
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", true }, { "time", 0.1 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", false }, { "time", 0.2 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "to", 3.5 } }).ok);
		QApplication::processEvents();
		const std::shared_ptr<const Frame> frame = session.context().runner->frame();
		const double q1On = risesAt(frame->trace(q1), 0.0);
		const double k1On = risesAt(frame->trace(k1), 0.0);
		TEST_ASSERT_M(q1On > 0.1 && q1On < 0.3, std::to_string(q1On));
		TEST_ASSERT_M(std::abs(k1On - q1On - 3.0) <= Simulation::defaultStep + 1e-9, std::to_string(k1On));

		scope.refresh();
		TEST_ASSERT(scope.renderer() != nullptr && scope.renderer()->lanes().size() == 2);
		TEST_ASSERT(!scope.diagram().image().isNull());
		const TraceRenderer::Layout& layout = scope.layout();
		TEST_ASSERT(layout.lanes.size() == 2 && layout.to > 3.5);
		// Clicks a few pixels right of the edges: they snap to them.
		const double y = layout.lanes.empty() ? 10.0 : layout.lanes[0].center().y();
		click(scope.diagram(), QPointF(layout.xOf(q1On) + 3, y));
		click(scope.diagram(), QPointF(layout.xOf(k1On) + 3, y), Qt::ShiftModifier);
		TEST_ASSERT(scope.cursor(0) && std::abs(*scope.cursor(0) - q1On) < 1e-9);
		TEST_ASSERT(scope.cursor(1) && std::abs(*scope.cursor(1) - k1On) < 1e-9);
		const std::optional<double> delta = scope.delta();
		TEST_ASSERT(delta && std::abs(*delta - 3.0) <= Simulation::defaultStep + 1e-9);
		QLabel* readout = UnitTest::Gui::find<QLabel>("scope.readout");
		TEST_ASSERT_M(readout && readout->text().contains(QStringLiteral("3")) && readout->text().contains(QStringLiteral("Δt")),
					  readout ? readout->text().toStdString() : std::string());
		QTreeWidget* lanes = UnitTest::Gui::find<QTreeWidget>("scope.lanes");
		TEST_ASSERT(lanes && lanes->topLevelItemCount() == 2);
		if (lanes && lanes->topLevelItemCount() == 2)
		{
			TEST_COMPARE(lanes->topLevelItem(0)->text(0), QString("Q1.output"));
			TEST_COMPARE(lanes->topLevelItem(1)->text(1), scope.renderer()->valueText(1, *scope.cursor(0)));
			TEST_COMPARE(lanes->topLevelItem(1)->text(2), scope.renderer()->valueText(1, *scope.cursor(1)));
		}

		// Export the SVG (named file: no dialog), then reorder and clear.
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString svg = dir.filePath(QStringLiteral("scope.svg"));
		TEST_ASSERT(session.run(QStringLiteral("scope.export"), { { "file", svg } }).ok);
		QFile written(svg);
		TEST_ASSERT(written.open(QIODevice::ReadOnly));
		const QByteArray content = written.readAll();
		TEST_ASSERT(content.contains("<svg") && content.contains("Q1.output") && content.contains("K1.output"));
		written.close();
		const QString csv = dir.filePath(QStringLiteral("scope.csv"));
		TEST_ASSERT(session.run(QStringLiteral("scope.export"), { { "file", csv } }).ok && QFile::exists(csv));
		TEST_ASSERT(!session.run(QStringLiteral("scope.export"), { { "file", dir.filePath("scope.txt") } }).ok);
		scope.moveLane(1, 0);
		TEST_COMPARE(scope.signalNames(), QStringList({ "K1.output", "Q1.output" }));
		TEST_ASSERT(session.run(QStringLiteral("scope.remove"), { { "signal", "Q1.output" } }).ok);
		TEST_COMPARE(scope.signalNames(), QStringList{ "K1.output" });
		TEST_ASSERT(window.actionHub().run(QStringLiteral("scope.clear")).ok);
		TEST_ASSERT(scope.signalNames().isEmpty() && !scope.cursor(0) && !scope.cursor(1));
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("scope.export"))->isEnabled());
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_scopeUi);
