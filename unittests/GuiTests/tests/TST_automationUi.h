// @file TST_automationUi.h
// @brief Automation UI (T-206): Tools > Automation (Scripts, Tests, Run All Tests); a macro in the Scripts panel places
// and wires two parts and one undo takes both back; the Tests panel shows an embedded test passing (fixture
// tests/embedded.csim; T-208 swaps it for the shipped example with tests), a failing result jumps to its part, Run
// Visibly replays a test in the user's simulation, and the window's event loop keeps ticking while a test runs on the
// panel's worker. No file dialog opens: the panels' path-taking methods are used.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m4Helpers.h"
#include "tests/TST_replayUi.h"
#include "ScriptEngine.h"
#include <QDockWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

namespace AutomationUiTestHelpers
{
	using namespace CircuitSimulator;

	const QString kLamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");

	// The positions of a lamp's pins when placed at (x, y): placed in `session` (it has the window's libraries) and
	// undone again.
	inline std::vector<QPoint> lampPins(ProjectSession& session, int x, int y)
	{
		std::vector<QPoint> result;
		const CommandResult placedResult = session.run(QStringLiteral("edit.place"), { { "definition", kLamp }, { "x", x }, { "y", y } });
		if (!placedResult.ok)
			return result;
		const Id id = placedResult.data.toULongLong();
		const Project& project = session.context().project;
		const Definition* root = project.definition(project.root);
		const Instance* placed = root ? root->instance(id) : nullptr;
		if (placed)
			for (const PinDecl& pin : pinsOf(project, *project.definition(placed->definition)))
				result.push_back(placed->pinPosition(pin));
		session.run(QStringLiteral("edit.undo"));
		return result;
	}

	// Instances and wires of the root's first sheet.
	inline std::pair<int, int> rootContent(const ProjectSession& session)
	{
		const Project& project = session.context().project;
		const Definition* root = project.definition(project.root);
		if (!root || root->sheets().empty())
			return { -1, -1 };
		return { int(root->sheets().front().instances().size()), int(root->sheets().front().wires().size()) };
	}

	// The result row of the first test whose description starts with `description`.
	inline QTreeWidgetItem* resultRow(QTreeWidget* tree, const QString& description)
	{
		for (int top = 0; tree && top < tree->topLevelItemCount(); ++top)
			for (int child = 0; child < tree->topLevelItem(top)->childCount(); ++child)
				if (tree->topLevelItem(top)->child(child)->text(0).startsWith(description))
					return tree->topLevelItem(top)->child(child);
		return nullptr;
	}
}

