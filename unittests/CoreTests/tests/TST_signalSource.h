// @file TST_signalSource.h
// @brief The signal source (T-219): one pin, its `potential` L1 L2 L3 (230 V to N at 0, -120 and +120 degrees), N, PE,
// L+ (24 V DC) or M; L1 to N is 230 V, L1 to L2 about 398 V, L+ to M 24 V; a lamp between an L1 and an N lights; the
// potential and dcVoltage parameters set the voltage; erc.signalSourceWithSupply on a net a supply Source, a transformer
// secondary or a power supply output feeds (not a transformer primary or a power supply input) and
// erc.signalSourcesConflict on a net with two potentials, both dropped by severity Off.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_fullErc.h"
#include "tests/TST_idealWires.h"
#include <cmath>

namespace SignalSourceTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;
	using namespace SimulationTestHelpers;

	// A signal source of `potential` at (x, y): its pin is at (x, y + 2).
	inline PartAt signal(int x, int y, const char* potential, std::map<QString, ParameterValue> parameters = {})
	{
		parameters[Keys::kPotential] = QString::fromLatin1(potential);
		return { "signal_source", x, y, QString(), std::move(parameters) };
	}

	// The id of the root's `k`-th instance (the order of buildCircuit's parts).
	inline Id instanceAt(const Project& project, std::size_t k)
	{
		return project.definition(project.root)->sheets().front().instances()[k].id();
	}

	// The solved potential at pin 1 (the only pin) of the root's `k`-th instance, a signal source.
	inline NetworkSolver::Value potentialOf(const Simulation& simulation, const Project& project, std::size_t k)
	{
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const int node = frame->model->node(InstancePath{ instanceAt(project, k) }, 1);
		return node >= 0 ? frame->electrical->nodes[std::size_t(node)] : NetworkSolver::Value{ std::nan(""), {} };
	}

	// RMS voltage between the pins of the root's `a`-th and `b`-th instances.
	inline double between(const Simulation& simulation, const Project& project, std::size_t a, std::size_t b)
	{
		const NetworkSolver::Value va = potentialOf(simulation, project, a);
		const NetworkSolver::Value vb = potentialOf(simulation, project, b);
		return std::hypot(va.dc - vb.dc, std::abs(va.ac - vb.ac));
	}
}

class TST_signalSource : public UnitTest::Test
{
	TEST_CLASS(TST_signalSource)
public:
	TST_signalSource()
		: Test("TST_signalSource")
	{
		ADD_TEST(TST_signalSource::libraryPart);
		ADD_TEST(TST_signalSource::voltages);
		ADD_TEST(TST_signalSource::lampBetweenL1AndN);
		ADD_TEST(TST_signalSource::parametersSetTheVoltage);
		ADD_TEST(TST_signalSource::withSupply);
		ADD_TEST(TST_signalSource::conflict);
	}

private:
	// "Signal source": behaviour Source of kind point, category sources, no tag letter, one pin "1"; potential L1 of the
	// seven, 230 V, 50 Hz, 24 V DC.
	TEST_FUNCTION(libraryPart)
	{
		TEST_START;
		using namespace SignalSourceTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Definition* part = library.definition(stableId("signal_source"));
		TEST_ASSERT(part != nullptr);
		if (!part)
			return;
		TEST_COMPARE(part->id().toString(QUuid::WithoutBraces), QString("ccafe56d-14d3-57a3-9186-c074345a82c1"));
		TEST_COMPARE(part->behaviour, Keys::kSource);
		TEST_COMPARE(part->category, QString("sources"));
		TEST_COMPARE(part->tagLetter, QString());
		TEST_COMPARE(localized(part->name, "en"), QString("Signal source"));
		TEST_COMPARE(localized(part->name, "de"), QString("Signalquelle"));
		TEST_ASSERT(part->pins().size() == 1 && part->pins().front().name == QString("1"));
		TEST_ASSERT(part->parameter(Keys::kKind) && part->parameter(Keys::kKind)->defaultValue == ParameterValue(Keys::kPoint));
		const ParameterDecl* potential = part->parameter(Keys::kPotential);
		TEST_ASSERT(potential && potential->defaultValue == ParameterValue(Keys::kPotentialL1));
		if (potential)
		{
			QStringList values;
			for (const ParameterChoice& choice : potential->choices)
				values << std::get<QString>(choice.value);
			TEST_COMPARE(values, QStringList({ "L1", "L2", "L3", "N", "PE", "L+", "M" }));
		}
		TEST_ASSERT(part->parameter(Keys::kVoltage) && part->parameter(Keys::kVoltage)->defaultValue == ParameterValue(230.0));
		TEST_ASSERT(part->parameter(Keys::kFrequency) && part->parameter(Keys::kFrequency)->defaultValue == ParameterValue(50.0));
		TEST_ASSERT(part->parameter(Keys::kDcVoltage) && part->parameter(Keys::kDcVoltage)->defaultValue == ParameterValue(24.0));
	}

