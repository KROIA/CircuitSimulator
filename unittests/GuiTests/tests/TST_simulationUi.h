// @file TST_simulationUi.h
// @brief Simulation mode UI and the full operate tool (T-048): two-hand control with key sources F5 + F6, an action
// key winning over a window shortcut, Shift lock-press, Space starting and stopping, single step, inspection and
// hover text, the reset of a tripped source and the speed menu; a user shortcut (T-052) on an action key.
// Unthreaded: sim.advance drives the time; no sleeps.
// Keys go the way Qt's shortcut handling sends them (keyPress below), so the ShortcutOverride path is exercised.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "KeyRouting.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QTabWidget>
#include <QToolButton>
#include <QToolTip>

namespace SimulationUiTestHelpers
{
	using namespace CircuitSimulator;

	// A key press routed as Qt does it (KeyRouting.h): the view may claim it, else a window action fires.
	inline void keyPress(MainWindow& window, SheetView& view, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(QKeyCombination(modifiers, key)));
	}

	inline void keyRelease(SheetView& view, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QKeyEvent release(QEvent::KeyRelease, key, modifiers);
		QApplication::sendEvent(&view, &release);
	}

	inline bool viewClaims(SheetView& view, Qt::Key key)
	{
		QKeyEvent event(QEvent::ShortcutOverride, key, Qt::NoModifier);
		event.ignore();
		QApplication::sendEvent(&view, &event);
		return event.isAccepted();
	}

	inline void mouse(SheetView& view, QEvent::Type type, const QPointF& position, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers)
	{
		QMouseEvent event(type, position, view.mapToGlobal(position), Qt::LeftButton, buttons, modifiers);
		QApplication::sendEvent(&view, &event);
	}

	inline void click(SheetView& view, const QPointF& position, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		mouse(view, QEvent::MouseButtonPress, position, Qt::LeftButton, modifiers);
		mouse(view, QEvent::MouseButtonRelease, position, Qt::NoButton, modifiers);
	}

	inline bool flag(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok && result.data.toBool();
	}

	inline bool advance(ProjectSession& session, double seconds)
	{
		const bool ok = session.run(QStringLiteral("sim.advance"), { { "seconds", seconds } }).ok;
		QCoreApplication::processEvents();
		return ok;
	}

	// Opens the latch example unthreaded in a shown window.
	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		return ForeignInputGuardTestHelpers::showExposed(window) && window.openProject(QStringLiteral(":/examples/latch.csim"));
	}

	// Removes the self-hold (aux contact #10 with its wires 26 and 28): K1 is on only while S2 is closed.
	inline bool removeSelfHold(ProjectSession& session)
	{
		return session.run(QStringLiteral("edit.delete"), { { "element", QVariantList{ qulonglong(10), qulonglong(26), qulonglong(28) } } }).ok;
	}

	// Two-hand control: without the self-hold, S1 (NC) replaced by an NO pushbutton in series with S2. Returns the
	// new pushbutton's id (0 on failure).
	inline Id makeTwoHand(ProjectSession& session)
	{
		if (!removeSelfHold(session) || !session.run(QStringLiteral("edit.delete"), { { "element", qulonglong(4) } }).ok)
			return 0;
		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", QStringLiteral("Pushbutton NO") }, { "x", 8 }, { "y", 7 } });
		return placed.ok ? Id(placed.data.toULongLong()) : 0;
	}

	inline bool bindKey(ProjectSession& session, Id instance, const QString& key)
	{
		return session.run(QStringLiteral("edit.setActionBinding"),
						   { { "instance", QStringLiteral("#%1").arg(instance) }, { "key", "switchManual" },
							 { "binding", QVariantList{ QVariantMap{ { "kind", "key" }, { "key", key }, { "mode", "hold" } } } } }).ok;
	}

	inline OperateTool* operateTool(MainWindow& window)
	{
		return dynamic_cast<OperateTool*>(&window.sheetView().tool());
	}

	inline bool selectRibbonTab(const QString& tab)
	{
		QWidget* page = UnitTest::Gui::find<QWidget>(tab);
		QWidget* parent = page ? page->parentWidget() : nullptr;
		while (parent && !qobject_cast<QTabWidget*>(parent))
			parent = parent->parentWidget();
		QTabWidget* tabs = qobject_cast<QTabWidget*>(parent);
		return tabs && UnitTest::Gui::selectTab(tabs, tabs->tabText(tabs->indexOf(page)));
	}
}

