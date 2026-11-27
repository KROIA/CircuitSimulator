// @file TST_bridges.h
// @brief The electrical <-> logic bridges (T-200, D-065 Q1/Q8) from the logic library: the digital input's thresholds and
// hysteresis at 4.9, 5.1, 14.9 and 15.1 V and its input current at 24 V (7.3 mA within 1 %); a digital output driving a
// 24 V contactor coil (the coil is on exactly one step after the logic input rose, its armature after the pull-in delay);
// the digital output's overload switch-off after 10 ms with runtime.outputOverload until the logic input returns to 0;
// the relay output's contact and a bound aux contact following with the delays; the analog input's and output's scaling
// and clamping; the chain button -> DI -> NOT -> DO -> lamp with a latency of one step; snapshots inside the delays.
// No sleeps, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_idealWires.h"
#include "tests/TST_logicLibrary.h"
#include "tests/TST_snapshots.h"
#include "tests/TST_supply.h"
#include <cmath>

namespace BridgeTestHelpers
{
	using namespace CircuitSimulator;
	using LibraryTestHelpers::buildCircuit;
	using SnapshotTestHelpers::bothLibraries;

	inline void step(Simulation& simulation)
	{
		LogicEngineTestHelpers::stepOnce(simulation);
	}

	inline std::string valueOf(const Simulation& simulation, const Project& project, const char* notation)
	{
		return LogicEngineTestHelpers::valueText(*simulation.frame(), project, notation);
	}

	inline bool flag(const Simulation& simulation, const Project& project, const char* notation)
	{
		return SimulationTestHelpers::flag(simulation, project, notation);
	}

	inline double number(const Simulation& simulation, const Project& project, const char* notation)
	{
		return SimulationTestHelpers::number(simulation, project, notation);
	}

	inline bool active(const Simulation& simulation, const char* code, QStringList* arguments = nullptr)
	{
		return SupplyTestHelpers::active(*simulation.frame(), code, arguments);
	}

	// A tunable parameter of the part at `pin` (any pin notation of it) set to `amount` at the next step.
	inline void tune(Simulation& simulation, const Project& project, const char* pin, const QString& key, double amount)
	{
		Stimulus stimulus;
		stimulus.time = simulation.time();
		stimulus.target = SimulationTestHelpers::partOf(project, pin);
		stimulus.action = key;
		stimulus.kind = Stimulus::Kind::SetParameter;
		stimulus.amount = amount;
		simulation.post(stimulus);
	}

