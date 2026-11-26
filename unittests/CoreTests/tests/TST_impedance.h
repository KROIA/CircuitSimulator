// @file TST_impedance.h
// @brief Complex impedance (T-175, D-060 Q7, I7) against analytic results: the solver's impedance (RL series at
// 50 Hz to 1e-9, RC low pass, series resonance, a capacitor blocks DC, open and finite impedances keep the pattern);
// the passive parts of the library (inductor on DC is its resistance, resonance at the source frequency, an
// unbalanced star with a capacitor phase, potentiometer and rheostat on the wiper position); the source frequency
// (60 Hz moves the resonance, mixed frequencies are refused); cos phi (Motor3 at cos phi 0.85 draws In at load 1,
// lagging by phi; the 1~ motor lags by its cos phi); the passive golden round-trips and simulates.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_idealWires.h"
#include "tests/TST_tunable.h"
#include <QFile>
#include <cmath>
#include <complex>
#include <limits>

namespace ImpedanceTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;
	using Complex = NetworkSolver::Complex;

	const double kTwoPi = 2 * std::acos(-1.0);
	const double kOpen = std::numeric_limits<double>::infinity();
	const double kFloor = 1e-2;	// ElectricalNetwork::minimumResistance
	const QUuid kPassiveRoot = QUuid(QStringLiteral("{8a3f61c2-5b0e-4d7a-9c41-2e6f0b7d3a95}"));

	inline QString passiveGoldenPath() { return QStringLiteral(CS_FIXTURES_DIR "/passive/passive.csim"); }

	inline bool relative(Complex value, Complex expected, double tolerance)
	{
		return std::abs(value - expected) <= tolerance * std::abs(expected);
	}

	// `source` at (0,10) with its feed pin at (feedX, 8) and its return pin at (returnX, returnY); the parts in series
	// at x = 6, part k at (6, 10 + 6k) with pin 1 at the top and its last pin at the bottom (a potentiometer's wiper
	// at (8, 10 + 6k) stays open); the return runs left of the source at x = -2.
	// `dx` shifts the whole loop to the right; the parts and wires are appended to `all` and `wires`.
	inline void addSeries(std::vector<PartAt>& all, std::vector<WireAt>& wires, PartAt source, int feedX, int returnX,
						  int returnY, std::vector<PartAt> parts, int dx = 0)
	{
		source.x += dx;
		all.push_back(source);
		wires.push_back({ dx + feedX, 8, dx + 6, 8 });
		for (std::size_t k = 0; k < parts.size(); ++k)
		{
			const int y = 10 + 6 * int(k);
			parts[k].x = dx + 6;
			parts[k].y = y;
			all.push_back(parts[k]);
			wires.push_back({ dx + 6, y + 2, dx + 6, y + 4 });
		}
		const int bottom = 12 + 6 * int(parts.size() - 1) + 2;
		wires.push_back({ dx + 6, bottom, dx - 2, bottom });
		wires.push_back({ dx - 2, bottom, dx - 2, returnY });
		wires.push_back({ dx - 2, returnY, dx + returnX, returnY });
	}

	inline Project series(const Project& library, const PartAt& source, int feedX, int returnX, int returnY,
						  std::vector<PartAt> parts, const QUuid& root = QUuid::createUuid())
	{
		std::vector<PartAt> all;
		std::vector<WireAt> wires;
		addSeries(all, wires, source, feedX, returnX, returnY, std::move(parts));
		return buildCircuit(library, all, wires, root);
	}

	// Mains 1~ X1 (grid1, 230 V) feeding `parts` in series.
	inline Project onMains(const Project& library, std::vector<PartAt> parts, std::map<QString, ParameterValue> mains = {})
	{
		return series(library, { "grid1", 0, 10, "X1", std::move(mains) }, 2, 2, 10, std::move(parts));
	}

	// DC supply G1 (24 V) feeding `parts` in series.
	inline Project onSupply(const Project& library, std::vector<PartAt> parts)
	{
		return series(library, { "supply", 0, 10, "G1" }, 0, 0, 12, std::move(parts));
	}

	// The passive golden: mains X1 with R1 (100 ohm), L1 (0.1 H, 1 ohm) and C1 tuned to 50 Hz in series, and a
	// potentiometer R2 (1 kohm, wiper at 25 %) on its own supply G1.
	inline Project passiveProject(const Project& library)
	{
		const double resonant = 1 / (std::pow(kTwoPi * 50, 2) * 0.1);
		std::vector<PartAt> parts;
		std::vector<WireAt> wires;
		addSeries(parts, wires, { "grid1", 0, 10, "X1" }, 2, 2, 10,
				  { { "resistor", 0, 0, "R1" }, { "inductor", 0, 0, "L1" }, { "capacitor", 0, 0, "C1", { { Keys::kCapacitance, resonant } } } });
		addSeries(parts, wires, { "supply", 0, 10, "G1" }, 0, 0, 12, { { "potentiometer", 0, 0, "R2" } }, 20);
		Project project = buildCircuit(library, parts, wires, kPassiveRoot);
		Definition* root = project.definition(kPassiveRoot);
		for (const Sheet& sheet : root->sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.definition == stableId("potentiometer"))
					root->instance(instance.id())->analogValues[Keys::kPosition] = 25;
		return project;
	}
}

