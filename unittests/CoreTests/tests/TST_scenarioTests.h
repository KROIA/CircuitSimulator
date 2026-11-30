// @file TST_scenarioTests.h
// @brief Scenario test scripts (T-203, D-065 Q9/Q10/Q11/Q15): the latch example as a script gives the stim run's
// expectation lines; waitUntil timeouts, expectNever / expectAlways over the trace, points, labels; failures as Test
// diagnostics at the part; script errors keep the user's line; the embedded `tests` key (golden round trip, refusals,
// absent writes nothing); test.add / remove / list / run / runAll; a run never changes the opened project; CLI --test.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_docSlice.h"
#include <QFile>
#include <QTemporaryDir>

namespace ScenarioTestsTestHelpers
{
	using namespace CircuitSimulator;

	inline QString goldenPath() { return QStringLiteral(CS_FIXTURES_DIR "/tests/embedded.csim"); }

	inline QByteArray contentOf(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	// A test run (test mode, files off) of `code` on the latch example.
	inline ScenarioResult runTest(const QString& code, const ScenarioLimits& limits = {})
	{
		ScenarioInput input;
		input.code = code;
		input.name = QStringLiteral("latch.test.js");
		input.path = QStringLiteral(":/examples/latch.csim");
		input.test = true;
		input.limits = limits;
		return ScenarioRunner::run(input);
	}

	inline QStringList linesStartingWith(const QStringList& lines, const QString& prefix)
	{
		QStringList found;
		for (const QString& line : lines)
			if (line.startsWith(prefix))
				found.append(line);
		return found;
	}

	inline QString refusal(const QByteArray& bytes)
	{
		Project project;
		Diagnostic error;
		if (readProject(bytes, project, error))
			return QStringLiteral("read");
		return error.code + QLatin1Char(' ') + error.arguments.join(QLatin1Char(' '));
	}

	// The golden file with its "tests" array replaced by `tests` (JSON text).
	inline QByteArray withTests(const QByteArray& golden, const QByteArray& tests)
	{
		const qsizetype from = golden.indexOf("\"tests\": [");
		const qsizetype to = golden.indexOf("\"writtenBy\"");
		if (from < 0 || to < 0)
			return QByteArray();
		return golden.left(from) + "\"tests\": " + tests + ",\n    " + golden.mid(to);
	}

	// latch.stim.json as a scenario script: the same stimuli and expectations, with the helpers.
	const QString kLatchTest = QStringLiteral(
		"test.name('latch');\n"
		"wait(0.05);\n"
		"test.expect('K1.output', false);\n"
		"wait(0.05);\n"
		"press('S2.switchManual', 0.05);\n"
		"sim.advance({to: 0.2});\n"
		"test.expect('K1.output', true);\n"
		"test.expect('M1.on', true);\n"
		"sim.advance({to: 1.0});\n"
		"test.expect('H1.on', false);\n"
		"test.expect('T1.progress', 0.29, {tolerance: 0.001});\n"
		"test.expect('G1.L+', 24, {tolerance: 1e-6});\n"
		"sim.advance({to: 3.2});\n"
		"test.expect('H1.on', true);\n"
		"sim.advance({to: 3.4});\n"
		"press('S1.switchManual', 0.05);\n"
		"sim.advance({to: 3.6});\n"
		"test.expect('K1.output', false);\n"
		"test.expect('M1.on', false);\n"
		"test.expect('H1.on', false);\n");
}

class TST_scenarioTests : public UnitTest::Test
{
	TEST_CLASS(TST_scenarioTests)
public:
	TST_scenarioTests()
		: Test("TST_scenarioTests")
	{
		ADD_TEST(TST_scenarioTests::latchMatchesStimulusFile);
		ADD_TEST(TST_scenarioTests::waitUntilTimeout);
		ADD_TEST(TST_scenarioTests::expectNeverCatchesGlitch);
		ADD_TEST(TST_scenarioTests::pointsSum);
		ADD_TEST(TST_scenarioTests::failuresAreDiagnostics);
		ADD_TEST(TST_scenarioTests::scriptErrorReportsLine);
		ADD_TEST(TST_scenarioTests::timeLimit);
		ADD_TEST(TST_scenarioTests::embeddedGoldenRoundTrip);
		ADD_TEST(TST_scenarioTests::embeddedRefusedAndAbsent);
		ADD_TEST(TST_scenarioTests::testCommands);
		ADD_TEST(TST_scenarioTests::runNeverChangesProject);
		ADD_TEST(TST_scenarioTests::cliTest);
	}

private:
	// The latch example as a script gives exactly the expectation lines of latch.stim.json (CLI stim run), all pass;
	// the script never calls sim.start (a test run starts the simulation itself).
	TEST_FUNCTION(latchMatchesStimulusFile)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		CliOptions options;
		options.project = QStringLiteral(":/examples/latch.csim");
		options.stimuli = QStringLiteral(":/examples/latch.stim.json");
		int exitCode = -1;
		const QStringList stimLines = linesStartingWith(CommandTestHelpers::cliOutput(options, exitCode).split('\n'), QStringLiteral("expect "));
		TEST_COMPARE(exitCode, 0);
		TEST_COMPARE(stimLines.size(), qsizetype(10));

