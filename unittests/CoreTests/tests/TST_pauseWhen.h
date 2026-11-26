// @file TST_pauseWhen.h
// @brief Pause When and Run Until (T-182; D7, 03-simulation-engine section 8): the runner pauses on the step where a
// condition turns true (stardelta-doc, Q1.output), threaded and unthreaded, and not again while it holds; sim.pauseWhen
// on a protection trip (a source's breaker) stops at the trip step; the list lasts across runs, goes with the project
// and sim.clearPauseWhen clears it; sim.runUntil stops at a time or a signal. No sleeps, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_runner.h"

namespace PauseWhenTestHelpers
{
	using namespace CircuitSimulator;
	using namespace RunnerTestHelpers;

	const QString kStarDeltaDocPath = QStringLiteral(":/examples/stardelta-doc.csim");

	// F1 and Q0 switched on at 0 s (T-174: protective devices start open), S1 pressed from 0.1 to 0.2 s (Q1 pulls in
	// and holds), S0 from 1.1 to 1.2 s (stop), S1 again from 1.5 to 1.6 s.
	inline std::vector<Stimulus> starDeltaStimuli(const Project& project)
	{
		return { timed(project, "F1.switchManual", true, 0.0), timed(project, "Q0.switchManual", true, 0.0),
				 timed(project, "F1.switchManual", false, 0.01), timed(project, "Q0.switchManual", false, 0.01),
				 timed(project, "S1.switchManual", true, 0.1), timed(project, "S1.switchManual", false, 0.2),
				 timed(project, "S0.switchManual", true, 1.1), timed(project, "S0.switchManual", false, 1.2),
				 timed(project, "S1.switchManual", true, 1.5), timed(project, "S1.switchManual", false, 1.6) };
	}

	// The times of the frames, step by step, where `notation` turns true, up to `until` (a Simulation without runner).
	inline std::vector<double> risingTimes(const Project& project, const std::shared_ptr<const RuntimeModel>& model, const char* notation, double until)
	{
		Simulation simulation(model);
		for (const Stimulus& stimulus : starDeltaStimuli(project))
			simulation.post(stimulus);
		std::vector<double> times;
		bool before = false;
		while (simulation.time() < until)
		{
			simulation.advance(Simulation::defaultStep);
			const bool now = flagOf(*simulation.frame(), project, notation);
			if (now && !before)
				times.push_back(simulation.frame()->time);
			before = now;
		}
		return times;
	}

	// The latch example with a wire that shorts G1 (as in the GUI test of the tripped source).
	inline bool openShortedLatch(const CommandRegistry& registry, CommandContext& context)
	{
		return registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok
			&& registry.run(QStringLiteral("edit.addWire"), context,
							{ { "points", QVariantList{ QVariantList{ 30, 4 }, QVariantList{ 34, 4 }, QVariantList{ 34, 20 }, QVariantList{ 30, 20 } } } }).ok;
	}

	inline double advance(const CommandRegistry& registry, CommandContext& context, double seconds)
	{
		const CommandResult result = registry.run(QStringLiteral("sim.advance"), context, { { "seconds", seconds } });
		return result.ok ? result.data.toDouble() : -1.0;
	}

	inline QString firstCode(const CommandResult& result)
	{
		return result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
	}
}

class TST_pauseWhen : public UnitTest::Test
{
	TEST_CLASS(TST_pauseWhen)
public:
	TST_pauseWhen()
		: Test("TST_pauseWhen")
	{
		ADD_TEST(TST_pauseWhen::pausesWhereSignalTurnsTrue);
		ADD_TEST(TST_pauseWhen::protectionTripCommands);
		ADD_TEST(TST_pauseWhen::runUntilCommand);
	}

private:
	// Q1.output (the main contactor of stardelta-doc) turns true: the run pauses at that step, threaded and unthreaded,
	// runs on without pausing while it holds, and pauses again where it turns true the second time.
	TEST_FUNCTION(pausesWhereSignalTurnsTrue)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PauseWhenTestHelpers;

		const Project project = loadOrEmpty(kStarDeltaDocPath);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		const std::vector<double> rising = risingTimes(project, model, "Q1.output", 2.0);
		TEST_COMPARE(rising.size(), std::size_t(2));
		if (rising.size() != 2)
			return;
		TEST_ASSERT(rising[0] > 0.1 && rising[0] < 0.3 && rising[1] > 1.5 && rising[1] < 1.7);

