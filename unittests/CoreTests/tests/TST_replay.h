// @file TST_replay.h
// @brief Record and replay (T-204): a GUI-like run (live input posted between advances, Scope lanes) saved as a test
// script (sim.saveRecording {format: script}) runs headless to identical traces; sim.replay of stardelta.stim.json in a
// threaded run gives the CLI's expectation lines (refused after t > 0 without restart); replay from edit mode; refusals
// (unreadable, invalid, unknown target) change nothing.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonValue>
#include <QTemporaryDir>

namespace ReplayTestHelpers
{
	using namespace CircuitSimulator;

	inline QStringList expectLines(const QString& output)
	{
		QStringList found;
		for (const QString& line : output.split(QLatin1Char('\n')))
			if (line.startsWith(QLatin1String("expect ")))
				found.append(line);
		return found;
	}

	// The CLI stim run's expectation lines of `project` with `stimuli`.
	inline QStringList cliExpectLines(const QString& project, const QString& stimuli)
	{
		CliOptions options;
		options.project = project;
		options.stimuli = stimuli;
		int exitCode = -1;
		return expectLines(CommandTestHelpers::cliOutput(options, exitCode));
	}

	// The "line" of every result of query.replay.
	inline QStringList replayLines(const QVariantMap& replay)
	{
		QStringList lines;
		for (const QVariant& entry : replay.value(QStringLiteral("results")).toList())
			lines.append(entry.toMap().value(QStringLiteral("line")).toString());
		return lines;
	}

	inline bool write(const QString& path, const QByteArray& content)
	{
		QFile file(path);
		return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size();
	}

	// A Scope lane for the notation `text` (by the project's root), as the Scope panel stores it.
	inline bool addLane(Project& project, const QString& text)
	{
		const SignalLookup lookup = signalFromText(project, project.root, text);
		if (!lookup.ok())
			return false;
		ScopeTrace lane;
		lane.path = lookup.ref.path;
		switch (lookup.ref.kind)
		{
		case SignalRef::Kind::Command: lane.kind = ScopeTrace::Kind::Command; break;
		case SignalRef::Kind::Potential: lane.kind = ScopeTrace::Kind::Potential; break;
		case SignalRef::Kind::Current: lane.kind = ScopeTrace::Kind::Current; break;
		case SignalRef::Kind::Measure: lane.kind = ScopeTrace::Kind::Measure; break;
		default: lane.kind = ScopeTrace::Kind::Signal; break;
		}
		lane.device = lookup.ref.device;
		lane.instance = lookup.ref.instance;
		lane.pin = lookup.ref.pin;
		lane.name = lookup.ref.name;
		project.scope.traces.push_back(lane);
		return true;
	}
}

