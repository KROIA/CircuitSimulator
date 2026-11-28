// @file TST_m6DoneWhen.h
// @brief The M6 done-when through the GUI (T-208; M6 plan: "a logic-controlled contactor example and its test script").
// (a) File > Open Example opens logic-contactor with its embedded test "Start and stop"; the Tests panel runs it
// privately: passed, 12 checks, 16 / 16 points, the document untouched.
// (b) Run Visibly replays the test in the window's simulation (threaded): the simulation runs and the 10 boolean
// expectations of the test are checked as replay results in Messages, all passed.
// (c) The logic wires change colour: on the Control sheet the wire from K4.Q1 (the RS flip-flop) to the timer K5 is
// drawn in the theme's logic-low colour while Q1 is off and in its logic-high colour once S1 started it (pixel probe;
// unthreaded, sim.advance drives the time). No dialog or menu opens.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/ExampleHelpers.h"
#include "tests/ParityHelpers.h"
#include "tests/TST_m4Helpers.h"
#include "tests/TST_replayUi.h"
#include <QApplication>
#include <QDockWidget>
#include <QTreeWidget>

namespace M6DoneWhenTestHelpers
{
	using namespace CircuitSimulator;

	const QString kExample = QStringLiteral("logic-contactor");
	const QString kTest = QStringLiteral("Start and stop");
	constexpr Id kControlSheet = 2;
	const QPointF kRsOutputWire(83.5, 51);	// the wire K4.Q1 (81, 51) to (86, 51), on to the timer K5 and DQ1 K6
	constexpr int kTolerance = 40;			// the largest colour distance that still counts as the wire's colour

	inline bool input(ProjectSession& session, const char* target, bool value, double seconds)
	{
		return session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", value } }).ok
			   && ParityTestHelpers::advance(session, seconds);
	}
}

class TST_m6DoneWhen : public UnitTest::Test
{
	TEST_CLASS(TST_m6DoneWhen)
public:
	TST_m6DoneWhen()
		: Test("TST_m6DoneWhen")
	{
		ADD_TEST(TST_m6DoneWhen::embeddedTestPasses);
		ADD_TEST(TST_m6DoneWhen::runVisiblyDrivesSimulation);
		ADD_TEST(TST_m6DoneWhen::logicWiresChangeColour);
	}

private:
	TEST_FUNCTION(embeddedTestPasses)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M6DoneWhenTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, kExample));
		const Project& project = session.context().project;
		TEST_COMPARE(project.properties.title, QStringLiteral("Logic-controlled contactor"));
		TEST_COMPARE(project.properties.author, QStringLiteral("CircuitSimulator"));
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root != nullptr && root->sheets().size() == 2);
		TestsPanel& tests = window.testsPanel();
		TEST_COMPARE(tests.entries(), QStringList({ kTest }));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.tests"), { { "visible", true } }).ok);
		TEST_ASSERT(window.findChild<QDockWidget*>(QStringLiteral("dock.tests"))->isVisible());
		const int steps = session.undoStack().count();

		TEST_ASSERT(tests.run(kTest));
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return !tests.isBusy(); }, 60000));
		TEST_ASSERT(tests.results().size() == 1 && tests.results().front().passed());
		QTreeWidget* tree = tests.resultTree();
		TEST_COMPARE(tree->topLevelItemCount(), 1);
		if (tree->topLevelItemCount() == 1)
		{
			const QTreeWidgetItem* row = tree->topLevelItem(0);
			TEST_COMPARE(row->text(0), kTest);
			TEST_COMPARE(row->text(1), QStringLiteral("passed"));
			TEST_COMPARE(row->text(2), QStringLiteral("16 / 16"));
			TEST_COMPARE(row->childCount(), 12);
		}
		// Private: the document, its undo stack and the mode stay as they were.
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(!session.context().simulating());
	}

	TEST_FUNCTION(runVisiblyDrivesSimulation)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M6DoneWhenTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(true);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, kExample));
		TEST_ASSERT(window.simulationControls().chooseSpeed(10));
		TestsPanel& tests = window.testsPanel();
		bool finished = false;
		QObject::connect(&tests, &TestsPanel::finished, &window, [&finished]() { finished = true; });
		TEST_ASSERT(tests.runVisibly(kTest));
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return finished; }, 60000));
		TEST_ASSERT(tests.results().size() == 1 && tests.results().front().passed());
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(session.context().replay != nullptr);
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return ReplayUiTestHelpers::rowsWith(QStringLiteral("test.passed")) == 10; }, 60000));
		TEST_COMPARE(ReplayUiTestHelpers::rowsWith(QStringLiteral("test.failed")), 0);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
	}

	TEST_FUNCTION(logicWiresChangeColour)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M6DoneWhenTestHelpers;
		using namespace ParityTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, kExample));
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "sheet", kControlSheet } }).ok);
		SheetView& view = window.sheetView();
		showArea(view, QRectF(70, 34, 30, 22));
		const Theme& theme = themeOf(view);
		TEST_ASSERT(distance(theme.logicLow, theme.logicHigh) > 2 * kTolerance);

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(input(session, "Q0.switchManual", true, 0.01));
		TEST_ASSERT(input(session, "Q0.switchManual", false, 0.05));
		TEST_ASSERT(flag(session, QStringLiteral("Q0.closed")) && !flag(session, QStringLiteral("K4.Q1")));
		const QImage off = shot(view);
		const int offLow = nearest(view, off, kRsOutputWire, theme.logicLow, 2);
		const int offHigh = nearest(view, off, kRsOutputWire, theme.logicHigh, 2);
		TEST_ASSERT_M(offLow <= kTolerance && offHigh > kTolerance, std::to_string(offLow) + " " + std::to_string(offHigh));

		TEST_ASSERT(input(session, "S1.switchManual", true, 0.05));
		TEST_ASSERT(input(session, "S1.switchManual", false, 0.05));
		TEST_ASSERT(flag(session, QStringLiteral("K4.Q1")) && flag(session, QStringLiteral("Q1.output")));
		const QImage on = shot(view);
		const int onLow = nearest(view, on, kRsOutputWire, theme.logicLow, 2);
		const int onHigh = nearest(view, on, kRsOutputWire, theme.logicHigh, 2);
		TEST_ASSERT_M(onHigh <= kTolerance && onLow > kTolerance, std::to_string(onLow) + " " + std::to_string(onHigh));

		TEST_ASSERT(input(session, "S2.switchManual", true, 0.05));
		TEST_ASSERT(input(session, "S2.switchManual", false, 0.05));
		TEST_ASSERT(!flag(session, QStringLiteral("K4.Q1")));
		const QImage stopped = shot(view);
		TEST_ASSERT(nearest(view, stopped, kRsOutputWire, theme.logicLow, 2) <= kTolerance);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_m6DoneWhen);
