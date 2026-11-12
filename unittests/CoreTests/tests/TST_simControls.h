// @file TST_simControls.h
// @brief Tests of the simulation controls for the GUI (T-026): recording saved as a stimulus file and replayed,
// sim.pause / sim.step / sim.speed, the speed reached (fake wall clock), sim.advance restoring the run state, and
// the runtime log shared between frames. No sleeps; the speed is measured against an injected clock.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace SimControlsTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	inline QVariantMap speedOf(const CommandRegistry& registry, CommandContext& context)
	{
		return registry.run(QStringLiteral("query.speed"), context).data.toMap();
	}

	// Runs an unthreaded runner at `speed` until 1 s of simulated time, with a fake wall clock that advances by
	// `wallPerSimulated` per simulated second at every frame. Returns speedReached as seen by the listener per frame.
	inline std::vector<double> reachedWithClock(const std::shared_ptr<const RuntimeModel>& model, double speed, double wallPerSimulated)
	{
		SimulationRunner runner(model, false);
		double wall = 100.0;
		double last = 0.0;
		std::vector<double> reached;
		runner.setWallClock([&wall] { return wall; });
		runner.setSpeed(speed);
		runner.setListener([&](const std::shared_ptr<const Frame>& frame) {
			wall += (frame->time - last) * wallPerSimulated;
			last = frame->time;
			reached.push_back(runner.speedReached());
			if (frame->time >= 1.0)
				runner.pause();
		});
		runner.start();
		reached.push_back(runner.speedReached());	// paused: 0
		return reached;
	}
}