class TST_simulationUi : public UnitTest::Test
{
	TEST_CLASS(TST_simulationUi)
public:
	TST_simulationUi()
		: Test("TST_simulationUi")
	{
		ADD_TEST(TST_simulationUi::twoHandControl);
		ADD_TEST(TST_simulationUi::actionKeyWinsOverShortcut);
		ADD_TEST(TST_simulationUi::shiftLockPress);
		ADD_TEST(TST_simulationUi::spaceStartsAndStops);
		ADD_TEST(TST_simulationUi::reboundStopKeepsActionKey);
		ADD_TEST(TST_simulationUi::singleStep);
		ADD_TEST(TST_simulationUi::inspectAndHover);
		ADD_TEST(TST_simulationUi::probeToolTip);
		ADD_TEST(TST_simulationUi::resetTrippedSource);
		ADD_TEST(TST_simulationUi::speedMenu);
	}

private:
	// F5 on S2 and F6 on the new pushbutton, in series: K1 only while both are held.
	TEST_FUNCTION(twoHandControl)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		const Id second = makeTwoHand(session);
		TEST_ASSERT(second != 0);
		TEST_ASSERT(bindKey(session, 6, QStringLiteral("F5")));
		TEST_ASSERT(bindKey(session, second, QStringLiteral("F6")));
		SheetView& view = window.sheetView();
		TEST_ASSERT(!viewClaims(view, Qt::Key_F5));	// keys are inputs only while simulating
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(viewClaims(view, Qt::Key_F5) && viewClaims(view, Qt::Key_F6));

