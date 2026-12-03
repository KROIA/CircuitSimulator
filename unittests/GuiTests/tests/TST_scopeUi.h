// @file TST_scopeUi.h
// @brief The Scope panel (T-173): Q1.output added from the operate tool's menu and K1.output from a Properties live row
// show as two lanes in dock.scope; after the star-delta start the cursors, set by clicks that snap to the edges, read
// Δt = 3.0 s within one step; the lane list moves and removes; scope.export writes the SVG; scope.clear and another
// project empty it. T-174: the example opens with its seven saved lanes, which scope.clear removes first; F1 and Q0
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
#include <QComboBox>
#include <QDockWidget>
#include <QFile>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QWheelEvent>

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

	// Wheel notches with Ctrl at a point of the diagram (T-229: zooms).
	inline void ctrlWheel(QWidget& widget, const QPointF& position, int notches)
	{
		QWheelEvent event(position, widget.mapToGlobal(position), QPoint(), QPoint(0, notches * 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase,
						  false);
		QApplication::sendEvent(&widget, &event);
	}

	inline void key(QWidget& widget, int code)
	{
		QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier);
		QApplication::sendEvent(&widget, &press);
		QKeyEvent release(QEvent::KeyRelease, code, Qt::NoModifier);
		QApplication::sendEvent(&widget, &release);
	}

	// The texts of an SVG joined in order (QSvgGenerator splits a text where the font falls back, e.g. at "Δ").
	inline QString svgText(const QByteArray& svg)
	{
		QString text;
		const QRegularExpression item(QStringLiteral(">([^<]*)</text>"));
		for (QRegularExpressionMatchIterator it = item.globalMatch(QString::fromUtf8(svg)); it.hasNext();)
			text += it.next().captured(1);
		return text;
	}

	inline QString firstCode(const CommandResult& result)
	{
		return result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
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
		ADD_TEST(TST_scopeUi::zoomAndAlias);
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
		TEST_COMPARE(scope.signalNames().size(), 7);	// the example's saved lanes (T-174; M1.current dropped, T-231)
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
		// T-229: the readout has the frequency of Δt, as the diagram's arrow.
		TEST_ASSERT_M(readout && readout->text().contains(TraceRenderer::deltaText(*delta)) && readout->text().contains(QStringLiteral("1/Δt = 0")),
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
		TEST_ASSERT_M(svgText(content).contains(TraceRenderer::deltaText(*delta)), svgText(content).toStdString());	// the Δt arrow (T-229)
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

	// T-229: Ctrl+wheel over the diagram zooms around the time under the mouse (Follow off, the Custom entry, 10 ms ..
	// the recorded end), Show All goes back to All. scope.alias names a lane (table, diagram, CSV and SVG; the notation
	// as tooltip), is one undo step, and F2 in the lane table edits it; the alias saves with the project.
	TEST_FUNCTION(zoomAndAlias)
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
		TEST_ASSERT(dock != nullptr);
		if (!dock)
			return;
		dock->show();
		const QStringList names = scope.signalNames();
		TEST_ASSERT(names.size() >= 2);
		if (names.size() < 2)
			return;
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "to", 4.0 } }).ok);
		QApplication::processEvents();
		const double end = session.context().runner->frame()->time;
		scope.setTimeWindow(0.0);
		scope.refresh();
		QComboBox* box = UnitTest::Gui::find<QComboBox>("scope.window");
		TEST_ASSERT(box != nullptr && box->count() == 5);
		TEST_ASSERT(scope.renderer() != nullptr);
		if (!box || !scope.renderer())
			return;

		// One notch up at 1 s: the window is narrower by kZoomStep, 1 s stays under the mouse.
		const double y = scope.layout().plot.center().y();
		ctrlWheel(scope.diagram(), QPointF(scope.layout().xOf(1.0), y), 1);
		TEST_ASSERT(!scope.follow());
		TEST_ASSERT_M(std::abs(scope.timeWindow() - end / ScopePanel::kZoomStep) < 1e-9, std::to_string(scope.timeWindow()));
		TEST_ASSERT_M(std::abs(scope.view().from - (1.0 - 1.0 / ScopePanel::kZoomStep)) < 1e-6, std::to_string(scope.view().from));
		TEST_COMPARE(box->count(), 6);
		TEST_COMPARE(box->currentIndex(), 5);
		TEST_COMPARE(box->currentData().toDouble(), scope.timeWindow());
		TEST_ASSERT(box->currentText().contains(TraceRenderer::durationText(scope.timeWindow())));
		// Many notches: not below 10 ms, and back out not beyond the recorded end.
		for (int k = 0; k < 40; ++k)
		{
			scope.refresh();
			ctrlWheel(scope.diagram(), QPointF(scope.layout().xOf(2.0), y), 1);
		}
		TEST_ASSERT_M(std::abs(scope.timeWindow() - TraceRenderer::kMinWindow) < 1e-12, std::to_string(scope.timeWindow()));
		const TimingView narrow = scope.view();
		TEST_ASSERT_M(narrow.from <= 2.0 + 1e-6 && narrow.to >= 2.0 - 1e-6, std::to_string(narrow.from));
		for (int k = 0; k < 60; ++k)
		{
			scope.refresh();
			ctrlWheel(scope.diagram(), QPointF(scope.layout().xOf(2.0), y), -1);
		}
		TEST_ASSERT_M(std::abs(scope.timeWindow() - end) < 1e-9, std::to_string(scope.timeWindow()));
		// A preset removes the Custom entry; Show All (Ctrl+0) gives All.
		scope.setTimeWindow(5.0);
		TEST_ASSERT(box->count() == 5 && box->currentIndex() == 1);
		scope.zoomAt(2.0, 0.5);
		TEST_COMPARE(box->count(), 6);
		QAction* showAll = scope.findChild<QAction*>(QStringLiteral("scope.showAll"));
		TEST_ASSERT(showAll != nullptr && showAll->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_0));
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("scope.showAllButton") != nullptr);
		if (showAll)
			showAll->trigger();
		TEST_COMPARE(scope.timeWindow(), 0.0);
		TEST_ASSERT(box->count() == 5 && box->currentIndex() == 4);

		// The alias of the first lane: the table, the tooltip, the diagram and the saved lane; one undo step.
		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("scope.alias"), { { "signal", names[0] }, { "alias", "Main contactor" } }).ok);
		TEST_COMPARE(scope.aliases()[0], QString("Main contactor"));
		TEST_COMPARE(scope.signalNames(), names);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.context().project.scope.traces[0].alias, QString("Main contactor"));
		QTreeWidget* lanes = UnitTest::Gui::find<QTreeWidget>("scope.lanes");
		TEST_ASSERT(lanes != nullptr && lanes->topLevelItemCount() == names.size());
		if (!lanes || lanes->topLevelItemCount() != names.size())
			return;
		TEST_COMPARE(lanes->topLevelItem(0)->text(0), QString("Main contactor"));
		TEST_COMPARE(lanes->topLevelItem(0)->toolTip(0), names[0]);
		scope.refresh();
		TEST_COMPARE(scope.renderer()->lanes()[0].name, QString("Main contactor"));
		TEST_COMPARE(scope.renderer()->lanes()[1].name, names[1]);
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString csv = dir.filePath(QStringLiteral("alias.csv"));
		const QString svg = dir.filePath(QStringLiteral("alias.svg"));
		TEST_ASSERT(session.run(QStringLiteral("scope.export"), { { "file", csv } }).ok && session.run(QStringLiteral("scope.export"), { { "file", svg } }).ok);
		{
			QFile csvFile(csv);
			TEST_ASSERT(csvFile.open(QIODevice::ReadOnly));
			const QByteArray header = csvFile.readLine();
			TEST_ASSERT_M(header.startsWith("time,Main contactor," + names[1].toUtf8()), header.toStdString());
			QFile svgFile(svg);
			TEST_ASSERT(svgFile.open(QIODevice::ReadOnly) && svgFile.readAll().contains("Main contactor"));
		}
		TEST_COMPARE(firstCode(session.run(QStringLiteral("scope.alias"), { { "signal", "X9.output" }, { "alias", "x" } })), QString("command.badArgument"));

		// F2 in the lane table edits the name; Enter sets it as the alias of the second lane.
		lanes->setCurrentItem(lanes->topLevelItem(1));
		key(*lanes, Qt::Key_F2);
		QLineEdit* editor = qobject_cast<QLineEdit*>(lanes->indexWidget(lanes->model()->index(1, 0)));
		TEST_ASSERT(editor != nullptr);
		if (editor)
		{
			TEST_COMPARE(editor->text(), names[1]);
			editor->setText(QStringLiteral("Star"));
			key(*editor, Qt::Key_Return);
		}
		QApplication::processEvents();
		TEST_COMPARE(scope.aliases()[1], QString("Star"));
		TEST_COMPARE(session.undoStack().count(), steps + 2);

		// Undo and redo (edit mode): the saved alias and the panel follow.
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(scope.aliases()[1].isEmpty() && scope.aliases()[0] == QLatin1String("Main contactor"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(scope.aliases()[0].isEmpty());
		TEST_ASSERT(session.context().project.scope.traces[0].alias.isEmpty());
		TEST_COMPARE(lanes->topLevelItem(0)->text(0), names[0]);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(scope.aliases()[0], QString("Main contactor"));
		TEST_COMPARE(session.context().project.scope.traces[0].alias, QString("Main contactor"));
		// The notation as alias clears it.
		TEST_ASSERT(session.run(QStringLiteral("scope.alias"), { { "signal", names[1] }, { "alias", names[1] } }).ok);
		TEST_ASSERT(scope.aliases()[1].isEmpty());

		// Saved and opened again: the alias is back on its lane.
		const QString path = dir.filePath(QStringLiteral("alias.csim"));
		TEST_ASSERT(session.run(QStringLiteral("file.saveAs"), { { "path", path } }).ok);
		TEST_ASSERT(window.openProject(path));
		TEST_COMPARE(scope.signalNames(), names);
		TEST_COMPARE(scope.aliases()[0], QString("Main contactor"));
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_scopeUi);