	// A click on a logic switch: its output toggles in the next step.
	inline void toggle(Simulation& simulation, const Project& project, const char* pin)
	{
		SimulationTestHelpers::post(simulation, project, pin, Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
	}

	// A click on a logic switch at `time` (for a run with posted stimuli).
	inline Stimulus toggledAt(const Project& project, const char* pin, double time)
	{
		Stimulus stimulus;
		stimulus.time = time;
		stimulus.target = SimulationTestHelpers::partOf(project, pin);
		stimulus.action = Keys::kSwitchManual;
		stimulus.kind = Stimulus::Kind::ToggleInput;
		return stimulus;
	}

	// The DC supply G1 (`volts`) on a digital input K1 (I, M) whose OUT lights the indicator P1.
	inline Project inputCircuit(double volts)
	{
		return buildCircuit(bothLibraries(),
			{ { "supply", 0, 10, "G1", { { Keys::kVoltage, volts } } }, { "logic_di", 10, 11, "K1" }, { "logic_indicator", 16, 11, "P1" } },
			{ { 0, 8, 10, 8 }, { 0, 12, 0, 14 }, { 0, 14, 10, 14 }, { 13, 11, 14, 11 } });
	}

	// The logic switch S1 on a digital output K3 fed by the 24 V supply G1, its output Q driving `load` (a part with pins
	// at (0, -2) and (0, 2): the coil Q1, or the resistor R1 with `parameters`) to M.
	inline Project outputCircuit(const char* load, const QString& tag, const std::map<QString, ParameterValue>& parameters = {})
	{
		return buildCircuit(bothLibraries(),
			{ { "supply", 0, 10, "G1" }, { "logic_switch", 2, 11, "S1" }, { "logic_do", 10, 11, "K3" }, { load, 9, 18, tag, parameters } },
			{ { 0, 8, 9, 8 }, { 5, 11, 7, 11 }, { 9, 14, 9, 16 }, { 0, 12, 0, 20 }, { 0, 20, 9, 20 }, { 9, 20, 11, 20 }, { 11, 14, 11, 20 } });
	}
}

class TST_bridges : public UnitTest::Test
{
	TEST_CLASS(TST_bridges)
public:
	TST_bridges()
		: Test("TST_bridges")
	{
		ADD_TEST(TST_bridges::libraryParts);
		ADD_TEST(TST_bridges::digitalInputThresholds);
		ADD_TEST(TST_bridges::digitalInputCurrent);
		ADD_TEST(TST_bridges::digitalOutputDrivesCoil);
		ADD_TEST(TST_bridges::digitalOutputOverload);
		ADD_TEST(TST_bridges::relayOutputDelays);
		ADD_TEST(TST_bridges::analogInputScaling);
		ADD_TEST(TST_bridges::analogOutputScaling);
		ADD_TEST(TST_bridges::chainLatency);
		ADD_TEST(TST_bridges::snapshotsInsideDelays);
	}

private:
	// The five bridge parts: behaviour Bridge with their kind, tag letter K, category logic.io, the electrical pins first
	// and the logic pin last (the behaviour reads them in this order), the relay output driving its device with `on`.
	TEST_FUNCTION(libraryParts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = LogicLibraryTestHelpers::logicLibrary();
		struct Expected
		{
			const char* type;
			QString kind;
			QStringList pins;	// in declared order
			QString signalType;	// of the logic pin
		};
		const Expected parts[] = { { "logic_di", Keys::kDi, { "I", "M", "OUT" }, Keys::kBit },
								   { "logic_do", Keys::kDo, { "L+", "Q", "M", "IN" }, Keys::kBit },
								   { "logic_relay", Keys::kRelay, { "11", "14", "IN" }, Keys::kBit },
								   { "logic_ai", Keys::kAi, { "U", "M", "OUT" }, Keys::kReal },
								   { "logic_ao", Keys::kAo, { "U", "M", "IN" }, Keys::kReal } };
		for (const Expected& expected : parts)
		{
			const Definition* part = library.definition(stableId(expected.type));
			TEST_ASSERT_M(part != nullptr, expected.type);
			if (!part)
				continue;
			TEST_ASSERT_M(part->behaviour == Keys::kBridge && part->tagLetter == "K" && part->category == "logic.io", expected.type);
			const ParameterDecl* kind = part->parameter(Keys::kKind);
			TEST_ASSERT_M(kind && kind->defaultValue == ParameterValue(expected.kind), expected.type);
			QStringList names;
			for (const PinDecl& pin : part->pins())
				names.append(pin.name);
			TEST_COMPARE(names, expected.pins);
			const std::vector<PinDecl>& pins = part->pins();
			for (std::size_t k = 0; k < pins.size(); ++k)
			{
				const bool last = k + 1 == pins.size();
				TEST_ASSERT_M(pins[k].domain == (last ? Keys::kLogic : Keys::kElectrical), expected.type);
				if (last)
				{
					TEST_ASSERT_M(pins[k].signalType == expected.signalType, expected.type);
				}
			}
			TEST_COMPARE(part->drives, expected.kind == Keys::kRelay ? Keys::kOn : QString());
		}
		// The defaults of the plan (C7, D-065 Q8).
		const auto defaultOf = [&library](const char* type, const QString& key) {
			const Definition* part = library.definition(stableId(type));
			const ParameterDecl* parameter = part ? part->parameter(key) : nullptr;
			const double* value = parameter ? std::get_if<double>(&parameter->defaultValue) : nullptr;
			return value ? *value : std::nan("");
		};
		TEST_COMPARE(defaultOf("logic_di", Keys::kHighThreshold), 15.0);
		TEST_COMPARE(defaultOf("logic_di", Keys::kLowThreshold), 5.0);
		TEST_COMPARE(defaultOf("logic_di", Keys::kResistance), 3300.0);
		TEST_COMPARE(defaultOf("logic_do", Keys::kRatedCurrent), 0.5);
		TEST_COMPARE(defaultOf("logic_relay", Keys::kPullInDelay), 0.01);
		TEST_COMPARE(defaultOf("logic_relay", Keys::kDropOutDelay), 0.005);
		TEST_COMPARE(defaultOf("logic_ai", Keys::kResistance), 100000.0);
		for (const char* type : { "logic_ai", "logic_ao" })
		{
			TEST_COMPARE(defaultOf(type, Keys::kScaleMin), 0.0);
			TEST_COMPARE(defaultOf(type, Keys::kScaleMax), 10.0);
		}
	}