		for (const bool threaded : { false, true })
		{
			const std::string mode = threaded ? "threaded" : "unthreaded";
			SimulationRunner runner(model, threaded);
			runner.setSpeed(SimulationRunner::asFastAsPossible);
			for (const Stimulus& stimulus : starDeltaStimuli(project))
				runner.post(stimulus);
			std::vector<Diagnostic> problems;
			SimulationRunner::PauseCondition q1;
			q1.condition = signalCondition(project, project.root, QStringLiteral("Q1.output"), SignalValue(true), 0.0, &problems);
			TEST_ASSERT(q1.condition && problems.empty());
			runner.setPauseConditions({ q1 });
			TEST_ASSERT(!runner.pauseHit());

			runner.start();
			TEST_ASSERT(runner.wait(kTimeout));
			TEST_ASSERT_M(std::abs(runner.frame()->time - rising[0]) < 1e-9, mode + " " + std::to_string(runner.frame()->time));
			TEST_ASSERT(flagOf(*runner.frame(), project, "Q1.output"));
			std::optional<SimulationRunner::PauseHit> hit = runner.pauseHit();
			TEST_ASSERT_M(hit && hit->condition == 0 && std::abs(hit->time - rising[0]) < 1e-9, mode);
			TEST_ASSERT(!runner.running());

			// While it holds, a run goes on; a condition set again while it holds does not pause either.
			runner.setPauseConditions({ q1 });
			runner.runUntil(1.0);
			TEST_ASSERT(runner.wait(kTimeout));
			TEST_COMPARE_F(runner.frame()->time, 1.0, 1e-9);
			TEST_ASSERT(!runner.pauseHit());

			// Single steps keep the watch: through S0 (Q1 drops), then a run pauses where S1 pulls Q1 in again.
			for (int k = 0; k < 300; ++k)
				runner.singleStep();
			TEST_ASSERT(runner.wait(kTimeout));
			TEST_ASSERT(!flagOf(*runner.frame(), project, "Q1.output"));
			runner.start();
			TEST_ASSERT(runner.wait(kTimeout));
			TEST_ASSERT_M(std::abs(runner.frame()->time - rising[1]) < 1e-9, mode + " " + std::to_string(runner.frame()->time));
			hit = runner.pauseHit();
			TEST_ASSERT(hit && hit->condition == 0);

			// No conditions: a run to 2 s goes through.
			runner.setPauseConditions({});
			TEST_ASSERT(!runner.pauseHit());
			runner.runUntil(2.0);
			TEST_ASSERT(runner.wait(kTimeout));
			TEST_COMPARE_F(runner.frame()->time, 2.0, 1e-9);
		}
	}

	// sim.pauseWhen {protectionTrip} stops sim.advance at the step where G1's breaker trips; query.pauseWhen names it;
	// sim.clearPauseWhen clears; the list lasts across runs and goes with the project.
	TEST_FUNCTION(protectionTripCommands)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PauseWhenTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);

		// The trip step, by sim.advance with a signal condition.
		CommandContext reference;
		TEST_ASSERT(openShortedLatch(registry, reference));
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), reference).ok);
		const CommandResult tripped = registry.run(QStringLiteral("sim.advance"), reference, { { "seconds", 1.0 }, { "signal", "G1.tripped" }, { "value", true } });
		TEST_ASSERT(tripped.ok);
		const double tripTime = tripped.data.toDouble();
		TEST_ASSERT_M(tripTime > 0.0 && tripTime < 0.1, std::to_string(tripTime));

		CommandContext context;
		TEST_ASSERT(openShortedLatch(registry, context));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.pauseWhen"), context, { { "signal", "K1.output" } })), QString("command.missingArgument"));
		TEST_ASSERT(!registry.run(QStringLiteral("sim.pauseWhen"), context, { { "signal", "Z9.output" }, { "value", true } }).ok);
		TEST_COMPARE(registry.run(QStringLiteral("sim.pauseWhen"), context, { { "protectionTrip", true } }).data.toInt(), 0);
		TEST_COMPARE(registry.run(QStringLiteral("sim.pauseWhen"), context, { { "protectionTrip", true } }).data.toInt(), 0);	// once
		TEST_COMPARE(registry.run(QStringLiteral("sim.pauseWhen"), context, { { "signal", "K1.output" }, { "value", true } }).data.toInt(), 1);
		QVariantMap listed = registry.run(QStringLiteral("query.pauseWhen"), context).data.toMap();
		QVariantList conditions = listed.value("conditions").toList();
		TEST_COMPARE(conditions.size(), qsizetype(2));
		TEST_ASSERT(!listed.contains("hit"));
		if (conditions.size() == 2)
		{
			TEST_COMPARE(conditions[0].toMap().value("text").toString(), QString("protection trip"));
			TEST_COMPARE(conditions[1].toMap().value("text").toString(), QString("K1.output = true"));
		}

		// The run pauses at the trip step.
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_COMPARE_F(advance(registry, context, 1.0), tripTime, 1e-9);
		TEST_ASSERT(registry.run(QStringLiteral("query.signal"), context, { { "signal", "G1.tripped" } }).data.toBool());
		listed = registry.run(QStringLiteral("query.pauseWhen"), context).data.toMap();
		const QVariantMap hit = listed.value("hit").toMap();
		TEST_COMPARE(hit.value("index").toInt(), 0);
		TEST_COMPARE(hit.value("signal").toString(), QString("G1.tripped"));
		TEST_COMPARE_F(hit.value("time").toDouble(), tripTime, 1e-9);
		// It stays tripped: no new pause.
		TEST_COMPARE_F(advance(registry, context, 0.5), tripTime + 0.5, 1e-9);

		// Clear works.
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.clearPauseWhen"), context, { { "index", 2 } })), QString("command.badArgument"));
		TEST_ASSERT(registry.run(QStringLiteral("sim.clearPauseWhen"), context, { { "index", 1 } }).ok);
		TEST_COMPARE(registry.run(QStringLiteral("query.pauseWhen"), context).data.toMap().value("conditions").toList().size(), qsizetype(1));
		TEST_ASSERT(registry.run(QStringLiteral("sim.clearPauseWhen"), context).ok);
		listed = registry.run(QStringLiteral("query.pauseWhen"), context).data.toMap();
		TEST_ASSERT(listed.value("conditions").toList().isEmpty() && !listed.contains("hit"));
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_COMPARE_F(advance(registry, context, 1.0), 1.0, 1e-9);

		// Set in edit mode, it lasts across runs.
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.pauseWhen"), context, { { "protectionTrip", true } }).ok);
		for (int run = 0; run < 2; ++run)
		{
			TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
			TEST_COMPARE_F(advance(registry, context, 1.0), tripTime, 1e-9);
			TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
		}
		// Another project starts without.
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("query.pauseWhen"), context).data.toMap().value("conditions").toList().isEmpty());
	}

	// sim.runUntil: to a time, to a signal; arguments checked.
	TEST_FUNCTION(runUntilCommand)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PauseWhenTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.speed"), context, { { "factor", 0.0 } }).ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.runUntil"), context)), QString("command.missingArgument"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.runUntil"), context, { { "signal", "K1.output" } })), QString("command.missingArgument"));
		TEST_ASSERT(!registry.run(QStringLiteral("sim.runUntil"), context, { { "signal", "Z9.output" }, { "value", true } }).ok);

		const CommandResult reached = registry.run(QStringLiteral("sim.runUntil"), context, { { "to", 1.0 } });
		TEST_ASSERT(reached.ok);
		TEST_COMPARE_F(reached.data.toDouble(), 1.0, 1e-9);
		TEST_ASSERT(!context.runner->running());

		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), context, { { "target", "S2.switchManual" }, { "value", true } }).ok);
		const CommandResult pulled = registry.run(QStringLiteral("sim.runUntil"), context, { { "signal", "K1.output" }, { "value", true } });
		TEST_ASSERT(pulled.ok && pulled.data.toDouble() > 1.0 && pulled.data.toDouble() < 1.1);
		TEST_ASSERT(registry.run(QStringLiteral("query.signal"), context, { { "signal", "K1.output" } }).data.toBool());
	}
};

TEST_INSTANTIATE(TST_pauseWhen);