		keyPress(window, view, Qt::Key_F5);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT_M(!flag(session, "K1.on"), "one hand is not enough");
		keyPress(window, view, Qt::Key_F6);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT_M(flag(session, "K1.on"), "both hands pull K1 in");
		QKeyEvent repeat(QEvent::KeyPress, Qt::Key_F6, Qt::NoModifier, QString(), true);
		QApplication::sendEvent(&view, &repeat);	// auto-repeat adds nothing
		keyRelease(view, Qt::Key_F5);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT_M(!flag(session, "K1.on"), "releasing one hand drops K1");
		keyRelease(view, Qt::Key_F6);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, "K1.on"));
		TEST_COMPARE(session.context().runner->stimulusLog().size(), size_t(4));	// two presses, two releases
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// A key bound to an action wins over the window's shortcut with that key (C: view.toggleFlow) while simulating.
	TEST_FUNCTION(actionKeyWinsOverShortcut)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(removeSelfHold(session));
		TEST_ASSERT(bindKey(session, 6, QStringLiteral("C")));
		SheetView& view = window.sheetView();
		TEST_ASSERT(!viewClaims(view, Qt::Key_C));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		const bool flow = view.flowVisible();

		keyPress(window, view, Qt::Key_C);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(flag(session, "K1.on"));
		TEST_COMPARE(view.flowVisible(), flow);	// the shortcut did not fire
		keyRelease(view, Qt::Key_C);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, "K1.on"));

		// A key no action uses still reaches its shortcut.
		TEST_ASSERT(!viewClaims(view, Qt::Key_F));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Shift+click holds S2 after the release until the next click.
	TEST_FUNCTION(shiftLockPress)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(removeSelfHold(session));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		SheetView& view = window.sheetView();
		OperateTool* tool = operateTool(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const std::optional<QPointF> s2 = view.viewportPosition(QStringLiteral("S2"));
		const std::optional<QPointF> h1 = view.viewportPosition(QStringLiteral("H1"));
		TEST_ASSERT(s2 && h1);

		// A plain click: K1 only while pressed.
		click(view, *s2);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, "K1.on"));

		// Shift+click: locked on.
		click(view, *s2, Qt::ShiftModifier);
		TEST_ASSERT(advance(session, 0.5));
		TEST_ASSERT_M(flag(session, "K1.on"), "the lock-press keeps K1 on");
		TEST_COMPARE(tool->locked().size(), qsizetype(1));
		TEST_ASSERT(advance(session, 0.5));
		TEST_ASSERT(flag(session, "K1.on"));

		// The next click on it releases it.
		click(view, *s2);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, "K1.on"));
		TEST_ASSERT(tool->locked().isEmpty());

		// A click elsewhere releases it too.
		click(view, *s2, Qt::ShiftModifier);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(flag(session, "K1.on"));
		click(view, *h1);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, "K1.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	TEST_FUNCTION(spaceStartsAndStops)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		keyPress(window, view, Qt::Key_Space);
		TEST_ASSERT_M(session.context().simulating(), "Space starts");
		TEST_ASSERT(operateTool(window) != nullptr);
		TEST_ASSERT(!viewClaims(view, Qt::Key_Space));	// no action uses it
		keyPress(window, view, Qt::Key_Space);
		TEST_ASSERT_M(!session.context().simulating(), "Space stops");
		keyPress(window, view, Qt::Key_Space);
		TEST_ASSERT(session.context().simulating());
		keyPress(window, view, Qt::Key_Space);
		TEST_ASSERT(!session.context().simulating());
	}

	// sim.stop rebound by the user (T-052) to F7, the key of an action: in the view the action key wins; Space no
	// longer stops. Back to the default, Space stops again.
	TEST_FUNCTION(reboundStopKeepsActionKey)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(removeSelfHold(session));
		TEST_ASSERT(bindKey(session, 6, QStringLiteral("F7")));
		AppSettingsStore& settings = AppSettingsStore::instance();
		TEST_ASSERT(settings.setShortcut(QStringLiteral("sim.stop"), QKeySequence(Qt::Key_F7)));
		TEST_COMPARE(window.actionHub().action(QStringLiteral("sim.stop"))->shortcut(), QKeySequence(Qt::Key_F7));
		SheetView& view = window.sheetView();
		keyPress(window, view, Qt::Key_Space);
		TEST_ASSERT_M(session.context().simulating(), "Space still starts");

		keyPress(window, view, Qt::Key_F7);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT_M(session.context().simulating(), "the action key wins over the rebound sim.stop");
		TEST_ASSERT(flag(session, "K1.on"));
		keyRelease(view, Qt::Key_F7);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, "K1.on"));
		keyPress(window, view, Qt::Key_Space);
		TEST_ASSERT_M(session.context().simulating(), "Space is no stop key any more");

		settings.resetShortcut(QStringLiteral("sim.stop"));
		keyPress(window, view, Qt::Key_Space);
		TEST_ASSERT_M(!session.context().simulating(), "Space stops again");
	}

	TEST_FUNCTION(singleStep)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(selectRibbonTab("ribbon.tab.simulation"));
		QToolButton* step = UnitTest::Gui::find<QToolButton>("ribbon.sim.step");
		TEST_ASSERT(step && !step->isEnabled());
		TEST_ASSERT(UnitTest::Gui::find<QToolButton>("ribbon.sim.speed") != nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QToolButton>("ribbon.sim.saveRecording") != nullptr);
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QToolButton>("ribbon.sim.start")));
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(advance(session, 0.05));
		const double before = session.context().runner->frame()->time;
		const double stepSeconds = session.context().project.settings.simulationStepMs / 1000.0;

		TEST_ASSERT(step->isEnabled());
		TEST_ASSERT(UnitTest::Gui::click(step));
		QCoreApplication::processEvents();
		TEST_COMPARE_F(session.context().runner->frame()->time, before + stepSeconds, 1e-9);
		TEST_ASSERT(window.sheetView().frame() && window.sheetView().frame() == session.context().runner->frame());
		TEST_ASSERT(UnitTest::Gui::click(step));
		TEST_COMPARE_F(session.context().runner->frame()->time, before + 2 * stepSeconds, 1e-9);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// A click on a part without a mouse binding selects it; the hover text shows its signals and a pin's potential.
	TEST_FUNCTION(inspectAndHover)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(advance(session, 0.01));	// the start frame has no electrical solution yet
		SheetView& view = window.sheetView();
		const std::optional<QPointF> h1 = view.viewportPosition(QStringLiteral("H1"));
		const std::optional<QPointF> pin = view.viewportPosition(QStringLiteral("G1"), QStringLiteral("+"));
		const std::optional<QPointF> rail = view.viewportPosition(Id(21));
		TEST_ASSERT(h1 && rail);
		if (!h1 || !rail)
			return;

		click(view, *h1);
		TEST_ASSERT(session.context().selection == std::vector<Id>{ 18 });
		TEST_ASSERT(session.context().simulating());
		TEST_COMPARE(session.context().runner->stimulusLog().size(), size_t(0));

		const OperateTool* tool = operateTool(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const QString part = tool->toolTip(view, *h1);
		TEST_ASSERT_M(part.startsWith(QStringLiteral("H1")), part.toStdString());
		TEST_ASSERT_M(part.contains(QStringLiteral("on: ")), part.toStdString());
		const QString wire = tool->toolTip(view, *rail);
		TEST_ASSERT_M(wire.startsWith(QStringLiteral("Wire\n")) && wire.contains(QStringLiteral(" V")), wire.toStdString());
		if (pin)
		{
			const QString text = tool->toolTip(view, *pin);
			TEST_ASSERT_M(text.contains(QStringLiteral(" V")) && text.contains(QStringLiteral(" A")), text.toStdString());
		}
		TEST_ASSERT(tool->toolTip(view, QPointF(-500, -500)).isEmpty());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(tool->toolTip(view, *h1).isEmpty());	// edit mode: no tooltip
	}

	// I-036: in simulation mode a tool tip event over a pin shows the probe text in a QToolTip; after a fit and a press
	// on S2 (the latch holds), as a user hovers a pin. The tip is shown without the system's slide or fade effect.
	TEST_FUNCTION(probeToolTip)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		const ForeignInputGuardTestHelpers::InstantToolTips instant;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		QCoreApplication::processEvents();
		view.fit();
		QCoreApplication::processEvents();
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(advance(session, 0.01));
		const std::optional<QPointF> s2 = view.viewportPosition(QStringLiteral("S2"));
		TEST_ASSERT(s2.has_value());
		if (!s2)
			return;
		mouse(view, QEvent::MouseButtonPress, *s2, Qt::LeftButton, Qt::NoModifier);
		TEST_ASSERT(advance(session, 0.2));
		mouse(view, QEvent::MouseButtonRelease, *s2, Qt::NoButton, Qt::NoModifier);
		TEST_ASSERT(advance(session, 1.0));
		TEST_ASSERT(flag(session, QStringLiteral("K1.on")));
		const std::optional<QPointF> a1 = view.viewportPosition(QStringLiteral("K1"), QStringLiteral("A1"));
		TEST_ASSERT(a1.has_value());
		if (!a1)
			return;
		const QPoint local = a1->toPoint();
		mouse(view, QEvent::MouseMove, QPointF(local), Qt::NoButton, Qt::NoModifier);
		QHelpEvent help(QEvent::ToolTip, local, view.mapToGlobal(local));
		QApplication::sendEvent(&view, &help);
		for (int k = 0; k < 10; ++k)
			QCoreApplication::processEvents();
		const QLabel* tip = nullptr;
		for (QWidget* widget : QApplication::topLevelWidgets())
			if (widget->inherits("QTipLabel") && widget->isVisible())
				tip = qobject_cast<const QLabel*>(widget);
		TEST_ASSERT_M(tip != nullptr, "the probe tool tip shows");
		if (tip)
			TEST_ASSERT_M(tip->text().contains(QStringLiteral("K1.A1")) && tip->text().contains(QStringLiteral(" V")), tip->text().toStdString());
		QToolTip::hideText();
		QCoreApplication::processEvents();
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// A short across the rails trips G1; a click on it sends `reset`.
	TEST_FUNCTION(resetTrippedSource)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"),
								{ { "points", QVariantList{ QVariantList{ 30, 4 }, QVariantList{ 34, 4 }, QVariantList{ 34, 20 }, QVariantList{ 30, 20 } } } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(advance(session, 1.0));
		TEST_ASSERT(flag(session, "G1.tripped"));
		SheetView& view = window.sheetView();
		const std::optional<QPointF> g1 = view.viewportPosition(QStringLiteral("G1"));
		TEST_ASSERT(g1.has_value());
		if (!g1)
			return;
		click(view, *g1);
		TEST_ASSERT(advance(session, 0.01));
		const std::vector<Stimulus> applied = session.context().runner->stimulusLog();
		TEST_COMPARE(applied.size(), size_t(2));	// reset pressed and released
		TEST_ASSERT(!applied.empty() && applied.front().action == QLatin1String("reset") && applied.front().value);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// The speed menu: the choice goes to sim.speed while simulating.
	TEST_FUNCTION(speedMenu)
	{
		TEST_START;
		using namespace SimulationUiTestHelpers;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		SimulationControls& controls = window.simulationControls();
		TEST_COMPARE(controls.speed(), 1.0);
		TEST_ASSERT(controls.speedMenu() != nullptr);
		if (!controls.speedMenu())
			return;
		const QList<QAction*> entries = controls.speedMenu()->actions();
		TEST_COMPARE(std::count_if(entries.begin(), entries.end(), [](const QAction* entry) { return !entry->isSeparator(); }),
					 qsizetype(SimulationControls::speeds().size()));
		TEST_ASSERT(!controls.chooseSpeed(3));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QAction* five = controls.speedChoice(5);
		TEST_ASSERT(five != nullptr);
		if (!five)
			return;
		five->trigger();
		TEST_COMPARE(controls.speed(), 5.0);
		TEST_ASSERT(five->isChecked());
		TEST_COMPARE_F(session.context().runner->speed(), 5.0, 1e-12);
		TEST_ASSERT(window.actionHub().action(QStringLiteral("sim.speed"))->text().contains(QStringLiteral("5")));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_simulationUi);
