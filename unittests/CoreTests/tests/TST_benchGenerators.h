// @file TST_benchGenerators.h
// @brief The generated circuits of the CLI benchmarks (T-089, apps/CircuitSimCli/BenchGenerators.h) are valid: the
// nested hierarchy and the ladder in a block compile without findings and run (a pressed start button latches its
// contactor in that instance only), and the bus section gives bus wires. No timing.
#pragma once

#include "../../../apps/CircuitSimCli/BenchGenerators.h"
#include "CircuitSimulator.h"
#include "UnitTest.h"

namespace BenchGeneratorsTestHelpers
{
	using namespace CircuitSimulator;

	// Posts a toggle of `notation` (a start button's switchManual); false when it names nothing.
	inline bool press(Simulation& simulation, const Project& project, const QString& notation)
	{
		const SignalLookup button = signalFromText(project, project.root, notation);
		if (!button.ok())
			return false;
		Stimulus toggle;
		toggle.target = button.ref.path;
		toggle.target.push_back(button.ref.instance);
		toggle.action = button.ref.name;
		toggle.kind = Stimulus::Kind::ToggleInput;
		toggle.time = simulation.time();
		simulation.post(toggle);
		return true;
	}

	inline bool flag(const Simulation& simulation, const Project& project, const QString& notation)
	{
		const std::optional<SignalValue> value = simulation.frame()->value(project, project.root, notation);
		const bool* on = value ? std::get_if<bool>(&*value) : nullptr;
		return on && *on;
	}

	inline std::string findings(const CompileResult& result)
	{
		std::string text;
		for (const Diagnostic& diagnostic : result.diagnostics)
			text += diagnosticLine(diagnostic).toStdString() + "\n";
		return text;
	}
}

class TST_benchGenerators : public UnitTest::Test
{
	TEST_CLASS(TST_benchGenerators)
public:
	TST_benchGenerators()
		: Test("TST_benchGenerators")
	{
		ADD_TEST(TST_benchGenerators::nestedCompilesAndRuns);
		ADD_TEST(TST_benchGenerators::ladderInBlockRunsPerInstance);
		ADD_TEST(TST_benchGenerators::busSectionHasBusWires);
	}

private:
	// 2x3: the root places 3 Level 1 blocks, each 3 leaves of one rung: 9 rungs, 5 parts each, plus G1. The rated
	// voltage formulas resolve through both levels (a failure would be a compile finding).
	TEST_FUNCTION(nestedCompilesAndRuns)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BenchGeneratorsTestHelpers;

		Project project;
		Diagnostic error;
		Bench::Generated generated;
		TEST_ASSERT(Bench::generateNested(2, 3, project, error, &generated));
		TEST_COMPARE(generated.rungs, 9);
		TEST_COMPARE(generated.prefix, QStringLiteral("A1/A1/"));
		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model != nullptr && result.diagnostics.empty(), findings(result));
		if (!result.model)
			return;
		TEST_COMPARE(int(result.model->components.size()), 9 * 5 + 1);

		Simulation simulation(result.model);
		TEST_ASSERT(press(simulation, project, QStringLiteral("A1/A1/S1.switchManual")));
		simulation.advance(0.05);
		TEST_ASSERT(flag(simulation, project, QStringLiteral("A1/A1/K1.output")));
		TEST_ASSERT(flag(simulation, project, QStringLiteral("A1/A1/H1.on")));
		TEST_ASSERT(!flag(simulation, project, QStringLiteral("A3/A3/K1.output")));
		int resolved = 0;	// coils and lamps whose rated voltage came through the formulas: 24 (Level 1's u)
		for (const RuntimeModel::Component& component : result.model->components)
		{
			const auto voltage = component.parameters.find(Keys::kRatedVoltage);
			const double* volts = voltage != component.parameters.end() ? std::get_if<double>(&voltage->second) : nullptr;
			if (volts && component.path.size() == 3)
			{
				TEST_COMPARE(*volts, 24.0);
				++resolved;
			}
		}
		TEST_COMPARE(resolved, 9 * 2);

		// The benchmark sizes compile too.
		Project large;
		TEST_ASSERT(Bench::generateNested(3, 4, large, error, &generated));
		TEST_COMPARE(generated.rungs, 64);
		const CompileResult largeResult = compile(large, large.root);
		TEST_ASSERT_M(largeResult.model != nullptr && largeResult.diagnostics.empty(), findings(largeResult));
	}

	// The Panel block (a ladder between ports P and N) placed as A1 and A2: the view is A1's; a button in A2 latches
	// only A2's contactor.
	TEST_FUNCTION(ladderInBlockRunsPerInstance)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BenchGeneratorsTestHelpers;

		Project project;
		Diagnostic error;
		Bench::Generated generated;
		TEST_ASSERT(Bench::generateLadder(3, project, error, false, true, &generated));
		TEST_ASSERT(generated.view != project.root && generated.path.size() == 1);
		TEST_COMPARE(generated.rungs, 6);
		const Definition* panel = project.definition(generated.view);
		TEST_ASSERT(panel && panel->sheet(generated.sheet) && panel->sheet(generated.sheet)->instances().size() == 3 * 5 + 2);
		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model != nullptr && result.diagnostics.empty(), findings(result));
		if (!result.model)
			return;

		Simulation simulation(result.model);
		TEST_ASSERT(press(simulation, project, QStringLiteral("A2/S3.switchManual")));
		simulation.advance(0.05);
		TEST_ASSERT(flag(simulation, project, QStringLiteral("A2/K3.output")));
		TEST_ASSERT(!flag(simulation, project, QStringLiteral("A1/K3.output")));

		// The flat ladder (the baseline of T-021) is unchanged: S1 latches K1.
		Project flat;
		TEST_ASSERT(Bench::generateLadder(3, flat, error));
		const CompileResult flatResult = compile(flat, flat.root);
		TEST_ASSERT_M(flatResult.model != nullptr && flatResult.diagnostics.empty(), findings(flatResult));
		if (!flatResult.model)
			return;
		Simulation flatSimulation(flatResult.model);
		TEST_ASSERT(press(flatSimulation, flat, QStringLiteral("S1.switchManual")));
		flatSimulation.advance(0.05);
		TEST_ASSERT(flag(flatSimulation, flat, QStringLiteral("K1.output")));
	}

	TEST_FUNCTION(busSectionHasBusWires)
	{
		TEST_START;
		using namespace CircuitSimulator;

		Project project;
		Diagnostic error;
		Bench::Generated generated;
		TEST_ASSERT(Bench::generateLadder(4, project, error, false, false, &generated));
		const std::vector<Id> wires = Bench::addBusSection(project, generated, 3);
		TEST_COMPARE(int(wires.size()), 3);
		const std::shared_ptr<const BusNets> nets = busNets(project, *project.definition(generated.view));
		TEST_COMPARE(int(nets->wires.size()), 3);
		for (const Id wire : wires)
			TEST_ASSERT(nets->isBusWire(wire));
		TEST_ASSERT(nets->markers.empty());
		TEST_ASSERT(compile(project, project.root).model != nullptr);
	}
};

TEST_INSTANTIATE(TST_benchGenerators);