class TST_impedance : public UnitTest::Test
{
	TEST_CLASS(TST_impedance)
public:
	TST_impedance()
		: Test("TST_impedance")
	{
		ADD_TEST(TST_impedance::rlSeries);
		ADD_TEST(TST_impedance::rcLowPass);
		ADD_TEST(TST_impedance::seriesResonance);
		ADD_TEST(TST_impedance::capacitorBlocksDc);
		ADD_TEST(TST_impedance::impedanceKeepsPattern);
		ADD_TEST(TST_impedance::rlSeriesParts);
		ADD_TEST(TST_impedance::inductorDcIsResistance);
		ADD_TEST(TST_impedance::capacitorPartBlocksDc);
		ADD_TEST(TST_impedance::resonanceAtSourceFrequency);
		ADD_TEST(TST_impedance::unbalancedStar);
		ADD_TEST(TST_impedance::mixedFrequenciesRefused);
		ADD_TEST(TST_impedance::motor3PowerFactor);
		ADD_TEST(TST_impedance::loadPowerFactor);
		ADD_TEST(TST_impedance::potentiometerAndRheostat);
		ADD_TEST(TST_impedance::passiveGolden);
	}

private:
	using Solver = CircuitSimulator::NetworkSolver;
	using Complex = Solver::Complex;
	static constexpr int ref = Solver::reference;

	// 230 V at 50 Hz on R = 10 ohm + j omega L (L = 50 mH): I = U / (R + j omega L), |I| and its angle to 1e-9.
	TEST_FUNCTION(rlSeries)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;