	// Seven unwired signal sources: L1 to N 230 V, L1 to L2 and L2 to L3 about 398 V (230 x sqrt 3), L3 at +120 degrees,
	// L+ to M 24 V, N, PE and M at 0 V; no finding of T-219.
	TEST_FUNCTION(voltages)
	{
		TEST_START;
		using namespace SignalSourceTestHelpers;

		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ signal(0, 0, "L1"), signal(4, 0, "L2"), signal(8, 0, "L3"), signal(12, 0, "N"), signal(16, 0, "PE"), signal(20, 0, "L+"),
			  signal(24, 0, "M") }, {});
		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model != nullptr, CompileTestHelpers::codes(result));
		TEST_COMPARE(FullErcTestHelpers::withCode(result.diagnostics, "erc.signalSourceWithSupply").size(), std::size_t(0));
		TEST_COMPARE(FullErcTestHelpers::withCode(result.diagnostics, "erc.signalSourcesConflict").size(), std::size_t(0));
		Simulation simulation(result.model);
		simulation.advance(0.01);
		TEST_COMPARE_F(between(simulation, project, 0, 3), 230.0, 1e-6);
		TEST_COMPARE_F(between(simulation, project, 1, 3), 230.0, 1e-6);
		TEST_COMPARE_F(between(simulation, project, 2, 3), 230.0, 1e-6);
		TEST_COMPARE_F(between(simulation, project, 0, 1), 230.0 * std::sqrt(3.0), 1e-6);
		TEST_COMPARE_F(between(simulation, project, 1, 2), 230.0 * std::sqrt(3.0), 1e-6);
		TEST_ASSERT(std::abs(between(simulation, project, 0, 1) - 398.4) < 0.1);
		TEST_COMPARE_F(std::arg(potentialOf(simulation, project, 0).ac) * 180 / std::acos(-1.0), 0.0, 1e-6);
		TEST_COMPARE_F(std::arg(potentialOf(simulation, project, 1).ac) * 180 / std::acos(-1.0), -120.0, 1e-6);
		TEST_COMPARE_F(std::arg(potentialOf(simulation, project, 2).ac) * 180 / std::acos(-1.0), 120.0, 1e-6);
		TEST_COMPARE_F(between(simulation, project, 5, 6), 24.0, 1e-9);
		TEST_COMPARE_F(potentialOf(simulation, project, 5).dc, 24.0, 1e-9);
		for (const std::size_t k : { std::size_t(3), std::size_t(4), std::size_t(6) })
			TEST_COMPARE_F(IdealWireTestHelpers::magnitude(potentialOf(simulation, project, k)), 0.0, 1e-9);
	}

	// A 230 V lamp H1 at (10,10) between a signal source L1 (pin at (10,6)) and a signal source N (pin at (14,12)) lights
	// with 230 V across it, without a supply part.
	TEST_FUNCTION(lampBetweenL1AndN)
	{
		TEST_START;
		using namespace SignalSourceTestHelpers;

		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ signal(10, 4, "L1"), { "lamp", 10, 10, "H1", { { Keys::kRatedVoltage, 230.0 } } }, signal(14, 10, "N") },
			{ { 10, 6, 10, 8 }, { 10, 12, 14, 12 } });
		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model != nullptr, CompileTestHelpers::codes(result));
		TEST_COMPARE(FullErcTestHelpers::withCode(result.diagnostics, "erc.signalSourceWithSupply").size(), std::size_t(0));
		TEST_COMPARE(FullErcTestHelpers::withCode(result.diagnostics, "erc.signalSourcesConflict").size(), std::size_t(0));
		Simulation simulation(result.model);
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_ASSERT(!flag(simulation, project, "H1.warning"));
		const double lampVoltage = IdealWireTestHelpers::across(simulation, project, "H1.X1", "H1.X2");
		TEST_ASSERT_M(std::abs(lampVoltage - 230.0) < 0.5, std::to_string(lampVoltage));
	}

	// The potential parameter picks the voltage: the same source as L1 is 230 V AC to an N, as L+ 24 V DC, as L+ with
	// dcVoltage 12 V 12 V, as L1 with voltage 120 V 120 V, as M 0 V.
	TEST_FUNCTION(parametersSetTheVoltage)
	{
		TEST_START;
		using namespace SignalSourceTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const auto voltage = [&library](const char* potential, std::map<QString, ParameterValue> parameters) {
			const Project project = buildCircuit(library, { signal(0, 0, potential, std::move(parameters)), signal(4, 0, "N") }, {});
			Simulation simulation(compiled(project));
			simulation.advance(0.01);
			const NetworkSolver::Value value = potentialOf(simulation, project, 0);
			return std::make_pair(value.dc, std::abs(value.ac));
		};
		TEST_COMPARE_F(voltage("L1", {}).first, 0.0, 1e-9);
		TEST_COMPARE_F(voltage("L1", {}).second, 230.0, 1e-6);
		TEST_COMPARE_F(voltage("L+", {}).first, 24.0, 1e-9);
		TEST_COMPARE_F(voltage("L+", {}).second, 0.0, 1e-9);
		TEST_COMPARE_F(voltage("L+", { { Keys::kDcVoltage, 12.0 } }).first, 12.0, 1e-9);
		TEST_COMPARE_F(voltage("L1", { { Keys::kVoltage, 120.0 } }).second, 120.0, 1e-6);
		TEST_COMPARE_F(voltage("M", {}).first, 0.0, 1e-9);
		TEST_COMPARE_F(voltage("M", {}).second, 0.0, 1e-9);
	}

	// Signal sources wired to the DC supply's L+, to the secondary 2U1 of a transformer 1~ and to the output L+ of a power
	// supply warn erc.signalSourceWithSupply (argument the potential, at the signal source and the supply); those on the
	// transformer's primary 1U1 and the power supply's input L do not. Severity Off drops the findings.
	TEST_FUNCTION(withSupply)
	{
		TEST_START;
		using namespace SignalSourceTestHelpers;

		Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "supply", 0, 10, "G1" }, signal(6, 6, "L+"),					// 0, 1: G1.L+ at (0,8)
			  { "tr1", 20, 10, "T1" }, signal(19, 16, "L1"), signal(19, 0, "L1"),	// 2, 3, 4: T1.2U1 at (19,13), T1.1U1 at (19,7)
			  { "psu", 40, 10, "T2" }, signal(38, 16, "L+"), signal(38, 0, "L1") },	// 5, 6, 7: T2.L+ at (38,14), T2.L at (38,6)
			{ { 0, 8, 6, 8 }, { 19, 13, 19, 18 }, { 19, 2, 19, 7 }, { 38, 14, 38, 18 }, { 38, 2, 38, 6 } });
		const CompileResult result = compile(project, project.root);
		const std::vector<Diagnostic> found = FullErcTestHelpers::withCode(result.diagnostics, "erc.signalSourceWithSupply");
		TEST_ASSERT_M(found.size() == 3, CompileTestHelpers::codes(result));
		if (found.size() != 3)
			return;
		const std::pair<std::size_t, std::size_t> expected[] = { { 1, 0 }, { 3, 2 }, { 6, 5 } };	// (signal source, supply)
		const QString potentials[] = { "L+", "L1", "L+" };
		for (std::size_t k = 0; k < 3; ++k)
		{
			const auto at = std::find_if(found.begin(), found.end(), [&](const Diagnostic& diagnostic) {
				return !diagnostic.locations.empty() && diagnostic.locations.front().element == instanceAt(project, expected[k].first);
			});
			TEST_ASSERT_M(at != found.end(), std::to_string(k));
			if (at == found.end())
				continue;
			TEST_ASSERT(at->source == Diagnostic::Source::Erc && at->severity == Diagnostic::Severity::Warning);
			TEST_COMPARE(at->arguments, QStringList{ potentials[k] });
			TEST_ASSERT(at->locations.size() == 2 && at->locations[1].element == instanceAt(project, expected[k].second));
		}
		TEST_COMPARE(FullErcTestHelpers::withCode(result.diagnostics, "erc.signalSourcesConflict").size(), std::size_t(0));

		project.settings.erc[QStringLiteral("erc.signalSourceWithSupply")] = ErcSeverity::Off;
		TEST_COMPARE(FullErcTestHelpers::withCode(compile(project, project.root).diagnostics, "erc.signalSourceWithSupply").size(), std::size_t(0));
	}

	// Signal sources L1 and N wired together warn erc.signalSourcesConflict once (arguments L1 and N, at both); two L1 on
	// one net do not, nor N and PE apart. Severity Off drops it.
	TEST_FUNCTION(conflict)
	{
		TEST_START;
		using namespace SignalSourceTestHelpers;

		Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ signal(0, 0, "L1"), signal(4, 0, "N"), signal(10, 0, "L1"), signal(14, 0, "L1"), signal(20, 0, "N"), signal(24, 0, "PE") },
			{ { 0, 2, 4, 2 }, { 10, 2, 14, 2 } });
		const CompileResult result = compile(project, project.root);
		const std::vector<Diagnostic> found = FullErcTestHelpers::withCode(result.diagnostics, "erc.signalSourcesConflict");
		TEST_ASSERT_M(found.size() == 1, CompileTestHelpers::codes(result));
		if (found.size() != 1)
			return;
		TEST_ASSERT(found.front().source == Diagnostic::Source::Erc && found.front().severity == Diagnostic::Severity::Warning);
		TEST_COMPARE(found.front().arguments, QStringList({ "L1", "N" }));
		TEST_ASSERT(found.front().locations.size() == 2);
		if (found.front().locations.size() == 2)
		{
			TEST_ASSERT(found.front().locations[0].element == instanceAt(project, 0) || found.front().locations[1].element == instanceAt(project, 0));
			TEST_ASSERT(found.front().locations[0].element == instanceAt(project, 1) || found.front().locations[1].element == instanceAt(project, 1));
		}
		TEST_COMPARE(FullErcTestHelpers::withCode(result.diagnostics, "erc.signalSourceWithSupply").size(), std::size_t(0));

		project.settings.erc[QStringLiteral("erc.signalSourcesConflict")] = ErcSeverity::Off;
		TEST_COMPARE(FullErcTestHelpers::withCode(compile(project, project.root).diagnostics, "erc.signalSourcesConflict").size(), std::size_t(0));
	}
};

TEST_INSTANTIATE(TST_signalSource);