class TST_automationUi : public UnitTest::Test
{
	TEST_CLASS(TST_automationUi)
public:
	TST_automationUi()
		: Test("TST_automationUi")
	{
		ADD_TEST(TST_automationUi::ribbonAndDocks);
		ADD_TEST(TST_automationUi::macroIsOneUndoStep);
		ADD_TEST(TST_automationUi::embeddedTestPasses);
		ADD_TEST(TST_automationUi::failureJumpsToPart);
		ADD_TEST(TST_automationUi::runVisiblyDrivesSimulation);
		ADD_TEST(TST_automationUi::responsiveWhileRunning);
	}

private:
	// Tools > Automation has Scripts, Tests and Run All Tests; the panel commands show the docks, tabbed with Messages.
	TEST_FUNCTION(ribbonAndDocks)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		for (const char* id : { "ribbon.view.panel.scripts", "ribbon.view.panel.tests", "ribbon.test.runAll" })
			TEST_ASSERT_M(UnitTest::Gui::find<QToolButton>(QString::fromLatin1(id)) != nullptr, id);
		// I-058: the macro methods are installed on the Scripts panel's first show, not in every window.
		TEST_ASSERT(!window.scriptsPanel().methodsInstalled());
		for (const char* name : { "scripts", "tests" })
		{
			QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.") + QString::fromLatin1(name));
			TEST_ASSERT_M(dock && dock->isHidden(), name);
			TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.") + QString::fromLatin1(name), { { "visible", true } }).ok);
			TEST_ASSERT_M(dock && dock->isVisible(), name);
		}
		// test.runAll is off without tests; the macro API has the window's commands, not the blocking ones.
		TEST_ASSERT(!window.actionHub().isEnabled(QStringLiteral("test.runAll")));
		ScriptHost::ScriptEngine& engine = window.scriptsPanel().engine();
		TEST_ASSERT(engine.isMethodEnabled(QStringLiteral("edit.place")));
		TEST_ASSERT(engine.isMethodEnabled(QStringLiteral("view.fit")));
		TEST_ASSERT(!engine.isMethodEnabled(QStringLiteral("test.run")));
		TEST_ASSERT(!engine.isMethodEnabled(QStringLiteral("dialog.settings")));
		// The API tab is filled when it is shown (I-058).
		QPlainTextEdit* api = UnitTest::Gui::find<QPlainTextEdit>("scripts.api");
		QTabWidget* tabs = UnitTest::Gui::find<QTabWidget>("scripthost_scriptEditorOutputTabs");
		TEST_ASSERT(api != nullptr && tabs != nullptr);
		if (!api || !tabs)
			return;
		window.findChild<QDockWidget*>(QStringLiteral("dock.scripts"))->raise();
		tabs->setCurrentWidget(api);
		TEST_ASSERT(api->isVisible());
		TEST_ASSERT(api->toPlainText().contains(QStringLiteral("declare namespace edit {")));
	}

	// A macro places two lamps and wires them: one undo step "Run Script", and one undo removes all of it.
	TEST_FUNCTION(macroIsOneUndoStep)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AutomationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		const std::vector<QPoint> first = lampPins(session, 10, 20);
		const std::vector<QPoint> second = lampPins(session, 30, 20);
		TEST_ASSERT(first.size() == 2 && second.size() == 2);
		if (first.size() != 2 || second.size() != 2)
			return;
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.scripts"), { { "visible", true } }).ok);
		TEST_COMPARE(rootContent(session), std::make_pair(0, 0));
		// lampPins left undone steps on the stack (count() includes them): the index is the steps undo can take back.
		const int steps = session.undoStack().index();

		ScriptsPanel& scripts = window.scriptsPanel();
		scripts.setCode(QStringLiteral("const a = edit.place({definition: '%1', x: 10, y: 20});\n"
									   "const b = edit.place({definition: '%1', x: 30, y: 20});\n"
									   "edit.addWire({points: [[%2, %3], [%4, %5]]});\n"
									   "return [a, b];\n")
							.arg(kLamp)
							.arg(first[1].x())
							.arg(first[1].y())
							.arg(second[1].x())
							.arg(second[1].y()));	// the lamps' second pins: same height, a straight wire
		QJsonObject result;
		bool done = false;
		QObject::connect(&scripts, &ScriptsPanel::finished, &window, [&](const QJsonObject& finished) {
			result = finished;
			done = true;
		});
		TEST_ASSERT(scripts.run());
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return done; }, 30000));
		TEST_ASSERT_M(result.value("status").toString() == "ok", QJsonDocument(result).toJson().toStdString());
		TEST_COMPARE(result.value("result").toArray().size(), 2);
		TEST_ASSERT(!scripts.isRunning());
		TEST_COMPARE(rootContent(session), std::make_pair(2, 1));
		TEST_COMPARE(session.undoStack().index(), steps + 1);
		TEST_COMPARE(session.undoStack().count(), steps + 1);	// the undone lampPins steps are gone: one new step
		TEST_COMPARE(session.undoStack().undoText(), QStringLiteral("Run Script"));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(rootContent(session), std::make_pair(0, 0));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(rootContent(session), std::make_pair(2, 1));

		// A macro that changes nothing adds no step.
		scripts.setCode(QStringLiteral("return query.parts().length;\n"));
		done = false;
		TEST_ASSERT(scripts.run());
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return done; }, 30000));
		TEST_COMPARE(result.value("result").toInt(), 2);
		TEST_COMPARE(session.undoStack().index(), steps + 1);

		// A failing macro stops at its line and keeps what it did before as one step; .js files round-trip.
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("macro.js"));
		scripts.setCode(QStringLiteral("edit.place({definition: '%1', x: 50, y: 20});\nedit.place({definition: 'no such part', x: 0, y: 0});\n").arg(kLamp));
		TEST_ASSERT(scripts.saveFile(path));
		scripts.setCode(QString());
		TEST_ASSERT(scripts.openFile(path));
		TEST_ASSERT(scripts.code().contains(QStringLiteral("no such part")));
		done = false;
		TEST_ASSERT(scripts.run());
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return done; }, 30000));
		TEST_COMPARE(result.value("status").toString(), QStringLiteral("error"));
		TEST_COMPARE(result.value("line").toInt(), 2);
		TEST_COMPARE(rootContent(session), std::make_pair(3, 1));
		TEST_COMPARE(session.undoStack().index(), steps + 2);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(rootContent(session), std::make_pair(2, 1));
	}

	// The embedded tests of a project are listed; Run All Tests (the ribbon) runs them privately and shows the passing
	// one as passed. Fixture: tests/embedded.csim ("start" fails there, "stop" passes); T-208 swaps it for the shipped
	// example with embedded tests.
	TEST_FUNCTION(embeddedTestPasses)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(CS_FIXTURES_DIR "/tests/embedded.csim")));
		TestsPanel& tests = window.testsPanel();
		TEST_COMPARE(tests.entries(), QStringList({ "start", "stop" }));
		TEST_ASSERT(window.actionHub().isEnabled(QStringLiteral("test.runAll")));
		const int steps = session.undoStack().count();

		QToolButton* runAll = UnitTest::Gui::find<QToolButton>("ribbon.test.runAll");
		TEST_ASSERT(runAll != nullptr);
		if (!runAll)
			return;
		runAll->click();
		TEST_ASSERT(window.findChild<QDockWidget*>(QStringLiteral("dock.tests"))->isVisible());
		TEST_ASSERT(tests.isBusy());
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return !tests.isBusy(); }, 60000));
		TEST_COMPARE(int(tests.results().size()), 2);
		QTreeWidget* tree = tests.resultTree();
		TEST_COMPARE(tree->topLevelItemCount(), 2);
		if (tree->topLevelItemCount() == 2)
		{
			TEST_COMPARE(tree->topLevelItem(1)->text(0), QStringLiteral("stop"));
			TEST_COMPARE(tree->topLevelItem(1)->text(1), QStringLiteral("passed"));
			TEST_COMPARE(tree->topLevelItem(1)->text(2), QStringLiteral("1 / 1"));
			TEST_COMPARE(tree->topLevelItem(0)->text(1), QStringLiteral("error"));	// "start" presses a switch the sheet does not have
		}
		QProgressBar* progress = UnitTest::Gui::find<QProgressBar>("tests.progress");
		TEST_ASSERT(progress && progress->value() == 2 && progress->maximum() == 2);
		// Private: the document, its undo stack and the mode stay as they were.
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(!session.context().simulating());
	}

	// A failing expectation lists FAIL with the value found; activating it selects the part in the view.
	TEST_FUNCTION(failureJumpsToPart)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AutomationUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		TestsPanel& tests = window.testsPanel();
		// test.add is no undo step: the panel's Add from Recording marks the document modified; here the test does.
		TEST_ASSERT(session.run(QStringLiteral("test.add"), { { "name", "never on" }, { "code", "wait(0.2);\ntest.expect('K1.output', true);\n" } }).ok);
		TEST_COMPARE(tests.entries(), QStringList({ "never on" }));
		session.setSelection({});
		TEST_ASSERT(tests.run(QStringLiteral("never on")));
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return !tests.isBusy(); }, 60000));
		TEST_ASSERT(tests.results().size() == 1 && !tests.results().front().passed());
		QTreeWidgetItem* row = resultRow(tests.resultTree(), QStringLiteral("expect"));
		TEST_ASSERT(row != nullptr);
		if (!row)
			return;
		TEST_COMPARE(row->text(1), QStringLiteral("FAIL"));
		TEST_COMPARE(row->text(3), QStringLiteral("got false"));
		const std::vector<Diagnostic::Location>& locations = tests.results().front().tests.front().locations;
		TEST_ASSERT(!locations.empty());
		if (locations.empty())
			return;
		TEST_ASSERT(tests.jumpToResult(row));
		TEST_COMPARE(session.context().selection, std::vector<Id>({ locations.front().element }));
		// The failure is in Messages too.
		TEST_COMPARE(ReplayUiTestHelpers::rowsWith(QStringLiteral("test.failed")), 1);
	}

	// Run Visibly runs the test privately with a recording, then replays it in the user's simulation: the simulation
	// runs and the expectation is checked as a replay result in Messages.
	TEST_FUNCTION(runVisiblyDrivesSimulation)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(true);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		TEST_ASSERT(window.simulationControls().chooseSpeed(10));
		TestsPanel& tests = window.testsPanel();
		TEST_ASSERT(session.run(QStringLiteral("test.add"), { { "name", "latch" }, { "code", "press('S2.switchManual');\nwait(0.2);\ntest.expect('K1.output', true);\n" } }).ok);
		bool finished = false;
		QObject::connect(&tests, &TestsPanel::finished, &window, [&finished]() { finished = true; });
		TEST_ASSERT(tests.runVisibly(QStringLiteral("latch")));
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return finished; }, 60000));
		TEST_ASSERT(tests.results().size() == 1 && tests.results().front().passed());
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(session.context().replay != nullptr);
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return ReplayUiTestHelpers::rowsWith(QStringLiteral("test.passed")) == 1; }, 30000));
		TEST_COMPARE(ReplayUiTestHelpers::rowsWith(QStringLiteral("test.failed")), 0);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
	}

	// While a test runs on the panel's worker, the window's event loop ticks (a 20 ms timer keeps firing) and the
	// window takes commands; Stop ends the batch after the running test.
	TEST_FUNCTION(responsiveWhileRunning)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		TestsPanel& tests = window.testsPanel();
		const QString busy = QStringLiteral("const t = Date.now();\nwhile (Date.now() - t < 1500) {}\ntest.check('done', true);\n");
		TEST_ASSERT(session.run(QStringLiteral("test.add"), { { "name", "a slow one" }, { "code", busy } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("test.add"), { { "name", "b slow one" }, { "code", busy } }).ok);

		int ticks = 0;
		QTimer timer;
		timer.setInterval(20);
		QObject::connect(&timer, &QTimer::timeout, &window, [&ticks]() { ++ticks; });
		timer.start();
		TEST_ASSERT(tests.runAll());
		TEST_ASSERT(!window.actionHub().isEnabled(QStringLiteral("test.runAll")));	// one batch at a time
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return ticks >= 20; }, 30000));
		TEST_ASSERT(tests.isBusy());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.zoomIn")).ok);	// the window works meanwhile
		tests.stop();
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return !tests.isBusy(); }, 60000));
		timer.stop();
		TEST_COMPARE(int(tests.results().size()), 1);	// stopped after the first
		TEST_ASSERT(tests.results().front().passed());
		TEST_ASSERT(window.actionHub().isEnabled(QStringLiteral("test.runAll")));
	}
};

TEST_INSTANTIATE(TST_automationUi);