		const double omega = kTwoPi * 50;
		const Complex z(10, omega * 0.05);
		Solver net;
		const int line = net.addNode();
		const int middle = net.addNode();
		net.addVoltageSource(line, ref, 0, Complex(230, 0));
		const int resistor = net.addResistance(line, middle, 10);
		const int inductor = net.addImpedance(middle, ref, 0, Complex(0, omega * 0.05));
		const Solver::Result result = net.solve();
		TEST_ASSERT(result.singularElements.empty());
		const Complex expected = Complex(230, 0) / z;
		const Complex current = result.currents[std::size_t(inductor)].ac;
		TEST_COMPARE_F(std::abs(current), std::abs(expected), 1e-9 * std::abs(expected));
		TEST_COMPARE_F(std::arg(current), std::arg(expected), 1e-9 * std::abs(std::arg(expected)));
		TEST_ASSERT(std::arg(current) < 0);		// lagging
		TEST_ASSERT(relative(result.currents[std::size_t(resistor)].ac, expected, 1e-9));
		TEST_ASSERT(relative(result.nodes[std::size_t(middle)].ac, expected * Complex(0, omega * 0.05), 1e-9));
	}

	// 10 V on R = 1 kohm and C = 1 uF to the reference: Vout = U / (1 + j omega R C); at omega = 1 / (R C) it is
	// U / sqrt(2) at -45 degrees, at 10 omega about U / 10.
	TEST_FUNCTION(rcLowPass)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;

		const double r = 1000;
		const double c = 1e-6;
		for (double omega : { 1 / (r * c), 10 / (r * c), 0.1 / (r * c) })
		{
			Solver net;
			const int in = net.addNode();
			const int out = net.addNode();
			net.addVoltageSource(in, ref, 0, Complex(10, 0));
			net.addResistance(in, out, r);
			net.addImpedance(out, ref, kOpen, Complex(0, -1 / (omega * c)));
			const Complex vout = net.solve().nodes[std::size_t(out)].ac;
			TEST_ASSERT(relative(vout, Complex(10, 0) / Complex(1, omega * r * c), 1e-9));
		}
		Solver net;
		const int in = net.addNode();
		const int out = net.addNode();
		net.addVoltageSource(in, ref, 0, Complex(10, 0));
		net.addResistance(in, out, r);
		net.addImpedance(out, ref, kOpen, Complex(0, -r));
		const Complex vout = net.solve().nodes[std::size_t(out)].ac;
		TEST_COMPARE_F(std::abs(vout), 10 / std::sqrt(2.0), 1e-9);
		TEST_COMPARE_F(std::arg(vout) * 360 / kTwoPi, -45.0, 1e-9);
	}

	// R, L and C in series at f0 = 1 / (2 pi sqrt(L C)): the reactances cancel, I = U / R in phase; the voltage over
	// L is Q times U.
	TEST_FUNCTION(seriesResonance)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;

		const double r = 50;
		const double l = 0.2;
		const double c = 20e-6;
		const double omega = 1 / std::sqrt(l * c);
		Solver net;
		const int a = net.addNode();
		const int b = net.addNode();
		const int d = net.addNode();
		net.addVoltageSource(a, ref, 0, Complex(100, 0));
		const int resistor = net.addResistance(a, b, r);
		net.addImpedance(b, d, 0, Complex(0, omega * l));
		net.addImpedance(d, ref, kOpen, Complex(0, -1 / (omega * c)));
		const Solver::Result result = net.solve();
		TEST_ASSERT(relative(result.currents[std::size_t(resistor)].ac, Complex(100 / r, 0), 1e-9));
		const double q = omega * l / r;
		TEST_COMPARE_F(std::abs(result.nodes[std::size_t(b)].ac - result.nodes[std::size_t(d)].ac), q * 100, 1e-7 * q * 100);
	}

	// A capacitor (open in DC) between a 24 V DC source and a resistor: no DC current, the resistor's far side
	// floats to 0 (no singular matrix); with an AC part on the source the AC current flows.
	TEST_FUNCTION(capacitorBlocksDc)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;

		Solver net;
		const int a = net.addNode();
		const int b = net.addNode();
		net.addVoltageSource(a, ref, 24, Complex(10, 0));
		const int capacitor = net.addImpedance(a, b, kOpen, Complex(0, -100));
		net.addResistance(b, ref, 100);
		const Solver::Result result = net.solve();
		TEST_ASSERT(result.singularElements.empty());
		TEST_COMPARE_F(result.currents[std::size_t(capacitor)].dc, 0.0, 1e-12);
		TEST_COMPARE_F(result.nodes[std::size_t(b)].dc, 0.0, 1e-9);
		TEST_ASSERT(relative(result.currents[std::size_t(capacitor)].ac, Complex(10, 0) / Complex(100, -100), 1e-9));

		// Pure DC: the capacitor alone between source and reference is open, the node behind it floats.
		Solver dc;
		const int plus = dc.addNode();
		const int floating = dc.addNode();
		dc.addVoltageSource(plus, ref, 24);
		const int blocked = dc.addImpedance(plus, floating, kOpen, Complex(0, -100));
		const Solver::Result open = dc.solve();
		TEST_ASSERT(open.singularElements.empty());
		TEST_COMPARE_F(open.currents[std::size_t(blocked)].dc, 0.0, 1e-12);
	}

	// T-130 rule: an impedance that toggles between open and finite (in either pass) keeps the stamps, so the
	// pattern analysis is not repeated.
	TEST_FUNCTION(impedanceKeepsPattern)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;

		auto solveWith = [](Solver& net, int state)
		{
			net.clear();
			const int supply = net.addNode();
			const int load = net.addNode();
			net.addVoltageSource(supply, ref, 24, Complex(230, 0));
			if (state == 0)
				net.addImpedance(supply, load, kOpen, Complex(kOpen, 0));		// open in both passes
			else if (state == 1)
				net.addImpedance(supply, load, kOpen, Complex(0, -50));		// capacitor
			else
				net.addImpedance(supply, load, 5, Complex(5, 20));				// inductor
			net.addResistance(load, ref, 100);
			return net.solve().nodes[std::size_t(load)];
		};

		Solver net;
		solveWith(net, 2);
		const int analyses = net.patternAnalyses();
		TEST_ASSERT(analyses >= 1);
		for (int state : { 0, 1, 2, 1, 0, 2 })
		{
			const Solver::Value load = solveWith(net, state);
			TEST_COMPARE(net.patternAnalyses(), analyses);
			const Solver::Value expected = state == 0 ? Solver::Value{ 0, {} }
										 : state == 1 ? Solver::Value{ 0, Complex(230, 0) * 100.0 / Complex(100, -50) }
													  : Solver::Value{ 24 * 100 / 105.0, Complex(230, 0) * 100.0 / Complex(105, 20) };
			TEST_COMPARE_F(load.dc, expected.dc, 1e-9);
			TEST_ASSERT(std::abs(load.ac - expected.ac) < 1e-9 * std::max(1.0, std::abs(expected.ac)));
		}
	}

	// The library parts on the 1~ mains (230 V, 50 Hz): R1 100 ohm and L1 (0.1 H, 1 ohm) in series:
	// I = 230 / (101 + j 2 pi 50 0.1), magnitude and angle to 1e-9.
	TEST_FUNCTION(rlSeriesParts)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;
		using namespace IdealWireTestHelpers;

		const Project project = onMains(loadOrEmpty(kLibraryPath), { { "resistor", 0, 0, "R1" }, { "inductor", 0, 0, "L1" } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		TEST_COMPARE_F(model->frequency, 50.0, 0);
		Simulation simulation(model);
		simulation.advance(0.01);
		const Complex expected = Complex(230, 0) / Complex(101, kTwoPi * 50 * 0.1);
		const Complex current = pinCurrent(simulation, project, "L1.1").ac;
		TEST_COMPARE_F(std::abs(current), std::abs(expected), 1e-9 * std::abs(expected));
		TEST_COMPARE_F(std::arg(current), std::arg(expected), 1e-9 * std::abs(std::arg(expected)));
		TEST_ASSERT(relative(pinCurrent(simulation, project, "R1.1").ac, expected, 1e-9));
		TEST_COMPARE_F(pinCurrent(simulation, project, "L1.1").dc, 0.0, 0);

		// L is tunable: 0.2 H re-solves at the next step.
		simulation.post(TunableTestHelpers::parameterStimulus(project, "L1.1", Keys::kInductance, 0.2, simulation.time()));
		simulation.advance(0.01);
		TEST_ASSERT(relative(pinCurrent(simulation, project, "L1.1").ac, Complex(230, 0) / Complex(101, kTwoPi * 50 * 0.2), 1e-9));
	}

	// On DC the inductor is its winding resistance: 24 V over L1 (resistance 12 ohm) draws 2 A, whatever L.
	TEST_FUNCTION(inductorDcIsResistance)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;
		using namespace IdealWireTestHelpers;

		for (double henry : { 0.1, 5.0 })
		{
			const Project project = onSupply(loadOrEmpty(kLibraryPath),
				{ { "inductor", 0, 0, "L1", { { Keys::kResistance, 12.0 }, { Keys::kInductance, henry } } } });
			Simulation simulation(compiled(project));
			simulation.advance(0.01);
			const Solver::Value current = pinCurrent(simulation, project, "L1.1");
			TEST_COMPARE_F(current.dc, 2.0, 1e-9);
			TEST_ASSERT(current.ac == Complex());
		}
	}

	// On DC the capacitor blocks: the lamp behind it stays dark, nothing is singular.
	TEST_FUNCTION(capacitorPartBlocksDc)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;
		using namespace IdealWireTestHelpers;

		const Project project = onSupply(loadOrEmpty(kLibraryPath), { { "capacitor", 0, 0, "C1" }, { "lamp", 0, 0, "H1" } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		Simulation simulation(model);
		simulation.advance(0.01);
		TEST_COMPARE_F(magnitude(pinCurrent(simulation, project, "C1.1")), 0.0, 1e-9);
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		TEST_ASSERT(simulation.frame()->active.empty());
	}

	// R1, L1 and C1 tuned to 50 Hz in series on the mains: I = U / R (R = 100 + 1 ohm winding) in phase. At 60 Hz the
	// same circuit draws U / (R + j (omega L - 1 / (omega C))).
	TEST_FUNCTION(resonanceAtSourceFrequency)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;
		using namespace IdealWireTestHelpers;

		const double c = 1 / (std::pow(kTwoPi * 50, 2) * 0.1);
		for (double hz : { 50.0, 60.0 })
		{
			const Project project = onMains(loadOrEmpty(kLibraryPath),
				{ { "resistor", 0, 0, "R1" }, { "inductor", 0, 0, "L1" }, { "capacitor", 0, 0, "C1", { { Keys::kCapacitance, c } } } },
				{ { Keys::kFrequency, hz } });
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT(model != nullptr);
			TEST_COMPARE_F(model->frequency, hz, 0);
			Simulation simulation(model);
			simulation.advance(0.01);
			const double omega = kTwoPi * hz;
			const Complex expected = Complex(230, 0) / Complex(101, omega * 0.1 - 1 / (omega * c));
			TEST_ASSERT_M(relative(pinCurrent(simulation, project, "C1.1").ac, expected, 1e-9), std::to_string(hz));
			if (hz == 50)
				TEST_COMPARE_F(std::abs(pinCurrent(simulation, project, "R1.1").ac), 230 / 101.0, 1e-9);
		}
	}

	// Unbalanced star without neutral on the 3~ mains (400 V): R1 100 ohm on L1, R2 100 ohm on L2, C1 with
	// Xc = 100 ohm on L3. The star point shifts to Millman's (sum Vk / Zk) / (sum 1 / Zk); each line current is
	// (Vk - Vs) / Zk, and they sum to zero.
	TEST_FUNCTION(unbalancedStar)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;
		using namespace IdealWireTestHelpers;

		const double c = 1 / (kTwoPi * 50 * 100);
		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "grid3", 0, 10, "X1" }, { "resistor", 14, 20, "R1" }, { "resistor", 10, 20, "R2" }, { "capacitor", 6, 20, "C1", { { Keys::kCapacitance, c } } } },
			{ { 2, 6, 14, 6 }, { 14, 6, 14, 18 }, { 2, 8, 10, 8 }, { 10, 8, 10, 18 }, { 2, 10, 6, 10 }, { 6, 10, 6, 18 },
			  { 6, 22, 10, 22 }, { 10, 22, 14, 22 } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		Simulation simulation(model);
		simulation.advance(0.01);

		const double phase = 400 / std::sqrt(3.0);
		const Complex v[] = { std::polar(phase, 0.0), std::polar(phase, -kTwoPi / 3), std::polar(phase, kTwoPi / 3) };
		const Complex z[] = { Complex(100, 0), Complex(100, 0), Complex(0, -100) };
		Complex sum;
		Complex admittance;
		for (int k = 0; k < 3; ++k)
		{
			sum += v[k] / z[k];
			admittance += 1.0 / z[k];
		}
		const Complex star = sum / admittance;
		TEST_ASSERT(relative(potentialAt(simulation, project, "R1.2").ac, star, 1e-9));
		const char* pins[] = { "R1.1", "R2.1", "C1.1" };
		Complex total;
		for (int k = 0; k < 3; ++k)
		{
			const Complex current = pinCurrent(simulation, project, pins[k]).ac;
			TEST_ASSERT_M(relative(current, (v[k] - star) / z[k], 1e-9), std::string(pins[k]));
			total += current;
		}
		TEST_ASSERT(std::abs(total) < 1e-9);
		// The capacitor phase leads its voltage by 90 degrees.
		const Complex across = potentialAt(simulation, project, "C1.1").ac - star;
		TEST_COMPARE_F(std::arg(pinCurrent(simulation, project, "C1.1").ac / across), kTwoPi / 4, 1e-9);
	}

	// Two AC sources at 50 Hz and 60 Hz: compile.mixedFrequencies, located at both, and no model. Two at 60 Hz
	// compile with the frequency 60.
	TEST_FUNCTION(mixedFrequenciesRefused)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const auto twoMains = [&](double first, double second) {
			std::vector<PartAt> parts;
			std::vector<WireAt> wires;
			addSeries(parts, wires, { "grid1", 0, 10, "X1", { { Keys::kFrequency, first } } }, 2, 2, 10,
					  { { "lamp", 0, 0, "H1", { { Keys::kRatedVoltage, 230.0 } } } });
			addSeries(parts, wires, { "grid1", 0, 10, "X2", { { Keys::kFrequency, second } } }, 2, 2, 10,
					  { { "lamp", 0, 0, "H2", { { Keys::kRatedVoltage, 230.0 } } } }, 20);
			return buildCircuit(library, parts, wires);
		};
		const Project fiftySixty = twoMains(50, 60);
		const CompileResult mixed = compile(fiftySixty, fiftySixty.root);
		TEST_ASSERT(mixed.model == nullptr);
		int found = 0;
		for (const Diagnostic& diagnostic : mixed.diagnostics)
		{
			if (diagnostic.code != QLatin1String("compile.mixedFrequencies"))
				continue;
			++found;
			TEST_ASSERT(diagnostic.severity == Diagnostic::Severity::Error);
			TEST_ASSERT(diagnostic.arguments == QStringList({ "50", "60" }));
			TEST_COMPARE(int(diagnostic.locations.size()), 2);
		}
		TEST_COMPARE(found, 1);

		const Project same = twoMains(60, 60);
		const CompileResult sixty = compile(same, same.root);
		TEST_ASSERT(sixty.model != nullptr);
		TEST_COMPARE_F(sixty.model->frequency, 60.0, 0);
	}

	// Motor3 (2.2 A at 400 V, cos phi 0.85) at load 1 behind Q1: it draws In = 2.2 A, and the line current lags the
	// phase voltage at its terminal by phi = acos 0.85.
	TEST_FUNCTION(motor3PowerFactor)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;
		using namespace IdealWireTestHelpers;
		using namespace ProtectionTestHelpers;

		const Project project = mpsCircuit(loadOrEmpty(kLibraryPath), 2.2);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		Simulation simulation(model, 0.5);
		click(simulation, project, "Q1.tripped", 0.5);
		TEST_ASSERT(flag(simulation, project, "Q1.closed"));
		TEST_COMPARE_F(number(simulation, project, "M1.current"), 2.2, 1e-9);
		for (const char* pin : { "M1.U", "M1.V", "M1.W" })
		{
			const Complex current = pinCurrent(simulation, project, pin).ac;
			TEST_COMPARE_F(std::abs(current), 2.2, 1e-9);
			TEST_COMPARE_F(std::arg(current / potentialAt(simulation, project, pin).ac), -std::acos(0.85), 1e-9);
		}
	}

	// The 1~ motor (Load, 60 W) rated 230 V on the mains: |I| = P / U, lagging by acos cosPhi; cosPhi 1 (the lamp's
	// default) keeps it in phase.
	TEST_FUNCTION(loadPowerFactor)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;
		using namespace IdealWireTestHelpers;

		for (double cosPhi : { 0.8, 0.5, 1.0 })
		{
			const Project project = onMains(loadOrEmpty(kLibraryPath),
				{ { "motor1", 0, 0, "M1", { { Keys::kRatedVoltage, 230.0 }, { Keys::kCosPhi, cosPhi } } } });
			Simulation simulation(compiled(project));
			simulation.advance(0.01);
			const Complex current = pinCurrent(simulation, project, "M1.U1").ac;
			TEST_COMPARE_F(std::abs(current), 60 / 230.0, 1e-9);
			TEST_COMPARE_F(std::arg(current), -std::acos(cosPhi), 1e-9);
		}
	}

	// Potentiometer R2 (1 kohm) across the 24 V supply, the wiper open: the wiper sits at 24 V x (1 - position).
	// Rheostat R3 (100 ohm at 100 %) alone on the supply: I = 24 V / (position x 100 ohm).
	TEST_FUNCTION(potentiometerAndRheostat)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;
		using namespace IdealWireTestHelpers;
		using namespace TunableTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		Project pot = onSupply(library, { { "potentiometer", 0, 0, "R2" } });
		pot.definition(pot.root)->instance(partOf(pot, "R2.position").back())->analogValues[Keys::kPosition] = 25;
		const std::shared_ptr<const RuntimeModel> model = compiled(pot);
		TEST_ASSERT(model != nullptr);
		Simulation simulation(model);
		simulation.advance(0.01);
		TEST_COMPARE_F(number(simulation, pot, "R2.position"), 25.0, 0);
		const auto wiper = [&] { return potentialAt(simulation, pot, "R2.2").dc - potentialAt(simulation, pot, "R2.3").dc; };
		TEST_COMPARE_F(wiper(), 18.0, 1e-9);
		const auto move = [&](Stimulus::Kind kind, double amount) {
			Stimulus stimulus;
			stimulus.time = simulation.time();
			stimulus.target = partOf(pot, "R2.position");
			stimulus.action = Keys::kPosition;
			stimulus.kind = kind;
			stimulus.amount = amount;
			simulation.post(stimulus);
			simulation.advance(0.01);
		};
		move(Stimulus::Kind::SetAnalog, 80);
		TEST_COMPARE_F(wiper(), 24 * 0.2, 1e-9);
		move(Stimulus::Kind::Adjust, -5);	// 5 steps of 1 %
		TEST_COMPARE_F(wiper(), 24 * 0.25, 1e-9);
		move(Stimulus::Kind::SetAnalog, 0);	// the wiper at pin 1: 1-2 is the floor resistance
		TEST_COMPARE_F(wiper(), 24 * 1000 / (1000 + kFloor), 1e-9);
		TEST_COMPARE_F(pinCurrent(simulation, pot, "R2.1").dc, 24 / (1000 + kFloor), 1e-12);

		Project rheostat = onSupply(library, { { "rheostat", 0, 0, "R3" } });
		rheostat.definition(rheostat.root)->instance(partOf(rheostat, "R3.position").back())->analogValues[Keys::kPosition] = 50;
		Simulation run(compiled(rheostat));
		run.advance(0.01);
		TEST_COMPARE_F(pinCurrent(run, rheostat, "R3.1").dc, 24 / 50.0, 1e-9);
		TEST_COMPARE(int(model->components[std::size_t(model->component(partOf(pot, "R2.position")))].pins.size()), 3);
	}

	// The passive golden (series RLC at resonance on the mains, a potentiometer on a supply) round-trips byte for
	// byte; read back it simulates: I = 230 V / 101 ohm, the wiper at 18 V.
	TEST_FUNCTION(passiveGolden)
	{
		TEST_START;
		using namespace ImpedanceTestHelpers;
		using namespace IdealWireTestHelpers;

		const Project project = passiveProject(loadOrEmpty(kLibraryPath));
		const QByteArray written = FileTestHelpers::withCurrentVersion(writeProject(project));
		QFile golden(passiveGoldenPath());
		TEST_ASSERT(golden.open(QIODevice::ReadOnly));
		const QByteArray expected = FileTestHelpers::withCurrentVersion(golden.readAll());	// I-055: "writtenBy" ignored
		TEST_ASSERT_M(written == expected, FileTestHelpers::firstDifference(written, expected));

		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, read, error), LibraryTestHelpers::describe(error));
		TEST_ASSERT(writeProject(read) == expected);
		const std::shared_ptr<const RuntimeModel> model = compiled(read);
		TEST_ASSERT(model != nullptr);
		Simulation simulation(model);
		simulation.advance(0.01);
		TEST_ASSERT(relative(pinCurrent(simulation, read, "R1.1").ac, Complex(230 / 101.0, 0), 1e-9));
		TEST_COMPARE_F(potentialAt(simulation, read, "R2.2").dc - potentialAt(simulation, read, "R2.3").dc, 18.0, 1e-9);
	}
};

TEST_INSTANTIATE(TST_impedance);