		const ScenarioResult result = runTest(kLatchTest);
		TEST_ASSERT_M(result.ok, result.errorLine().toStdString());
		TEST_COMPARE(result.testName, QString("latch"));
		const QStringList scriptLines = linesStartingWith(result.testLines(), QStringLiteral("expect "));
		TEST_ASSERT_M(scriptLines == stimLines, (scriptLines.join(" | ") + " <> " + stimLines.join(" | ")).toStdString());
		TEST_ASSERT(result.passed());
		TEST_COMPARE(result.tests.size(), std::size_t(10));
		TEST_COMPARE(result.points(), 10.0);
		TEST_COMPARE(result.maxPoints(), 10.0);
		TEST_ASSERT(result.diagnostics().empty());
		TEST_COMPARE(result.simulatedTime, 3.6);
	}

	// waitUntil returns true when the signal matches in time (the script goes on); a timeout fails the test with the
	// time reached and the value found, returns false and the script goes on.
	TEST_FUNCTION(waitUntilTimeout)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		const ScenarioResult reached = runTest("set('S2.switchManual', true);\n"
											   "const ok = waitUntil('K1.output', true, 1);\n"
											   "return [ok, now() > 0 && now() < 0.2];\n");
		TEST_ASSERT_M(reached.ok, reached.errorLine().toStdString());
		TEST_COMPARE(reached.value, QJsonValue(QJsonArray{ true, true }));
		TEST_ASSERT(reached.passed() && reached.tests.size() == 1 && reached.tests[0].kind == CircuitSimulator::TestResult::Kind::WaitUntil);
		TEST_COMPARE(reached.tests[0].maxPoints, 0.0);