class TST_replay : public UnitTest::Test
{
	TEST_CLASS(TST_replay)
public:
	TST_replay()
		: Test("TST_replay")
	{
		ADD_TEST(TST_replay::recordingAsScriptRunsToSameTraces);
		ADD_TEST(TST_replay::threadedReplayMatchesCli);
		ADD_TEST(TST_replay::replayFromEditMode);
		ADD_TEST(TST_replay::refusalsChangeNothing);
	}

private:
	// Live input posted between advances (a press, two toggles) with three Scope lanes, saved as a test script: the
	// script has press / sim.input / wait / test.expect and no sim.start; run headless in test mode it passes and its
	// traces equal the recorded run's.
	TEST_FUNCTION(recordingAsScriptRunsToSameTraces)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace ReplayTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("latch-run.test.js");

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext recorded;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), recorded, { { "path", kLatchPath } }).ok);
		for (const char* lane : { "K1.output", "M1.on", "T1.progress" })
			TEST_ASSERT_M(addLane(recorded.project, QString::fromLatin1(lane)), lane);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), recorded).ok);
		const struct
		{
			double at;
			const char* target;
			const char* kind;
			bool value;
		} inputs[] = { { 0.1, "S2.switchManual", "set", true }, { 0.15, "S2.switchManual", "set", false },
					   { 0.6, "S1.switchManual", "toggle", false }, { 0.65, "S1.switchManual", "toggle", false } };
		for (const auto& input : inputs)
		{
			TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), recorded, { { "to", input.at } }).ok);
			QVariantMap arguments{ { "target", input.target }, { "kind", input.kind } };
			if (QLatin1String(input.kind) == QLatin1String("set"))
				arguments.insert("value", input.value);
			TEST_ASSERT(registry.run(QStringLiteral("sim.input"), recorded, arguments).ok);
		}
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), recorded, { { "to", 1.0 } }).ok);

		const CommandResult saved = registry.run(QStringLiteral("sim.saveRecording"), recorded, { { "path", path }, { "format", "script" } });
		TEST_ASSERT_M(saved.ok && saved.data.toInt() == 4, saved.ok ? "" : saved.diagnostics.front().code.toStdString());
		QFile file(path);
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		const QString script = QString::fromUtf8(file.readAll());
		file.close();
		TEST_ASSERT_M(script.contains("test.name('latch-run');") && script.contains("press('S2.switchManual', 0.05);")
						  && script.contains("sim.input({target: 'S1.switchManual', kind: 'toggle'});") && script.contains("wait(")
						  && script.contains("test.expect('K1.output', ") && script.contains("test.expect('T1.progress', ")
						  && !script.contains("sim.start"),
					  script.toStdString());
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.saveRecording"), recorded, { { "path", path }, { "format", "csv" } })),
					 QString("command.badArgument"));

		const QStringList notations{ "K1.output", "M1.on", "H1.on", "T1.progress", "S2.switchManual", "S1.switchManual" };
		QJsonArray expected;
		for (const QString& notation : notations)
		{
			const CommandResult trace = registry.run(QStringLiteral("query.trace"), recorded, { { "signal", notation } });
			TEST_ASSERT_M(trace.ok, notation.toStdString());
			expected.append(QJsonValue::fromVariant(trace.data));
		}

		ScenarioInput input;
		input.code = script + QStringLiteral("return ['") + notations.join(QStringLiteral("', '")) + QStringLiteral("'].map(s => query.trace({signal: s}));\n");
		input.name = QStringLiteral("latch-run.test.js");
		input.path = kLatchPath;
		input.test = true;
		const ScenarioResult run = ScenarioRunner::run(input);
		TEST_ASSERT_M(run.ok, run.errorLine().toStdString());
		TEST_ASSERT_M(run.passed(), run.testLines().join(" | ").toStdString());
		TEST_COMPARE(run.tests.size(), std::size_t(3));
		TEST_COMPARE(run.testName, QString("latch-run"));
		const QJsonArray actual = run.value.toArray();
		TEST_COMPARE(actual.size(), expected.size());
		for (qsizetype k = 0; k < std::min(actual.size(), expected.size()); ++k)
			TEST_ASSERT_M(actual[k] == expected[k], notations[k].toStdString());
	}

	// sim.replay in a threaded run: refused after t > 0 (sim.replayAfterStart), with restart the run starts again from
	// 0; the expectation results are the CLI's lines, all pass.
	TEST_FUNCTION(threadedReplayMatchesCli)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace ReplayTestHelpers;

		const QString project = QStringLiteral(":/examples/stardelta.csim");
		const QString stimuli = QStringLiteral(":/examples/stardelta.stim.json");
		const QStringList cliLines = cliExpectLines(project, stimuli);
		TEST_COMPARE(cliLines.size(), qsizetype(26));

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", project } }).ok);
		TEST_ASSERT(!registry.run(QStringLiteral("query.replay"), context).data.toMap().value("active").toBool());
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context, { { "threaded", true }, { "speed", 0.01 } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "to", 0.1 } }).ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.replay"), context, { { "path", stimuli } })), QString("sim.replayAfterStart"));
		TEST_ASSERT(!context.replay);

		const unsigned long long before = context.runId;	// the new runner may reuse the old address
		const CommandResult replayed = registry.run(QStringLiteral("sim.replay"), context, { { "path", stimuli }, { "restart", true }, { "speed", 0.01 } });
		TEST_ASSERT_M(replayed.ok, replayed.ok ? "" : replayed.diagnostics.front().code.toStdString());
		TEST_COMPARE(replayed.data.toMap().value("stimuli").toInt(), 6);
		TEST_COMPARE(replayed.data.toMap().value("expectations").toInt(), 26);
		TEST_ASSERT(context.runner && context.runId == before + 1 && context.runner->threaded());
		TEST_ASSERT(context.runner->frame()->time < 0.1);
		const QVariantMap started = registry.run(QStringLiteral("query.replay"), context).data.toMap();
		TEST_ASSERT(started.value("active").toBool());
		TEST_COMPARE(started.value("total").toInt(), 32);

		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "to", 3.8 } }).ok);
		const CommandResult query = registry.run(QStringLiteral("query.replay"), context);
		const QVariantMap done = query.data.toMap();
		TEST_ASSERT(!done.value("active").toBool());
		TEST_COMPARE(done.value("done").toInt(), 32);
		TEST_COMPARE(done.value("passed").toInt(), 26);
		TEST_COMPARE(done.value("failed").toInt(), 0);
		TEST_ASSERT(query.diagnostics.empty());
		const QStringList lines = replayLines(done);
		TEST_ASSERT_M(lines == cliLines, (lines.join(" | ") + " <> " + cliLines.join(" | ")).toStdString());
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
		TEST_ASSERT(!context.replay);
	}

	// From edit mode sim.replay starts the run (unthreaded here); the latch expectations are the CLI's lines. At t = 0
	// of a started run it needs no restart.
	TEST_FUNCTION(replayFromEditMode)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace ReplayTestHelpers;

		const QStringList cliLines = cliExpectLines(kLatchPath, kLatchStimuliPath);
		TEST_COMPARE(cliLines.size(), qsizetype(10));

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.replay"), context, { { "path", kLatchStimuliPath } }).ok);
		TEST_ASSERT(context.simulating() && !context.runner->threaded());
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "to", 3.6 } }).ok);
		const QVariantMap done = registry.run(QStringLiteral("query.replay"), context).data.toMap();
		TEST_COMPARE(done.value("passed").toInt(), 10);
		TEST_ASSERT(!done.value("active").toBool());
		TEST_ASSERT_M(replayLines(done) == cliLines, replayLines(done).join(" | ").toStdString());
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);

		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.replay"), context, { { "path", kLatchStimuliPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "to", 3.6 } }).ok);
		TEST_ASSERT_M(replayLines(registry.run(QStringLiteral("query.replay"), context).data.toMap()) == cliLines, "at t = 0 of a started run");
	}

	// An unreadable file, an invalid one and an unknown target are refused; nothing starts and nothing is posted.
	TEST_FUNCTION(refusalsChangeNothing)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace ReplayTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString invalid = dir.filePath("invalid.stim.json");
		const QString unknown = dir.filePath("unknown.stim.json");
		TEST_ASSERT(write(invalid, "{ \"stimuli\": [ 3 ] }"));
		TEST_ASSERT(write(unknown, "{ \"stimuli\": [ { \"time\": 0.1, \"target\": \"S2.switchManual\", \"kind\": \"set\", \"value\": true },"
								   " { \"time\": 0.2, \"target\": \"X9.switchManual\", \"kind\": \"set\", \"value\": true } ] }"));

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.replay"), context, { { "path", dir.filePath("missing.stim.json") } })), QString("file.readFailed"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.replay"), context, { { "path", invalid } })), QString("sim.badStimulusFile"));
		const CommandResult refused = registry.run(QStringLiteral("sim.replay"), context, { { "path", unknown } });
		TEST_ASSERT(!refused.ok);
		TEST_ASSERT(!context.simulating() && !context.replay);

		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(!registry.run(QStringLiteral("sim.replay"), context, { { "path", unknown } }).ok);
		TEST_ASSERT(context.runner->stimulusLog().empty() && !context.replay);
	}
};

TEST_INSTANTIATE(TST_replay);