	// The digital input: 1 from 15 V, 0 at 5 V and below, holding in between (hysteresis), in the step the voltage changes;
	// a negative voltage reads 0. The indicator follows.
	TEST_FUNCTION(digitalInputThresholds)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BridgeTestHelpers;

		const Project project = inputCircuit(0.0);
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("0"));
		const std::pair<double, const char*> sequence[] = { { 14.9, "0" }, { 15.1, "1" }, { 14.9, "1" }, { 5.1, "1" }, { 4.9, "0" },
															{ 5.1, "0" },  { 14.9, "0" }, { 15.1, "1" }, { 24.0, "1" }, { -24.0, "0" } };
		for (const auto& [volts, want] : sequence)
		{
			tune(simulation, project, "G1.L+", Keys::kVoltage, volts);
			step(simulation);
			TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, project, "K1.I", "K1.M"), std::abs(volts), 1e-6);
			TEST_ASSERT_M(valueOf(simulation, project, "K1.OUT") == want, std::to_string(volts) + " V: " + valueOf(simulation, project, "K1.OUT"));
			TEST_ASSERT_M(flag(simulation, project, "P1.on") == (std::string(want) == "1"), std::to_string(volts) + " V: indicator");
			TEST_ASSERT_M(flag(simulation, project, "K1.on") == (std::string(want) == "1"), std::to_string(volts) + " V: signal on");
		}
	}

	// At 24 V the input draws 24 V / 3.3 kOhm = 7.27 mA: 7.3 mA within 1 %.
	TEST_FUNCTION(digitalInputCurrent)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BridgeTestHelpers;

		const Project project = inputCircuit(24.0);
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		const double amps = std::abs(number(simulation, project, "K1.I.i"));
		TEST_ASSERT_M(std::abs(amps - 7.3e-3) <= 0.01 * 7.3e-3, std::to_string(amps));
		TEST_COMPARE_F(std::abs(number(simulation, project, "G1.L+.i")), amps, 1e-9);	// the supply delivers it
		TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("1"));
	}

	// The digital output drives a 24 V contactor coil (pull-in delay 15 ms): the logic input rises in step s; the output
	// conducts and the coil is on in step s + 1, exactly one step later (one-step rule); its armature (output) follows
	// after the pull-in delay. Back to 0: off one step later.
	TEST_FUNCTION(digitalOutputDrivesCoil)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BridgeTestHelpers;

		const Project project = outputCircuit("coil", QStringLiteral("Q1"));
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		for (int k = 0; k < 3; ++k)
			step(simulation);
		TEST_ASSERT(!flag(simulation, project, "K3.on") && !flag(simulation, project, "Q1.on"));

		toggle(simulation, project, "S1.OUT");
		step(simulation);	// step s: the logic input rises
		TEST_COMPARE(valueOf(simulation, project, "K3.IN"), std::string("1"));
		TEST_ASSERT(!flag(simulation, project, "K3.on") && !flag(simulation, project, "Q1.on"));
		TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, project, "Q1.A1", "Q1.A2"), 0.0, 1e-6);
		step(simulation);	// s + 1
		TEST_ASSERT(flag(simulation, project, "K3.on"));
		TEST_ASSERT(flag(simulation, project, "Q1.on"));
		TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, project, "Q1.A1", "Q1.A2"), 24.0, 1e-6);
		// The armature after the coil's pull-in delay (15 ms = 15 steps of 1 ms).
		int steps = 0;
		while (!flag(simulation, project, "Q1.output") && steps < 100)
		{
			step(simulation);
			++steps;
		}
		TEST_COMPARE(steps, 15);

		toggle(simulation, project, "S1.OUT");
		step(simulation);
		TEST_ASSERT(flag(simulation, project, "K3.on") && flag(simulation, project, "Q1.on"));
		step(simulation);
		TEST_ASSERT(!flag(simulation, project, "K3.on") && !flag(simulation, project, "Q1.on"));
		TEST_ASSERT(!active(simulation, "runtime.outputOverload"));
	}

	// 2.4 A from the digital output (10 ohm on 24 V, rated 0.5 A): it conducts for 10 ms (ten steps), then switches off with
	// runtime.outputOverload (2.40 A, 0.5 A), stays off while the logic input stays 1, and the condition clears when the
	// input returns to 0; set again, it conducts again.
	TEST_FUNCTION(digitalOutputOverload)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BridgeTestHelpers;

		const Project project = outputCircuit("resistor", QStringLiteral("R1"), { { Keys::kResistance, 10.0 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		toggle(simulation, project, "S1.OUT");
		step(simulation);	// step s: the logic input rises
		for (int k = 1; k <= 10; ++k)
		{
			step(simulation);
			TEST_COMPARE_F(std::abs(number(simulation, project, "R1.1.i")), 2.4, 1e-6);
			TEST_ASSERT_M(active(simulation, "runtime.outputOverload") == (k == 10), std::to_string(k));
		}
		QStringList arguments;
		TEST_ASSERT(active(simulation, "runtime.outputOverload", &arguments));
		TEST_COMPARE(arguments, QStringList({ "2.40", "0.5" }));
		TEST_COMPARE(SimulationTestHelpers::count(*simulation.frame(), LogEntry::Kind::Raised, "runtime.outputOverload"), 1);
		TEST_ASSERT(!flag(simulation, project, "K3.on"));
		for (int k = 0; k < 20; ++k)
		{
			step(simulation);
			TEST_COMPARE_F(std::abs(number(simulation, project, "R1.1.i")), 0.0, 1e-6);
		}
		TEST_ASSERT(active(simulation, "runtime.outputOverload"));
		TEST_COMPARE(SimulationTestHelpers::count(*simulation.frame(), LogEntry::Kind::Raised, "runtime.outputOverload"), 1);

		toggle(simulation, project, "S1.OUT");	// back to 0: cleared in the step the output sees it
		step(simulation);
		TEST_ASSERT(active(simulation, "runtime.outputOverload"));
		step(simulation);
		TEST_ASSERT(!active(simulation, "runtime.outputOverload"));
		toggle(simulation, project, "S1.OUT");
		step(simulation);
		step(simulation);
		TEST_ASSERT(flag(simulation, project, "K3.on"));
		TEST_COMPARE_F(std::abs(number(simulation, project, "R1.1.i")), 2.4, 1e-6);
	}

	// The relay output: the logic input rises in step s; the contact 11-14 closes in step s + 1 + 10 (pull-in 10 ms) and
	// lights H2 in that step; the aux contact bound to its device follows one step later (H3). Falling in step f: the
	// contact opens in f + 1 + 5 (drop-out 5 ms), the aux contact one step later.
	TEST_FUNCTION(relayOutputDelays)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BridgeTestHelpers;

		const Project project = SnapshotTestHelpers::bridgeCircuit();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		for (int k = 0; k < 3; ++k)
			step(simulation);
		TEST_ASSERT(!flag(simulation, project, "K4.on") && !flag(simulation, project, "H2.on") && !flag(simulation, project, "H3.on"));

		// The step (after the change) in which `notation` first is `on`, counting from 1; 0 when not within 30 steps.
		const auto stepsUntil = [&](const char* notation, bool on) {
			for (int k = 1; k <= 30; ++k)
			{
				step(simulation);
				if (flag(simulation, project, notation) == on)
					return k;
			}
			return 0;
		};
		toggle(simulation, project, "S2.OUT");
		step(simulation);	// step s: the logic input rises
		TEST_COMPARE(valueOf(simulation, project, "K4.IN"), std::string("1"));
		TEST_COMPARE(stepsUntil("K4.on", true), 11);
		TEST_ASSERT(flag(simulation, project, "H2.on"));	// the contact conducts in the step it closes
		TEST_ASSERT(!flag(simulation, project, "H3.on"));
		step(simulation);
		TEST_ASSERT(flag(simulation, project, "H3.on"));	// the bound aux contact one step later

		toggle(simulation, project, "S2.OUT");
		step(simulation);	// step f: the logic input falls
		TEST_COMPARE(stepsUntil("K4.on", false), 6);
		TEST_ASSERT(!flag(simulation, project, "H2.on"));
		TEST_ASSERT(flag(simulation, project, "H3.on"));
		step(simulation);
		TEST_ASSERT(!flag(simulation, project, "H3.on"));

		// A pulse shorter than the pull-in delay does not close the contact.
		toggle(simulation, project, "S2.OUT");
		for (int k = 0; k < 5; ++k)
			step(simulation);
		toggle(simulation, project, "S2.OUT");
		for (int k = 0; k < 20; ++k)
		{
			step(simulation);
			TEST_ASSERT(!flag(simulation, project, "K4.on"));
		}
	}

	// The analog input maps 0..10 V to scaleMin..scaleMax and clamps outside: 0..100 at 0, 5, 10, 12 and -3 V; 4..20 at
	// 2.5 V; its input resistance is 100 kOhm.
	TEST_FUNCTION(analogInputScaling)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BridgeTestHelpers;

		const Project project = buildCircuit(bothLibraries(),
			{ { "supply", 0, 10, "G1", { { Keys::kVoltage, 0.0 } } }, { "logic_ai", 10, 11, "K1", { { Keys::kScaleMax, 100.0 } } },
			  { "logic_ai", 20, 11, "K2", { { Keys::kScaleMin, 4.0 }, { Keys::kScaleMax, 20.0 } } } },
			{ { 0, 8, 10, 8 }, { 10, 8, 20, 8 }, { 0, 12, 0, 14 }, { 0, 14, 10, 14 }, { 10, 14, 20, 14 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		TEST_COMPARE_F(number(simulation, project, "K1.OUT"), 0.0, 1e-9);
		TEST_COMPARE_F(number(simulation, project, "K2.OUT"), 4.0, 1e-9);
		const std::pair<double, double> sequence[] = { { 5.0, 50.0 }, { 10.0, 100.0 }, { 12.0, 100.0 }, { -3.0, 0.0 }, { 2.5, 25.0 } };
		for (const auto& [volts, want] : sequence)
		{
			tune(simulation, project, "G1.L+", Keys::kVoltage, volts);
			step(simulation);	// read in the step the voltage changes
			TEST_ASSERT_M(std::abs(number(simulation, project, "K1.OUT") - want) < 1e-9,
						  std::to_string(volts) + " V: " + std::to_string(number(simulation, project, "K1.OUT")));
		}
		TEST_COMPARE_F(number(simulation, project, "K2.OUT"), 8.0, 1e-9);	// 4 + 2.5 / 10 x 16
		TEST_COMPARE_F(std::abs(number(simulation, project, "K1.U.i")), 2.5 / 100e3, 1e-12);
	}

	// The analog output maps its input back to 0..10 V, clamped, one step after the logic set it: 0..10 (default) with 4 ->
	// 4 V; 0..100 with 25 -> 2.5 V, 150 -> 10 V, -10 -> 0 V. An analog input on its terminals reads it back.
	TEST_FUNCTION(analogOutputScaling)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BridgeTestHelpers;

		{
			const Project project = SnapshotTestHelpers::bridgeCircuit();
			const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
			TEST_ASSERT(model != nullptr);
			if (!model)
				return;
			Simulation simulation(model);
			step(simulation);
			step(simulation);
			TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, project, "K5.U", "K5.M"), 4.0, 1e-6);
			TEST_COMPARE_F(number(simulation, project, "K6.OUT"), 4.0, 1e-6);
		}

		const Project project = buildCircuit(bothLibraries(),
			{ { "logic_const_real", 2, 10, "C1", { { Keys::kValue, 25.0 } } }, { "logic_ao", 10, 10, "K1", { { Keys::kScaleMax, 100.0 } } },
			  { "resistor", 20, 10, "R1", { { Keys::kResistance, 1000.0 } } } },
			{ { 5, 10, 7, 10 }, { 10, 7, 10, 6 }, { 10, 6, 20, 6 }, { 20, 6, 20, 8 }, { 10, 13, 10, 14 }, { 10, 14, 20, 14 }, { 20, 14, 20, 12 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		step(simulation);
		TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, project, "R1.1", "R1.2"), 2.5, 1e-6);
		const std::pair<double, double> sequence[] = { { 150.0, 10.0 }, { -10.0, 0.0 }, { 60.0, 6.0 } };
		double before = 2.5;
		for (const auto& [value, want] : sequence)
		{
			tune(simulation, project, "C1.OUT", Keys::kValue, value);
			step(simulation);	// the logic takes the value; the output still has the old voltage
			TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, project, "R1.1", "R1.2"), before, 1e-6);
			step(simulation);
			TEST_ASSERT_M(std::abs(IdealWireTestHelpers::across(simulation, project, "R1.1", "R1.2") - want) < 1e-6, std::to_string(value));
			before = want;
		}
		TEST_COMPARE_F(std::abs(number(simulation, project, "R1.1.i")), 6.0 / 1000, 1e-9);
	}

	// Button S1 -> digital input K1 -> NOT K2 -> digital output K3 -> lamp H1. The pushbutton's contact follows its device
	// command one step after the press (as every driven contact); in the step c the contact closes, K1 reads 24 V and K1
	// and K2 settle; H1 goes off in step c + 1. Released: the contact opens in step o, H1 lights in o + 1. A latency of one
	// step from the electrical input to the electrical output.
	TEST_FUNCTION(chainLatency)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BridgeTestHelpers;

		const Project project = SnapshotTestHelpers::bridgeCircuit();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		for (int k = 0; k < 3; ++k)
			step(simulation);
		TEST_ASSERT(flag(simulation, project, "H1.on"));	// NOT of an open input: the output is on

		// Steps until K1 reads `want` at its terminals (the contact moved), at most 3.
		const auto untilInput = [&](bool closed) {
			for (int k = 1; k <= 3; ++k)
			{
				step(simulation);
				if ((IdealWireTestHelpers::across(simulation, project, "K1.I", "K1.M") > 12.0) == closed)
					return k;
			}
			return 0;
		};
		SimulationTestHelpers::post(simulation, project, "S1.switchManual", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		TEST_ASSERT(untilInput(true) > 0);	// step c
		TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("1"));
		TEST_COMPARE(valueOf(simulation, project, "K2.OUT"), std::string("0"));
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		step(simulation);	// c + 1
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		TEST_ASSERT(!flag(simulation, project, "K3.on"));

		SimulationTestHelpers::post(simulation, project, "S1.switchManual", Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
		TEST_ASSERT(untilInput(false) > 0);	// step o
		TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("0"));
		TEST_COMPARE(valueOf(simulation, project, "K2.OUT"), std::string("1"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		step(simulation);	// o + 1
		TEST_ASSERT(flag(simulation, project, "H1.on"));
	}

	// Snapshots inside the relay output's pull-in delay and inside the digital output's overload count: the restored run
	// repeats bit for bit.
	TEST_FUNCTION(snapshotsInsideDelays)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BridgeTestHelpers;

		{
			const Project project = SnapshotTestHelpers::bridgeCircuit();
			const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
			TEST_ASSERT(model != nullptr);
			if (model)
			{
				std::vector<Stimulus> stimuli;
				stimuli.push_back(toggledAt(project, "S2.OUT", 0.010));
				stimuli.push_back(RunnerTestHelpers::timed(project, "S1.switchManual", true, 0.012));
				stimuli.push_back(RunnerTestHelpers::timed(project, "S1.switchManual", false, 0.030));
				const std::string failure = SnapshotTestHelpers::repeatAfterRestore(model, stimuli, 0.015, 0.060);
				TEST_ASSERT_M(failure.empty(), failure);
			}
		}
		const Project project = outputCircuit("resistor", QStringLiteral("R1"), { { Keys::kResistance, 10.0 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		std::vector<Stimulus> stimuli;
		stimuli.push_back(toggledAt(project, "S1.OUT", 0.005));
		std::shared_ptr<const Frame> last;
		const std::string failure = SnapshotTestHelpers::repeatAfterRestore(model, stimuli, 0.010, 0.040, &last);
		TEST_ASSERT_M(failure.empty(), failure);
		TEST_ASSERT(last && SupplyTestHelpers::active(*last, "runtime.outputOverload"));
	}
};

TEST_INSTANTIATE(TST_bridges);