		const ScenarioResult timedOut = runTest("wait(0.1);\n"
												"const ok = waitUntil('K1.output', true, 0.5);\n"
												"log('after', ok);\n"
												"return now();\n");
		TEST_ASSERT_M(timedOut.ok, timedOut.errorLine().toStdString());
		TEST_COMPARE(timedOut.value.toDouble(), 0.6);
		TEST_COMPARE(timedOut.log, QStringList{ "after false" });
		TEST_ASSERT(!timedOut.passed());
		TEST_COMPARE(timedOut.tests.size(), std::size_t(1));
		if (timedOut.tests.size() != 1)
			return;
		const CircuitSimulator::TestResult& wait = timedOut.tests[0];
		TEST_ASSERT(!wait.pass);
		TEST_COMPARE(wait.from, 0.1);
		TEST_COMPARE(wait.time, 0.6);
		TEST_COMPARE(wait.line(), QString("waitUntil 0.600 K1.output true: FAIL got false"));
	}

	// expectNever and expectAlways read the recorded trace: a one-step press of S2 (1 ms) is caught with its time; a
	// window after it passes; `to` beyond now advances first.
	TEST_FUNCTION(expectNeverCatchesGlitch)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		const ScenarioResult result = runTest("wait(0.1);\n"
											  "set('S2.switchManual', true);\n"
											  "wait(0.001);\n"
											  "set('S2.switchManual', false);\n"
											  "wait(0.1);\n"
											  "test.expectNever('S2.switchManual', true, {from: 0.15});\n"
											  "test.expectNever('S2.switchManual', true);\n"
											  "test.expectAlways('S2.switchManual', false, {to: 0.1});\n"
											  "test.expectAlways('S2.switchManual', false, {label: 'released'});\n"
											  "test.expectNever('H1.on', true, {to: 0.5});\n"
											  "return now();\n");
		TEST_ASSERT_M(result.ok, result.errorLine().toStdString());
		TEST_COMPARE(result.value.toDouble(), 0.5);
		TEST_COMPARE(result.tests.size(), std::size_t(5));
		if (result.tests.size() != 5)
			return;
		TEST_ASSERT_M(result.tests[0].pass, result.tests[0].line().toStdString());
		TEST_COMPARE(result.tests[0].line(), QString("never 0.150..0.201 S2.switchManual true: pass"));
		const CircuitSimulator::TestResult& glitch = result.tests[1];
		TEST_ASSERT(!glitch.pass && glitch.kind == CircuitSimulator::TestResult::Kind::ExpectNever);
		TEST_ASSERT_M(glitch.time > 0.1 - 1e-9 && glitch.time < 0.103, glitch.line().toStdString());
		TEST_ASSERT_M(glitch.line().startsWith("never 0.000..0.201 S2.switchManual true: FAIL at 0.10") && glitch.line().endsWith(" got true"), glitch.line().toStdString());
		TEST_ASSERT_M(result.tests[2].pass, result.tests[2].line().toStdString());
		TEST_ASSERT(!result.tests[3].pass && result.tests[3].time == glitch.time && result.tests[3].actual == "true");
		TEST_ASSERT_M(result.tests[3].line().startsWith("always 0.000..0.201 S2.switchManual false (released): FAIL at 0.10"), result.tests[3].line().toStdString());
		TEST_ASSERT_M(result.tests[4].pass, result.tests[4].line().toStdString());	// H1 lights only after the timer
	}

	// Points: `points` weights a result (default 1, waitUntil 0); awarded only when passed; the CLI line sums them.
	TEST_FUNCTION(pointsSum)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		const ScenarioResult result = runTest("press('S2.switchManual');\n"
											  "test.expect('K1.output', true, {points: 2, label: 'starts'});\n"
											  "test.expect('M1.on', false, {points: 3});\n"
											  "test.check('custom', value('K1.output') === true, {points: 5});\n"
											  "test.check('wrong', false);\n"
											  "waitUntil('H1.on', true, 0.1);\n"
											  "test.expect({signal: 'K1.output', value: true, options: {points: 0.5}});\n");
		TEST_ASSERT_M(result.ok, result.errorLine().toStdString());
		TEST_COMPARE(result.tests.size(), std::size_t(6));
		TEST_COMPARE(result.points(), 7.5);
		TEST_COMPARE(result.maxPoints(), 11.5);
		TEST_ASSERT(!result.passed());
		const QStringList lines = result.testLines();
		TEST_ASSERT_M(lines.contains("points 7.5/11.5"), lines.join(" | ").toStdString());
		TEST_ASSERT_M(lines.contains("check custom: pass") && lines.contains("check wrong: FAIL"), lines.join(" | ").toStdString());
		TEST_ASSERT_M(lines.contains("expect 0.200 K1.output true (starts): pass"), lines.join(" | ").toStdString());
		TEST_ASSERT_M(lines.contains("expect 0.200 M1.on false: FAIL got true"), lines.join(" | ").toStdString());
	}

	// A failed result is a Test diagnostic test.failed at the part the signal names (compile-style location: the
	// instance path ending with the element); a check has no location; a notation that names nothing fails with the
	// notation error; the CLI lines end with the diagnostic lines.
	TEST_FUNCTION(failuresAreDiagnostics)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		Project latch;
		Diagnostic error;
		TEST_ASSERT(loadProject(QStringLiteral(":/examples/latch.csim"), latch, error));
		const SignalLookup k1 = signalFromText(latch, latch.root, QStringLiteral("K1.output"));
		TEST_ASSERT(k1.ok());

		const ScenarioResult result = runTest("test.expect('K1.output', true);\n"
											  "test.check('flag', false, {points: 2});\n"
											  "test.expect('K9.output', true);\n"
											  "return 1;\n");
		TEST_ASSERT_M(result.ok, result.errorLine().toStdString());
		const std::vector<Diagnostic> diagnostics = result.diagnostics();
		TEST_COMPARE(diagnostics.size(), std::size_t(3));
		if (diagnostics.size() != 3)
			return;
		const Diagnostic& first = diagnostics[0];
		TEST_ASSERT(first.source == Diagnostic::Source::Test && first.severity == Diagnostic::Severity::Error);
		TEST_COMPARE(first.code, QString("test.failed"));
		TEST_ASSERT_M(first.arguments == QStringList({ "expect 0.000 K1.output true", "got false" }), first.arguments.join(", ").toStdString());
		TEST_COMPARE(first.locations.size(), std::size_t(1));
		if (first.locations.size() == 1)
		{
			TEST_ASSERT(first.locations[0].definition == latch.root);
			TEST_COMPARE(first.locations[0].element, k1.ref.instance);
			TEST_ASSERT(first.locations[0].instancePath == std::vector<Id>{ k1.ref.instance });
		}
		TEST_COMPARE(diagnosticLine(first), QString("error test.failed (expect 0.000 K1.output true, got false) at #%1").arg(k1.ref.instance));
		TEST_COMPARE(diagnostics[1].arguments, QStringList({ "check flag", "false" }));
		TEST_ASSERT(diagnostics[1].locations.empty());
		TEST_ASSERT_M(diagnostics[2].arguments.value(1).contains("notation.unknownName") && diagnostics[2].locations.empty(),
					  diagnostics[2].arguments.join(", ").toStdString());
		const QStringList lines = result.testLines();
		TEST_ASSERT_M(lines.size() == 7 && lines.at(3) == "points 0/4" && lines.at(4) == diagnosticLine(first), lines.join(" | ").toStdString());
	}

	// A script error keeps the user's line (the helpers are methods, not a prelude): a failed command, a syntax error,
	// an unknown method; the results so far are kept and the error is a test.scriptError diagnostic. test.run and
	// test.runAll are refused inside a run.
	TEST_FUNCTION(scriptErrorReportsLine)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		const ScenarioResult failed = runTest("test.expect('K1.output', false);\n"
											  "wait(0.1);\n"
											  "press('K1.output');\n"
											  "test.check('never reached', true);\n");
		TEST_ASSERT_M(!failed.ok && failed.phase == "runtime" && failed.line == 3 && failed.message.contains("sim.notAnAction"), failed.errorLine().toStdString());
		TEST_COMPARE(failed.tests.size(), std::size_t(1));
		TEST_ASSERT(!failed.passed());
		const std::vector<Diagnostic> diagnostics = failed.diagnostics();
		TEST_ASSERT(!diagnostics.empty() && diagnostics.back().code == "test.scriptError" && diagnostics.back().arguments.value(0) == "latch.test.js");
		TEST_ASSERT(failed.testLines().contains(failed.errorLine()));

		const ScenarioResult syntax = runTest("wait(0.1);\n\ntest.expect('K1.output' true);\n");
		TEST_ASSERT_M(!syntax.ok && syntax.phase == "syntax" && syntax.line == 3, syntax.errorLine().toStdString());
		const ScenarioResult unknown = runTest("wait(0.1);\ntest.expectt('K1.output', true);\n");
		TEST_ASSERT_M(!unknown.ok && unknown.phase == "check" && unknown.line == 2, unknown.errorLine().toStdString());
		const ScenarioResult nested = runTest("\ntest.runAll({});\n");
		TEST_ASSERT_M(!nested.ok && nested.phase == "check" && nested.line == 2 && nested.message.contains("test.runAll"), nested.errorLine().toStdString());
		const ScenarioResult wrongArgument = runTest("test.expect('K1.output');\n");
		TEST_ASSERT_M(!wrongArgument.ok && wrongArgument.line == 1, wrongArgument.errorLine().toStdString());
	}

	// test.timeLimit lowers the simulated time limit (never above the runner's); a helper past it stops the script.
	TEST_FUNCTION(timeLimit)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		const ScenarioResult limited = runTest("test.timeLimit(0.5);\nwait(0.4);\nwait(0.2);\n");
		TEST_ASSERT_M(!limited.ok && limited.line == 3 && limited.message.contains("script.timeLimit (0.5)"), limited.errorLine().toStdString());
		TEST_COMPARE(limited.simulatedTime, 0.4);
		ScenarioLimits limits;
		limits.simulatedSeconds = 1.0;
		const ScenarioResult capped = runTest("return test.timeLimit(100);\n", limits);
		TEST_ASSERT_M(capped.ok && capped.value.toDouble() == 1.0, capped.errorLine().toStdString());
	}

	// The golden file reads into two tests (unknown keys kept) and writes the same bytes (except "writtenBy"); added
	// unsorted tests are written sorted by name and read back equal.
	TEST_FUNCTION(embeddedGoldenRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		const QByteArray bytes = contentOf(goldenPath());
		TEST_ASSERT(!bytes.isEmpty());
		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(bytes, project, error), (error.code + QLatin1Char(' ') + error.arguments.join(' ')).toStdString());
		TEST_COMPARE(project.tests.size(), std::size_t(2));
		if (project.tests.size() != 2)
			return;
		TEST_COMPARE(project.tests[0].name, QString("start"));
		TEST_COMPARE(project.tests[0].code, QString("press('S2.switchManual');\ntest.expect('K1.output', true);\n"));
		TEST_COMPARE(project.tests[1].extra.value("plugin").toString(), QString("kept"));
		TEST_ASSERT(project.extra.isEmpty());
		TEST_ASSERT(project.test("STOP") == &project.tests[1]);
		TEST_ASSERT_M(DocSliceTestHelpers::withoutWriter(writeProject(project)) == DocSliceTestHelpers::withoutWriter(bytes), writeProject(project).toStdString());

		Project changed = project;
		changed.tests.push_back(ProjectTest{ "Alpha", "test.check('a', true);\n", {} });
		changed.tests.push_back(ProjectTest{ "middle", "", {} });
		const QByteArray written = writeProject(changed);
		TEST_ASSERT(written.indexOf("\"Alpha\"") < written.indexOf("\"middle\"") && written.indexOf("\"middle\"") < written.indexOf("\"start\""));
		Project reread;
		TEST_ASSERT(readProject(written, reread, error));
		TEST_COMPARE(reread.tests.size(), std::size_t(4));
		TEST_ASSERT(reread.test("alpha") && reread.test("alpha")->code == changed.tests[2].code);
		TEST_ASSERT(writeProject(reread) == written);
	}

	// Without tests nothing is written (the examples save as before); bad entries are refused with file.invalid.
	TEST_FUNCTION(embeddedRefusedAndAbsent)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		for (const char* example : { ":/examples/latch.csim", ":/examples/stardelta.csim", ":/examples/timing.csim" })
		{
			const QByteArray original = contentOf(QString::fromLatin1(example));
			Project project;
			Diagnostic error;
			TEST_ASSERT(readProject(original, project, error));
			TEST_ASSERT(project.tests.empty());
			TEST_ASSERT_M(!writeProject(project).contains("\"tests\""), example);
		}
		const QByteArray golden = contentOf(goldenPath());
		Project emptied;
		Diagnostic error;
		TEST_ASSERT(readProject(golden, emptied, error));
		emptied.tests.clear();
		TEST_ASSERT(!writeProject(emptied).contains("\"tests\""));

		TEST_COMPARE(refusal(withTests(golden, "[]")), QString("read"));
		const char* bad[] = {
			"{}",
			"[ 1 ]",
			"[ { \"code\": \"\" } ]",
			"[ { \"name\": \" \", \"code\": \"\" } ]",
			"[ { \"name\": \"a\" } ]",
			"[ { \"name\": \"a\", \"code\": 5 } ]",
			"[ { \"name\": \"a\", \"code\": \"\" }, { \"name\": \"A\", \"code\": \"\" } ]",
		};
		for (const char* tests : bad)
			TEST_ASSERT_M(refusal(withTests(golden, tests)).startsWith(QLatin1String("file.invalid /tests")), (QString::fromLatin1(tests) + " -> " + refusal(withTests(golden, tests))).toStdString());
	}

	// test.add (adds, replaces by name case-insensitively), test.list (sorted), test.run by name / code / file,
	// test.runAll, test.remove; refusals.
	TEST_FUNCTION(testCommands)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run("file.open", context, { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		TEST_ASSERT(registry.run("test.add", context, { { "name", "stop" }, { "code", "test.check('x', false);" } }).ok);
		TEST_ASSERT(registry.run("test.add", context, { { "name", "Start" }, { "code", "press('S2.switchManual');\ntest.expect('K1.output', true);\n" } }).ok);
		TEST_ASSERT(registry.run("test.add", context, { { "name", "STOP" }, { "code", "press('S2.switchManual', 0.05);\nwait(0.2);\npress('S1.switchManual', 0.05);\nwait(0.2);\ntest.expect('K1.output', false);\n" } }).ok);
		TEST_COMPARE(context.project.tests.size(), std::size_t(2));
		TEST_COMPARE(CommandTestHelpers::firstCode(registry.run("test.add", context, { { "name", " " }, { "code", "" } })), QString("command.badArgument"));

		const QVariantList list = registry.run("test.list", context).data.toList();
		TEST_COMPARE(list.size(), qsizetype(2));
		TEST_COMPARE(list.value(0).toMap().value("name").toString(), QString("STOP"));	// sorted: upper case first
		TEST_COMPARE(list.value(1).toMap().value("name").toString(), QString("Start"));

		const CommandResult byName = registry.run("test.run", context, { { "name", "start" } });
		TEST_ASSERT(byName.ok && byName.diagnostics.empty());
		const QVariantMap data = byName.data.toMap();
		TEST_ASSERT(data.value("passed").toBool() && data.value("ok").toBool());
		TEST_COMPARE(data.value("name").toString(), QString("Start"));
		TEST_COMPARE(data.value("points").toDouble(), 1.0);
		TEST_COMPARE(data.value("results").toList().value(0).toMap().value("line").toString(), QString("expect 0.200 K1.output true: pass"));
		TEST_ASSERT(!context.simulating());

		const CommandResult byCode = registry.run("test.run", context, { { "code", "test.expect('K1.output', true);" } });
		TEST_ASSERT(byCode.ok && !byCode.data.toMap().value("passed").toBool());
		TEST_ASSERT(byCode.diagnostics.size() == 1 && byCode.diagnostics[0].code == "test.failed");

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		QFile file(dir.filePath("start.test.js"));
		TEST_ASSERT(file.open(QIODevice::WriteOnly));
		file.write("press('S2.switchManual');\ntest.expect('M1.on', true);\n");
		file.close();
		const CommandResult byFile = registry.run("test.run", context, { { "file", file.fileName() } });
		TEST_ASSERT(byFile.ok && byFile.data.toMap().value("passed").toBool() && byFile.data.toMap().value("name").toString() == "start.test.js");
		TEST_COMPARE(CommandTestHelpers::firstCode(registry.run("test.run", context, { { "file", dir.filePath("none.test.js") } })), QString("file.readFailed"));
		TEST_COMPARE(CommandTestHelpers::firstCode(registry.run("test.run", context, { { "name", "nothing" } })), QString("test.unknownTest"));
		TEST_COMPARE(CommandTestHelpers::firstCode(registry.run("test.run", context)), QString("command.missingArgument"));
		TEST_COMPARE(CommandTestHelpers::firstCode(registry.run("test.run", context, { { "name", "Start" }, { "code", "" } })), QString("command.badArgument"));

		const CommandResult all = registry.run("test.runAll", context);
		TEST_ASSERT(all.ok && all.data.toMap().value("passed").toBool() && all.diagnostics.empty());
		TEST_COMPARE(all.data.toMap().value("tests").toList().size(), qsizetype(2));

		TEST_ASSERT(registry.run("test.remove", context, { { "name", "stop" } }).ok);
		TEST_COMPARE(CommandTestHelpers::firstCode(registry.run("test.remove", context, { { "name", "stop" } })), QString("test.unknownTest"));
		TEST_COMPARE(context.project.tests.size(), std::size_t(1));
		// Allowed while simulating too: tests are not circuit content.
		TEST_ASSERT(registry.run("sim.start", context).ok);
		TEST_ASSERT(registry.run("test.list", context).ok && registry.run("test.run", context, { { "name", "start" } }).ok);
		TEST_ASSERT(registry.run("sim.stop", context).ok);
	}

	// Q11: a test (even one that edits, simulates and adds tests) runs on a copy; the opened project, its tests, the
	// simulation and the undo stack stay exactly as they were.
	TEST_FUNCTION(runNeverChangesProject)
	{
		TEST_START;
		using namespace CircuitSimulator;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("test.add"), { { "name", "editing" },
															  { "code", "edit.setTag({device: 'K1', tag: 'K5'});\n"
																		"project.setProperties({title: 'changed'});\n"
																		"test.add({name: 'inner', code: ''});\n"
																		"press('S2.switchManual');\n"
																		"test.expect('K5.output', true);\n" } })
						.ok);
		const QByteArray before = writeProject(session.context().project);
		const int undoBefore = session.undoStack().count();
		const CommandResult result = session.run(QStringLiteral("test.run"), { { "name", "editing" } });
		TEST_ASSERT(result.ok);
		TEST_ASSERT_M(result.data.toMap().value("passed").toBool(), result.data.toMap().value("error").toString().toStdString());
		TEST_ASSERT(session.run(QStringLiteral("test.runAll"), {}).ok);
		TEST_ASSERT(writeProject(session.context().project) == before);
		TEST_ASSERT(!session.context().simulating());
		TEST_COMPARE(session.undoStack().count(), undoBefore);
		TEST_COMPARE(session.context().project.tests.size(), std::size_t(1));
	}

	// CircuitSimCli --test: a .test.js file, an embedded test by name, all embedded tests; FAIL lines and exit 1; an
	// unknown test.
	TEST_FUNCTION(cliTest)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScenarioTestsTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const auto write = [&dir](const QString& name, const QByteArray& content) {
			QFile file(dir.filePath(name));
			if (file.open(QIODevice::WriteOnly))
				file.write(content);
			return file.fileName();
		};
		CliOptions options;
		options.project = QStringLiteral(":/examples/latch.csim");
		options.test = write("latch.test.js", kLatchTest.toUtf8());
		int exitCode = -1;
		const QString passed = CommandTestHelpers::cliOutput(options, exitCode);
		TEST_COMPARE(exitCode, 0);
		TEST_ASSERT_M(passed.startsWith("expect 0.050 K1.output false: pass\n") && passed.endsWith("expect 3.600 H1.on false: pass\npoints 10/10\nresult pass\n"),
					  passed.toStdString());

		options.test = write("fail.test.js", "log('start');\npress('S2.switchManual');\ntest.expect('K1.output', false);\ntest.check('ok', true);\n");
		const QString failed = CommandTestHelpers::cliOutput(options, exitCode);
		TEST_COMPARE(exitCode, 1);
		const QStringList lines = failed.split('\n');
		TEST_ASSERT_M(lines.size() == 7 && lines[0] == "start" && lines[1] == "expect 0.200 K1.output false: FAIL got true" && lines[2] == "check ok: pass"
						  && lines[3] == "points 1/2" && lines[4].startsWith("error test.failed (expect 0.200 K1.output false, got true) at #") && lines[5] == "result fail",
					  failed.toStdString());

		// Embedded tests: a project file with two of them.
		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(QStringLiteral(":/examples/latch.csim"), project, error));
		project.tests.push_back(ProjectTest{ "start", "press('S2.switchManual');\ntest.expect('K1.output', true);\n", {} });
		project.tests.push_back(ProjectTest{ "broken", "wait(0.1);\nnothing();\n", {} });
		const QString projectFile = write("withTests.csim", writeProject(project));
		options.project = projectFile;
		options.test = QStringLiteral("start");
		TEST_ASSERT(CommandTestHelpers::cliOutput(options, exitCode) == "expect 0.200 K1.output true: pass\npoints 1/1\nresult pass\n" && exitCode == 0);
		options.test = QStringLiteral("all");
		const QString all = CommandTestHelpers::cliOutput(options, exitCode);
		TEST_COMPARE(exitCode, 1);
		TEST_ASSERT_M(all.startsWith("test broken\npoints 0/0\nerror ") && all.contains("\ntest start\nexpect 0.200 K1.output true: pass\npoints 1/1\nresult fail\n"), all.toStdString());
		options.test = QStringLiteral("nothing");
		TEST_ASSERT(CommandTestHelpers::cliOutput(options, exitCode) == "error test.unknownTest (nothing)\nresult fail\n" && exitCode == 1);
		// A test file without a project: the script starts without one.
		options.project.clear();
		options.test = write("bare.test.js", "test.check('alone', now() === 0);\n");
		TEST_ASSERT(CommandTestHelpers::cliOutput(options, exitCode) == "check alone: pass\npoints 1/1\nresult pass\n" && exitCode == 0);
	}
};

TEST_INSTANTIATE(TST_scenarioTests);