class TST_simControls : public UnitTest::Test
{
	TEST_CLASS(TST_simControls)
public:
	TST_simControls()
		: Test("TST_simControls")
	{
		ADD_TEST(TST_simControls::recordingRoundTrip);
		ADD_TEST(TST_simControls::pauseStepSpeed);
		ADD_TEST(TST_simControls::advanceRestoresRunState);
		ADD_TEST(TST_simControls::speedReached);
		ADD_TEST(TST_simControls::logSharedBetweenFrames);
	}

private:
	// Live input saved by sim.saveRecording, loaded as a stimulus file, replays to the same frames.
	TEST_FUNCTION(recordingRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimControlsTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("recording.stim.json");

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext recorded;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), recorded, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), recorded).ok);
		// Live input (no time) between advances: set, release, toggle twice.
		const struct
		{
			double at;
			const char* target;
			const char* kind;
			bool value;
		} inputs[] = { { 0.1, "S2.switchManual", "set", true }, { 0.15, "S2.switchManual", "set", false },
					   { 0.6, "S1.switchManual", "toggle", false }, { 0.65, "S1.switchManual", "toggle", false } };
		std::vector<std::pair<double, std::string>> frames;
		for (const auto& input : inputs)
		{
			TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), recorded, { { "to", input.at } }).ok);
			frames.emplace_back(input.at, dump(*recorded.runner->frame()));
			QVariantMap arguments{ { "target", input.target }, { "kind", input.kind } };
			if (QLatin1String(input.kind) == QLatin1String("set"))
				arguments.insert("value", input.value);
			TEST_ASSERT(registry.run(QStringLiteral("sim.input"), recorded, arguments).ok);
		}
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), recorded, { { "to", 1.0 } }).ok);
		frames.emplace_back(1.0, dump(*recorded.runner->frame()));

		const CommandResult saved = registry.run(QStringLiteral("sim.saveRecording"), recorded, { { "path", path } });
		TEST_ASSERT(saved.ok && saved.data.toInt() == 4);

		// The file is a stimulus file: notation targets, set with a value, toggle without.
		QFile file(path);
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		const QJsonArray stimuli = QJsonDocument::fromJson(file.readAll()).object().value("stimuli").toArray();
		TEST_COMPARE(stimuli.size(), qsizetype(4));
		if (stimuli.size() == 4)
		{
			TEST_COMPARE(stimuli[0].toObject().value("target").toString(), QString("S2.switchManual"));
			TEST_COMPARE_F(stimuli[0].toObject().value("time").toDouble(), 0.1, 1e-12);
			TEST_ASSERT(stimuli[0].toObject().value("value").toBool());
			TEST_COMPARE(stimuli[2].toObject().value("kind").toString(), QString("toggle"));
			TEST_ASSERT(!stimuli[2].toObject().contains("value"));
		}

		// Replay: the entries as sim.input arguments, as the CLI does; the same frames at the same times.
		CommandContext replayed;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), replayed, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), replayed).ok);
		for (const QJsonValue& stimulus : stimuli)
		{
			TEST_ASSERT(registry.run(QStringLiteral("sim.input"), replayed, stimulus.toObject().toVariantMap()).ok);
		}
		for (const auto& [time, expected] : frames)
		{
			TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), replayed, { { "to", time } }).ok);
			TEST_ASSERT_M(dump(*replayed.runner->frame()) == expected, "at " + std::to_string(time));
		}
		TEST_ASSERT(replayed.runner->stimulusLog() == recorded.runner->stimulusLog());

		// The CLI takes the file.
		CliOptions options;
		options.project = kLatchPath;
		options.stimuli = path;
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.contains("time 0.650\n"), output.toStdString());

		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.saveRecording"), recorded, { { "path", dir.filePath("no/such/dir/x.json") } })),
					 QString("file.writeFailed"));
	}

	TEST_FUNCTION(pauseStepSpeed)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimControlsTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context, { { "threaded", true }, { "speed", 0.0 } }).ok);
		TEST_ASSERT(speedOf(registry, context).value("running").toBool());

		// Pause returns stopped: the time stays.
		const CommandResult paused = registry.run(QStringLiteral("sim.pause"), context);
		TEST_ASSERT(paused.ok);
		const QVariantMap stopped = speedOf(registry, context);
		TEST_ASSERT(!stopped.value("running").toBool() && stopped.value("reached").toDouble() == 0.0);
		TEST_COMPARE_F(context.runner->frame()->time, paused.data.toDouble(), 1e-12);

		// Single steps while paused.
		const CommandResult stepped = registry.run(QStringLiteral("sim.step"), context, { { "count", 3 } });
		TEST_ASSERT(stepped.ok);
		TEST_COMPARE_F(stepped.data.toDouble(), paused.data.toDouble() + 0.003, 1e-9);
		TEST_COMPARE_F(registry.run(QStringLiteral("sim.step"), context).data.toDouble(), paused.data.toDouble() + 0.004, 1e-9);
		for (const QVariant& count : { QVariant(0), QVariant(1.5), QVariant(-2) })
		{
			TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.step"), context, { { "count", count } })), QString("command.badArgument"));
		}

		// Speed.
		TEST_ASSERT(registry.run(QStringLiteral("sim.speed"), context, { { "factor", 2.5 } }).ok);
		TEST_COMPARE_F(speedOf(registry, context).value("speed").toDouble(), 2.5, 1e-12);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.speed"), context, { { "factor", -1 } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.speed"), context)), QString("command.missingArgument"));
		TEST_ASSERT(registry.run(QStringLiteral("sim.speed"), context, { { "factor", 0 } }).ok);

		// Run on; no single steps while running; pause again.
		TEST_ASSERT(registry.run(QStringLiteral("sim.pause"), context, { { "paused", false } }).ok);
		TEST_ASSERT(speedOf(registry, context).value("running").toBool());
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.step"), context)), QString("sim.running"));
		TEST_ASSERT(registry.run(QStringLiteral("sim.pause"), context).ok);
		TEST_ASSERT(!speedOf(registry, context).value("running").toBool());

		// Unthreaded, running on would never return.
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.pause"), context, { { "paused", false } })), QString("sim.notThreaded"));
		TEST_COMPARE_F(registry.run(QStringLiteral("sim.step"), context, { { "count", 2 } }).data.toDouble(), 0.002, 1e-12);
		TEST_ASSERT(registry.run(QStringLiteral("sim.pause"), context).ok);
	}

	// sim.advance runs unpaced, then gives back the speed and a run that was going on.
	TEST_FUNCTION(advanceRestoresRunState)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimControlsTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);

		// Unthreaded: the speed comes back, it stays paused.
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.speed"), context, { { "factor", 3 } }).ok);
		TEST_COMPARE_F(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.1 } }).data.toDouble(), 0.1, 1e-12);
		QVariantMap state = speedOf(registry, context);
		TEST_COMPARE_F(state.value("speed").toDouble(), 3.0, 1e-12);
		TEST_ASSERT(!state.value("running").toBool());

		// Threaded and running at real time: running again afterwards, at real time.
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context, { { "threaded", true }, { "speed", 1.0 } }).ok);
		const CommandResult advanced = registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.5 } });
		TEST_ASSERT(advanced.ok && advanced.data.toDouble() >= 0.5 - 1e-9);
		state = speedOf(registry, context);
		TEST_COMPARE_F(state.value("speed").toDouble(), 1.0, 1e-12);
		TEST_ASSERT(state.value("running").toBool());

		// Threaded and paused: paused afterwards.
		TEST_ASSERT(registry.run(QStringLiteral("sim.pause"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.1 } }).ok);
		state = speedOf(registry, context);
		TEST_COMPARE_F(state.value("speed").toDouble(), 1.0, 1e-12);
		TEST_ASSERT(!state.value("running").toBool());
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
	}

	// The speed reached against a fake wall clock: it keeps up, it falls behind, unpaced.
	TEST_FUNCTION(speedReached)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimControlsTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;

		const struct
		{
			double speed;
			double wallPerSimulated;
			double before;	// until the first measurement
			double reached;
		} cases[] = { { 1.0, 1.0, 1.0, 1.0 }, { 2.0, 0.5, 2.0, 2.0 }, { 1.0, 2.0, 1.0, 0.5 }, { 4.0, 1.0, 4.0, 1.0 },
					  { SimulationRunner::asFastAsPossible, 0.8, 0.0, 1.25 } };
		for (const auto& c : cases)
		{
			const std::string name = "speed " + std::to_string(c.speed) + " wall " + std::to_string(c.wallPerSimulated);
			const std::vector<double> reached = reachedWithClock(model, c.speed, c.wallPerSimulated);
			TEST_ASSERT_M(reached.size() > 3, name);
			if (reached.size() <= 3)
				continue;
			TEST_ASSERT_M(std::abs(reached.front() - c.before) < 1e-9, name + " first " + std::to_string(reached.front()));
			TEST_ASSERT_M(std::abs(reached[reached.size() - 2] - c.reached) < 1e-6, name + " last " + std::to_string(reached[reached.size() - 2]));
			TEST_ASSERT_M(reached.back() == 0.0, name);
		}
	}

	// Frames share the log: a frame keeps the entries it was published with while the log grows past reallocations.
	TEST_FUNCTION(logSharedBetweenFrames)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimulationTestHelpers;

		// A 12 V lamp on 24 V: every toggle raises or clears an overvoltage.
		const Project project = loop(loadOrEmpty(kLibraryPath), { "supply", 2, 10, "G1" }, "sw_no", "S1", { { Keys::kRatedVoltage, 12.0 } }, 12);
		Simulation simulation(compiled(project));
		std::vector<std::shared_ptr<const Frame>> frames;
		for (int k = 0; k < 40; ++k)
		{
			post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
			simulation.advance(0.002);
			frames.push_back(simulation.frame());
		}
		TEST_ASSERT(frames[1]->log.begin() == frames[2]->log.begin());	// not copied
		for (std::size_t k = 0; k < frames.size(); ++k)
		{
			const RuntimeLog& log = frames[k]->log;
			TEST_COMPARE(log.size(), k + 1);
			if (log.size() != k + 1)
				continue;
			bool alternates = true;
			for (std::size_t e = 0; e < log.size(); ++e)
				alternates = alternates && log[e].kind == (e % 2 == 0 ? LogEntry::Kind::Raised : LogEntry::Kind::Cleared)
							 && log[e].diagnostic.code == QLatin1String("runtime.overvoltage");
			TEST_ASSERT_M(alternates, "frame " + std::to_string(k));
		}
	}
};

TEST_INSTANTIATE(TST_simControls);
