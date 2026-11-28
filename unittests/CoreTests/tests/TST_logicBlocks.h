// @file TST_logicBlocks.h
// @brief The IEC 61131-3 function blocks of the logic library (T-199, D-065 Q1/Q5): the 32 parts (behaviour, kind, pins
// and their types, the tunable preset); TON, TOF and TP timing in whole steps (Q and ET in the step in which ET reaches
// PT) and TP not retriggerable; a PT changed while a timer runs; CTU and CTD counting edges, not levels, with R and LD;
// SR against RS with both inputs at 1; R_TRIG and F_TRIG one step wide; compare and arithmetic on int and real, the int
// wrap, DIV by zero giving X and runtime.logicDivisionByZero once per occurrence; the conversions with REAL_TO_INT
// rounding half away from zero; snapshots inside running timers and counters; a golden timing table of the three timers.
// No sleeps, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_bridges.h"
#include "tests/TST_logicLibrary.h"
#include "tests/TST_snapshots.h"
#include <cmath>
#include <limits>

namespace LogicBlockTestHelpers
{
	using namespace CircuitSimulator;
	using LibraryTestHelpers::buildCircuit;
	using LibraryTestHelpers::PartAt;
	using LibraryTestHelpers::WireAt;

	constexpr const char* kDivisionByZero = "runtime.logicDivisionByZero";

	// The logic switch S1 on the first input of the block K1 (`type`, `parameters`). A block with one input and two outputs
	// (a timer) has its input on row -1, one with one input and one output (edge, conversion) on row 0.
	inline Project oneInput(const char* type, const std::map<QString, ParameterValue>& parameters = {}, int row = -1)
	{
		return buildCircuit(LogicLibraryTestHelpers::logicLibrary(), { { "logic_switch", 0, 0, "S1" }, { type, 10, -row, "K1", parameters } },
							{ { 3, 0, 7, 0 } });
	}

	// `first` (tag S1 or C1) on IN1 and `second` (S2 or C2) on IN2 of the block K1 (`type`, `parameters`) at (10, 1); the
	// drivers are logic switches or constants (`firstValue`, `secondValue` as their values).
	inline Project twoInputs(const char* type, const char* first, const char* second, const std::map<QString, ParameterValue>& parameters = {},
							 double firstValue = 0, double secondValue = 0)
	{
		const bool constants = QString::fromLatin1(first).startsWith(QStringLiteral("logic_const"));
		const QString tag1 = constants ? QStringLiteral("C1") : QStringLiteral("S1");
		const QString tag2 = constants ? QStringLiteral("C2") : QStringLiteral("S2");
		std::map<QString, ParameterValue> value1;
		std::map<QString, ParameterValue> value2;
		if (constants)
		{
			value1[Keys::kValue] = firstValue;
			value2[Keys::kValue] = secondValue;
		}
		return buildCircuit(LogicLibraryTestHelpers::logicLibrary(),
							{ { first, 0, 0, tag1, value1 }, { second, 0, 6, tag2, value2 }, { type, 10, 1, "K1", parameters } },
							{ { 3, 0, 7, 0 }, { 3, 6, 5, 6 }, { 5, 6, 5, 2 }, { 5, 2, 7, 2 } });
	}

	// The three timers with PT `preset`: S1 -> TON K1, S2 -> TOF K2, S3 -> TP K3 (the switches clicked together).
	inline Project threeTimers(double preset)
	{
		const std::map<QString, ParameterValue> pt = { { Keys::kPreset, preset } };
		return buildCircuit(LogicLibraryTestHelpers::logicLibrary(),
							{ { "logic_switch", 0, 0, "S1" },
							  { "logic_ton", 10, 1, "K1", pt },
							  { "logic_switch", 0, 10, "S2" },
							  { "logic_tof", 10, 11, "K2", pt },
							  { "logic_switch", 0, 20, "S3" },
							  { "logic_tp", 10, 21, "K3", pt } },
							{ { 3, 0, 7, 0 }, { 3, 10, 7, 10 }, { 3, 20, 7, 20 } });
	}

	inline std::shared_ptr<const RuntimeModel> compiled(const Project& project)
	{
		return SimulationTestHelpers::compiled(project);
	}

	inline std::string valueOf(const Simulation& simulation, const Project& project, const char* notation)
	{
		return BridgeTestHelpers::valueOf(simulation, project, notation);
	}

	inline bool high(const Simulation& simulation, const Project& project, const char* notation)
	{
		return valueOf(simulation, project, notation) == "1";
	}

	inline double number(const Simulation& simulation, const Project& project, const char* notation)
	{
		return BridgeTestHelpers::number(simulation, project, notation);
	}

	// ET in whole ms.
	inline long elapsedMs(const Simulation& simulation, const Project& project, const char* notation)
	{
		return std::lround(number(simulation, project, notation) * 1000.0);
	}

	inline void step(Simulation& simulation)
	{
		BridgeTestHelpers::step(simulation);
	}

	inline void toggle(Simulation& simulation, const Project& project, const char* pin)
	{
		BridgeTestHelpers::toggle(simulation, project, pin);
	}

	inline void tune(Simulation& simulation, const Project& project, const char* pin, const QString& key, double amount)
	{
		BridgeTestHelpers::tune(simulation, project, pin, key, amount);
	}

	inline int divisions(const Simulation& simulation)
	{
		return SimulationTestHelpers::count(*simulation.frame(), LogEntry::Kind::Event, kDivisionByZero);
	}

	// The arguments of the last runtime.logicDivisionByZero.
	inline QStringList lastDivision(const Simulation& simulation)
	{
		QStringList arguments;
		for (const LogEntry& entry : simulation.frame()->log)
			if (entry.kind == LogEntry::Kind::Event && entry.diagnostic.code == QLatin1String(kDivisionByZero))
				arguments = entry.diagnostic.arguments;
		return arguments;
	}
}

class TST_logicBlocks : public UnitTest::Test
{
	TEST_CLASS(TST_logicBlocks)
public:
	TST_logicBlocks()
		: Test("TST_logicBlocks")
	{
		ADD_TEST(TST_logicBlocks::libraryParts);
		ADD_TEST(TST_logicBlocks::onDelayTiming);
		ADD_TEST(TST_logicBlocks::offDelayTiming);
		ADD_TEST(TST_logicBlocks::pulseTiming);
		ADD_TEST(TST_logicBlocks::presetChangedWhileRunning);
		ADD_TEST(TST_logicBlocks::upCounter);
		ADD_TEST(TST_logicBlocks::downCounter);
		ADD_TEST(TST_logicBlocks::flipFlops);
		ADD_TEST(TST_logicBlocks::edges);
		ADD_TEST(TST_logicBlocks::compareInt);
		ADD_TEST(TST_logicBlocks::compareReal);
		ADD_TEST(TST_logicBlocks::arithmeticInt);
		ADD_TEST(TST_logicBlocks::arithmeticReal);
		ADD_TEST(TST_logicBlocks::divisionByZero);
		ADD_TEST(TST_logicBlocks::conversions);
		ADD_TEST(TST_logicBlocks::snapshotsInsideTimers);
		ADD_TEST(TST_logicBlocks::goldenTimingTable);
	}

private:
	// The 32 blocks: behaviour and kind, tag letter K, category logic.blocks, the pins in declared order (inputs, then the
	// outputs the behaviour declares) with their signal types, the preset of the timers (5 s) and counters (5) tunable.
	TEST_FUNCTION(libraryParts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = LogicLibraryTestHelpers::logicLibrary();
		struct Expected
		{
			std::string type;
			QString behaviour;
			QString kind;
			QStringList pins;	// name:type in declared order
		};
		std::vector<Expected> parts;
		const QStringList timer = { "IN:bit", "Q:bit", "ET:real" };
		parts.push_back({ "logic_ton", Keys::kTimer, Keys::kTon, timer });
		parts.push_back({ "logic_tof", Keys::kTimer, Keys::kTof, timer });
		parts.push_back({ "logic_tp", Keys::kTimer, Keys::kTp, timer });
		parts.push_back({ "logic_ctu", Keys::kCounter, Keys::kCtu, { "CU:bit", "R:bit", "Q:bit", "CV:int" } });
		parts.push_back({ "logic_ctd", Keys::kCounter, Keys::kCtd, { "CD:bit", "LD:bit", "Q:bit", "CV:int" } });
		parts.push_back({ "logic_sr", Keys::kFlipFlop, Keys::kSr, { "S1:bit", "R:bit", "Q1:bit" } });
		parts.push_back({ "logic_rs", Keys::kFlipFlop, Keys::kRs, { "S:bit", "R1:bit", "Q1:bit" } });
		parts.push_back({ "logic_r_trig", Keys::kEdge, Keys::kRising, { "CLK:bit", "Q:bit" } });
		parts.push_back({ "logic_f_trig", Keys::kEdge, Keys::kFalling, { "CLK:bit", "Q:bit" } });
		for (const char* type : { "int", "real" })
		{
			const QString t = QString::fromLatin1(type);
			for (const QString& kind : { Keys::kGt, Keys::kGe, Keys::kEq, Keys::kNe, Keys::kLe, Keys::kLt })
				parts.push_back({ "logic_" + kind.toStdString() + "_" + type, Keys::kCompare, kind, { "IN1:" + t, "IN2:" + t, "OUT:bit" } });
			for (const QString& kind : { Keys::kAdd, Keys::kSub, Keys::kMul, Keys::kDiv })
				parts.push_back({ "logic_" + kind.toStdString() + "_" + type, Keys::kArithmetic, kind, { "IN1:" + t, "IN2:" + t, "OUT:" + t } });
		}
		parts.push_back({ "logic_bool_to_int", Keys::kConvert, Keys::kBoolToInt, { "IN:bit", "OUT:int" } });
		parts.push_back({ "logic_int_to_real", Keys::kConvert, Keys::kIntToReal, { "IN:int", "OUT:real" } });
		parts.push_back({ "logic_real_to_int", Keys::kConvert, Keys::kRealToInt, { "IN:real", "OUT:int" } });
		TEST_COMPARE(parts.size(), std::size_t(32));

		for (const Expected& expected : parts)
		{
			const Definition* part = library.definition(stableId(expected.type.c_str()));
			TEST_ASSERT_M(part != nullptr, expected.type);
			if (!part)
				continue;
			TEST_ASSERT_M(part->behaviour == expected.behaviour && part->tagLetter == "K" && part->category == "logic.blocks", expected.type);
			const ParameterDecl* kind = part->parameter(Keys::kKind);
			TEST_ASSERT_M(kind && kind->defaultValue == ParameterValue(expected.kind), expected.type);
			QStringList pins;
			for (const PinDecl& pin : part->pins())
			{
				TEST_ASSERT_M(pin.domain == Keys::kLogic, expected.type);
				pins.append(pin.name + ":" + pin.signalType);
			}
			TEST_ASSERT_M(pins == expected.pins, expected.type + ": " + pins.join(' ').toStdString());
			const ParameterDecl* preset = part->parameter(Keys::kPreset);
			const bool presetted = expected.behaviour == Keys::kTimer || expected.behaviour == Keys::kCounter;
			TEST_ASSERT_M((preset != nullptr) == presetted, expected.type);
			if (preset)
			{
				TEST_ASSERT_M(preset->tunable && preset->defaultValue == ParameterValue(5.0), expected.type);
			}
			const bool real = QString::fromStdString(expected.type).endsWith(QStringLiteral("_real"));
			const ParameterDecl* dataType = part->parameter(Keys::kDataType);
			const bool typed = expected.behaviour == Keys::kCompare || expected.behaviour == Keys::kArithmetic;
			TEST_ASSERT_M((dataType != nullptr) == typed, expected.type);
			if (dataType)
			{
				TEST_ASSERT_M(dataType->defaultValue == ParameterValue(real ? Keys::kReal : Keys::kInt), expected.type);
			}
			// The tolerance only on the real EQ and NE.
			const bool tolerant = expected.behaviour == Keys::kCompare && real && (expected.kind == Keys::kEq || expected.kind == Keys::kNe);
			TEST_ASSERT_M((part->parameter(Keys::kTolerance) != nullptr) == tolerant, expected.type);
		}
	}

	// TON with PT 5 ms: IN rises in step r; Q is 0 and ET counts 0..4 ms in r..r+4, Q rises and ET reads PT in r+5 (the
	// step in which ET reaches PT), both hold while IN is 1; IN falling resets Q and ET in that step. A pulse shorter than
	// PT gives no Q.
	TEST_FUNCTION(onDelayTiming)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		const Project project = oneInput("logic_ton", { { Keys::kPreset, 0.005 } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		TEST_ASSERT(!high(simulation, project, "K1.Q"));
		TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 0L);
		toggle(simulation, project, "S1.OUT");
		for (long k = 0; k <= 7; ++k)
		{
			step(simulation);
			TEST_ASSERT_M(high(simulation, project, "K1.Q") == (k >= 5), "step " + std::to_string(k));
			TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), std::min(k, 5L));
		}
		toggle(simulation, project, "S1.OUT");
		step(simulation);
		TEST_ASSERT(!high(simulation, project, "K1.Q"));
		TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 0L);
		// A pulse of 4 steps: no Q, ET back to 0.
		toggle(simulation, project, "S1.OUT");
		for (int k = 0; k < 4; ++k)
			step(simulation);
		TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 3L);
		toggle(simulation, project, "S1.OUT");
		for (int k = 0; k < 4; ++k)
		{
			step(simulation);
			TEST_ASSERT(!high(simulation, project, "K1.Q"));
			TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 0L);
		}
	}

	// TOF with PT 5 ms: Q follows a rising IN in the same step (ET 0); IN falls in step f: Q stays 1 and ET counts 0..4 ms
	// in f..f+4, Q falls and ET reads PT in f+5 and stays there until IN rises again (ET 0). Q is 0 at the start.
	TEST_FUNCTION(offDelayTiming)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		const Project project = oneInput("logic_tof", { { Keys::kPreset, 0.005 } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		TEST_ASSERT(!high(simulation, project, "K1.Q"));
		toggle(simulation, project, "S1.OUT");
		step(simulation);
		TEST_ASSERT(high(simulation, project, "K1.Q"));
		TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 0L);
		step(simulation);
		toggle(simulation, project, "S1.OUT");
		for (long k = 0; k <= 7; ++k)
		{
			step(simulation);
			TEST_ASSERT_M(high(simulation, project, "K1.Q") == (k < 5), "step " + std::to_string(k));
			TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), std::min(k, 5L));
		}
		toggle(simulation, project, "S1.OUT");
		step(simulation);
		TEST_ASSERT(high(simulation, project, "K1.Q"));
		TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 0L);
	}

	// TP with PT 5 ms: a rising IN in step p starts a pulse, Q is 1 in p..p+4 and 0 in p+5, ET counts 0..4 ms and reads PT
	// in p+5, staying there while IN is 1 and 0 once IN is 0. Not retriggerable: IN falling and rising again inside the
	// pulse neither stops nor lengthens it, and an IN still 1 after the pulse starts no new one.
	TEST_FUNCTION(pulseTiming)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		const Project project = oneInput("logic_tp", { { Keys::kPreset, 0.005 } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		TEST_ASSERT(!high(simulation, project, "K1.Q"));
		toggle(simulation, project, "S1.OUT");
		for (long k = 0; k <= 7; ++k)
		{
			step(simulation);
			TEST_ASSERT_M(high(simulation, project, "K1.Q") == (k < 5), "step " + std::to_string(k));
			TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), std::min(k, 5L));
		}
		toggle(simulation, project, "S1.OUT");
		step(simulation);
		TEST_ASSERT(!high(simulation, project, "K1.Q"));
		TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 0L);

		// Retrigger: IN rises (p), falls in p+1, rises again in p+2: the pulse still ends in p+5.
		toggle(simulation, project, "S1.OUT");
		std::string q;
		for (int k = 0; k <= 7; ++k)
		{
			if (k == 1 || k == 2)
				toggle(simulation, project, "S1.OUT");
			step(simulation);
			q += high(simulation, project, "K1.Q") ? '1' : '0';
		}
		TEST_COMPARE(q, std::string("11111000"));
		TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 5L);	// IN still 1
	}

	// A PT changed while the timer runs acts at once: TON (PT 10 ms) at ET 3 ms lowered to 2 ms is done in the next step
	// (Q 1, ET 2 ms); a done TON keeps Q when PT is raised again. Raised while running, it counts on to the new PT. A TP's
	// pulse lengthened while it runs ends at the new PT.
	TEST_FUNCTION(presetChangedWhileRunning)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		{
			const Project project = oneInput("logic_ton", { { Keys::kPreset, 0.010 } });
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT(model != nullptr);
			if (!model)
				return;
			Simulation simulation(model);
			step(simulation);
			toggle(simulation, project, "S1.OUT");
			for (int k = 0; k <= 3; ++k)
				step(simulation);
			TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 3L);
			TEST_ASSERT(!high(simulation, project, "K1.Q"));
			tune(simulation, project, "K1.Q", Keys::kPreset, 0.002);
			step(simulation);
			TEST_ASSERT(high(simulation, project, "K1.Q"));
			TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 2L);
			tune(simulation, project, "K1.Q", Keys::kPreset, 0.020);
			step(simulation);
			step(simulation);
			TEST_ASSERT(high(simulation, project, "K1.Q"));	// done: latched until IN falls
			TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 2L);

			// Restart with PT 5 ms, raised to 8 ms at ET 2 ms: Q rises 8 steps after the start.
			toggle(simulation, project, "S1.OUT");
			tune(simulation, project, "K1.Q", Keys::kPreset, 0.005);
			step(simulation);
			TEST_ASSERT(!high(simulation, project, "K1.Q"));
			toggle(simulation, project, "S1.OUT");
			std::string q;
			for (int k = 0; k <= 9; ++k)
			{
				if (k == 3)
					tune(simulation, project, "K1.Q", Keys::kPreset, 0.008);
				step(simulation);
				q += high(simulation, project, "K1.Q") ? '1' : '0';
			}
			TEST_COMPARE(q, std::string("0000000011"));
			TEST_COMPARE(elapsedMs(simulation, project, "K1.ET"), 8L);
		}
		{
			const Project project = oneInput("logic_tp", { { Keys::kPreset, 0.004 } });
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT(model != nullptr);
			if (!model)
				return;
			Simulation simulation(model);
			step(simulation);
			toggle(simulation, project, "S1.OUT");
			std::string q;
			for (int k = 0; k <= 7; ++k)
			{
				if (k == 2)
					tune(simulation, project, "K1.Q", Keys::kPreset, 0.006);
				step(simulation);
				q += high(simulation, project, "K1.Q") ? '1' : '0';
			}
			TEST_COMPARE(q, std::string("11111100"));
		}
	}

	// CTU (PV 3): CV counts rising edges of CU, not levels (CU held at 1 adds nothing); Q from CV = PV; R = 1 sets CV to 0
	// and dominates CU edges. CV and Q change in the step of the edge.
	TEST_FUNCTION(upCounter)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		const Project project = twoInputs("logic_ctu", "logic_switch", "logic_switch", { { Keys::kPreset, 3.0 } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		TEST_COMPARE(number(simulation, project, "K1.CV"), 0.0);
		TEST_ASSERT(!high(simulation, project, "K1.Q"));
		for (int edge = 1; edge <= 4; ++edge)
		{
			toggle(simulation, project, "S1.OUT");
			step(simulation);
			TEST_COMPARE(number(simulation, project, "K1.CV"), double(edge));
			TEST_ASSERT_M(high(simulation, project, "K1.Q") == (edge >= 3), std::to_string(edge));
			step(simulation);
			step(simulation);	// CU held at 1: no count
			TEST_COMPARE(number(simulation, project, "K1.CV"), double(edge));
			toggle(simulation, project, "S1.OUT");
			step(simulation);	// falling: no count
			TEST_COMPARE(number(simulation, project, "K1.CV"), double(edge));
		}
		toggle(simulation, project, "S2.OUT");	// R
		step(simulation);
		TEST_COMPARE(number(simulation, project, "K1.CV"), 0.0);
		TEST_ASSERT(!high(simulation, project, "K1.Q"));
		toggle(simulation, project, "S1.OUT");	// an edge while R is 1
		step(simulation);
		TEST_COMPARE(number(simulation, project, "K1.CV"), 0.0);
		toggle(simulation, project, "S1.OUT");
		toggle(simulation, project, "S2.OUT");
		step(simulation);
		toggle(simulation, project, "S1.OUT");
		step(simulation);
		TEST_COMPARE(number(simulation, project, "K1.CV"), 1.0);
	}

	// CTD (PV 3): CV 0 and Q 1 at the start; LD = 1 loads CV = PV (Q 0); rising CD edges count down to 0 (Q 1) and below.
	TEST_FUNCTION(downCounter)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		const Project project = twoInputs("logic_ctd", "logic_switch", "logic_switch", { { Keys::kPreset, 3.0 } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		TEST_COMPARE(number(simulation, project, "K1.CV"), 0.0);
		TEST_ASSERT(high(simulation, project, "K1.Q"));
		toggle(simulation, project, "S2.OUT");	// LD
		step(simulation);
		TEST_COMPARE(number(simulation, project, "K1.CV"), 3.0);
		TEST_ASSERT(!high(simulation, project, "K1.Q"));
		toggle(simulation, project, "S1.OUT");	// an edge while LD is 1: loads again
		step(simulation);
		TEST_COMPARE(number(simulation, project, "K1.CV"), 3.0);
		toggle(simulation, project, "S1.OUT");
		toggle(simulation, project, "S2.OUT");
		step(simulation);
		for (int edge = 1; edge <= 4; ++edge)
		{
			toggle(simulation, project, "S1.OUT");
			step(simulation);
			step(simulation);	// held: no count
			TEST_COMPARE(number(simulation, project, "K1.CV"), double(3 - edge));
			TEST_ASSERT_M(high(simulation, project, "K1.Q") == (edge >= 3), std::to_string(edge));
			toggle(simulation, project, "S1.OUT");
			step(simulation);
		}
		// PV changed (tunable, rounded half away from zero) and loaded.
		tune(simulation, project, "K1.Q", Keys::kPreset, 6.5);
		toggle(simulation, project, "S2.OUT");
		step(simulation);
		TEST_COMPARE(number(simulation, project, "K1.CV"), 7.0);
	}

	// SR (set dominant) and RS (reset dominant): S sets Q1, R resets it, both 0 holds; both at 1: SR 1, RS 0.
	TEST_FUNCTION(flipFlops)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		for (const char* type : { "logic_sr", "logic_rs" })
		{
			const bool setDominant = std::string(type) == "logic_sr";
			const Project project = twoInputs(type, "logic_switch", "logic_switch");
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, type);
			if (!model)
				continue;
			Simulation simulation(model);
			std::string q;
			const auto record = [&] {
				step(simulation);
				q += high(simulation, project, "K1.Q1") ? '1' : '0';
			};
			record();								// 0 0: initial 0
			toggle(simulation, project, "S1.OUT");	// S
			record();
			toggle(simulation, project, "S1.OUT");
			record();								// hold 1
			toggle(simulation, project, "S2.OUT");	// R
			record();
			toggle(simulation, project, "S1.OUT");	// both
			record();
			toggle(simulation, project, "S2.OUT");	// S only
			record();
			toggle(simulation, project, "S2.OUT");	// both again
			record();
			toggle(simulation, project, "S1.OUT");	// R only
			record();
			toggle(simulation, project, "S2.OUT");	// none: hold
			record();
			TEST_COMPARE(q, std::string(setDominant ? "011011100" : "011001000"));
		}
	}

	// R_TRIG: Q is 1 for exactly the step in which CLK rises; F_TRIG for the step in which it falls (not at the start).
	TEST_FUNCTION(edges)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		for (const char* type : { "logic_r_trig", "logic_f_trig" })
		{
			const bool rising = std::string(type) == "logic_r_trig";
			const Project project = oneInput(type, {}, 0);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, type);
			if (!model)
				continue;
			Simulation simulation(model);
			std::string q;
			for (int k = 0; k < 10; ++k)
			{
				if (k == 2 || k == 5 || k == 6 || k == 7)
					toggle(simulation, project, "S1.OUT");
				step(simulation);
				q += high(simulation, project, "K1.Q") ? '1' : '0';
			}
			// CLK: 0 0 1 1 1 0 1 0 0 0
			TEST_COMPARE(q, std::string(rising ? "0010001000" : "0000010100"));
		}
	}

	// The six comparisons on int: every kind for IN1 below, equal to and above IN2; an X input gives X.
	TEST_FUNCTION(compareInt)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		const std::pair<const char*, const char*> kinds[] = { { "gt", "001" }, { "ge", "011" }, { "eq", "010" },
															  { "ne", "101" }, { "le", "110" }, { "lt", "100" } };
		for (const auto& [kind, want] : kinds)
		{
			const std::string type = std::string("logic_") + kind + "_int";
			const Project project = twoInputs(type.c_str(), "logic_const_int", "logic_const_int", {}, 0, 5);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, type);
			if (!model)
				continue;
			Simulation simulation(model);
			std::string out;
			for (double first : { 4.0, 5.0, 6.0 })
			{
				tune(simulation, project, "C1.OUT", Keys::kValue, first);
				step(simulation);
				out += valueOf(simulation, project, "K1.OUT");
			}
			TEST_ASSERT_M(out == want, type + ": " + out);
			tune(simulation, project, "C1.OUT", Keys::kValue, std::numeric_limits<double>::infinity());	// int constant: X
			step(simulation);
			TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("X"));
		}
	}

	// The six comparisons on real; EQ and NE with the absolute tolerance (1e-6 by default, editable), the others exact.
	TEST_FUNCTION(compareReal)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		const std::pair<const char*, const char*> kinds[] = { { "gt", "0011" }, { "ge", "0111" }, { "eq", "0110" },
															  { "ne", "1001" }, { "le", "1100" }, { "lt", "1000" } };
		for (const auto& [kind, want] : kinds)
		{
			const std::string type = std::string("logic_") + kind + "_real";
			const Project project = twoInputs(type.c_str(), "logic_const_real", "logic_const_real", {}, 0, 0.3);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, type);
			if (!model)
				continue;
			Simulation simulation(model);
			std::string out;
			// below; equal; 1e-7 above (within the tolerance for EQ/NE, above for the others); above.
			for (double first : { 0.25, 0.3, 0.3000001, 0.31 })
			{
				tune(simulation, project, "C1.OUT", Keys::kValue, first);
				step(simulation);
				out += valueOf(simulation, project, "K1.OUT");
			}
			// GT/GE/LE/LT exact: 0.3000001 > 0.3.
			TEST_ASSERT_M(out == want, type + ": " + out);
		}
		// The tolerance set to 0: EQ exact.
		const Project project = twoInputs("logic_eq_real", "logic_const_real", "logic_const_real", { { Keys::kTolerance, 0.0 } }, 0.3000001, 0.3);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("0"));
	}

	// ADD, SUB, MUL, DIV on int (32 bit): exact, wrapping like a DINT on overflow, DIV truncating toward zero.
	TEST_FUNCTION(arithmeticInt)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		constexpr double kMax = 2147483647.0;
		constexpr double kMin = -2147483648.0;
		struct Row
		{
			const char* kind;
			double a;
			double b;
			double want;
		};
		const Row rows[] = { { "add", 7, -12, -5 },	  { "add", kMax, 1, kMin },		  { "sub", 7, 12, -5 },	   { "sub", kMin, 1, kMax },
							 { "mul", -6, 7, -42 },	  { "mul", 65536, 65536, 0 },	  { "mul", 65536, 32768, kMin },
							 { "div", 7, 2, 3 },	  { "div", -7, 2, -3 },			  { "div", kMin, -1, kMin } };
		for (const Row& row : rows)
		{
			const std::string type = std::string("logic_") + row.kind + "_int";
			const Project project = twoInputs(type.c_str(), "logic_const_int", "logic_const_int", {}, row.a, row.b);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, type);
			if (!model)
				continue;
			Simulation simulation(model);
			step(simulation);
			TEST_ASSERT_M(number(simulation, project, "K1.OUT") == row.want,
						  type + " " + std::to_string(row.a) + " " + std::to_string(row.b) + ": " + valueOf(simulation, project, "K1.OUT"));
		}
		// An X input gives X.
		const Project project = twoInputs("logic_add_int", "logic_const_int", "logic_const_int", {}, 1, 2);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		step(simulation);
		TEST_COMPARE(number(simulation, project, "K1.OUT"), 3.0);
		tune(simulation, project, "C2.OUT", Keys::kValue, -std::numeric_limits<double>::infinity());
		step(simulation);
		TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("X"));
	}

	// ADD, SUB, MUL, DIV on real; a result that is not finite (overflow) gives X.
	TEST_FUNCTION(arithmeticReal)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		struct Row
		{
			const char* kind;
			double a;
			double b;
			double want;	// NaN: X
		};
		const double x = std::nan("");
		const Row rows[] = { { "add", 0.5, 0.25, 0.75 }, { "sub", 0.5, 0.75, -0.25 }, { "mul", -1.5, 4, -6 },
							 { "div", 1, 8, 0.125 },	 { "div", -3, 0.5, -6 },	  { "mul", 1e300, 1e10, x },
							 { "add", 1.7e308, 1.7e308, x } };
		for (const Row& row : rows)
		{
			const std::string type = std::string("logic_") + row.kind + "_real";
			const Project project = twoInputs(type.c_str(), "logic_const_real", "logic_const_real", {}, row.a, row.b);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, type);
			if (!model)
				continue;
			Simulation simulation(model);
			step(simulation);
			const std::string label = type + " " + std::to_string(row.a) + " " + std::to_string(row.b) + ": " + valueOf(simulation, project, "K1.OUT");
			if (std::isnan(row.want))
			{
				TEST_ASSERT_M(valueOf(simulation, project, "K1.OUT") == "X", label);
			}
			else
			{
				TEST_ASSERT_M(std::abs(number(simulation, project, "K1.OUT") - row.want) < 1e-12, label);
			}
		}
	}

	// DIV by zero (int and real): OUT is X while the divisor is 0 and runtime.logicDivisionByZero (warning, the dividend
	// as its argument) is reported once per occurrence: once when the divisor becomes 0, not again while it stays 0 or the
	// dividend changes, again after a divisor that is not 0.
	TEST_FUNCTION(divisionByZero)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		for (const char* type : { "int", "real" })
		{
			const bool real = std::string(type) == "real";
			const std::string part = std::string("logic_div_") + type;
			const std::string constant = std::string("logic_const_") + type;
			const Project project = twoInputs(part.c_str(), constant.c_str(), constant.c_str(), {}, 7, 0);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, part);
			if (!model)
				continue;
			Simulation simulation(model);
			step(simulation);
			TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("X"));
			TEST_COMPARE(divisions(simulation), 1);
			TEST_COMPARE(lastDivision(simulation), QStringList({ "7" }));
			for (int k = 0; k < 5; ++k)
				step(simulation);
			tune(simulation, project, "C1.OUT", Keys::kValue, real ? -2.5 : -9);
			step(simulation);
			TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("X"));
			TEST_COMPARE(divisions(simulation), 1);
			tune(simulation, project, "C2.OUT", Keys::kValue, 2);
			step(simulation);
			TEST_COMPARE(number(simulation, project, "K1.OUT"), real ? -1.25 : -4.0);
			TEST_COMPARE(divisions(simulation), 1);
			tune(simulation, project, "C2.OUT", Keys::kValue, 0);
			step(simulation);
			TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("X"));
			TEST_COMPARE(divisions(simulation), 2);
			TEST_COMPARE(lastDivision(simulation), QStringList({ real ? "-2.5" : "-9" }));
			// The severity: a warning.
			bool warning = false;
			for (const LogEntry& entry : simulation.frame()->log)
				if (entry.diagnostic.code == QLatin1String(kDivisionByZero))
					warning = entry.diagnostic.severity == Diagnostic::Severity::Warning;
			TEST_ASSERT(warning);
		}
	}

	// BOOL_TO_INT 0/1; INT_TO_REAL exact; REAL_TO_INT rounding half away from zero (2.5 -> 3, -2.5 -> -3, 2.4 -> 2), X out of
	// the int range or not finite.
	TEST_FUNCTION(conversions)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		{
			const Project project = oneInput("logic_bool_to_int", {}, 0);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT(model != nullptr);
			if (!model)
				return;
			Simulation simulation(model);
			step(simulation);
			TEST_COMPARE(number(simulation, project, "K1.OUT"), 0.0);
			toggle(simulation, project, "S1.OUT");
			step(simulation);
			TEST_COMPARE(number(simulation, project, "K1.OUT"), 1.0);
		}
		const auto converted = [](const char* type, const char* constant, double value) {
			const Project project = buildCircuit(LogicLibraryTestHelpers::logicLibrary(),
												 { { constant, 0, 0, "C1", { { Keys::kValue, value } } }, { type, 10, 0, "K1" } }, { { 3, 0, 7, 0 } });
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			if (!model)
				return std::string("no model");
			Simulation simulation(model);
			step(simulation);
			return valueOf(simulation, project, "K1.OUT");
		};
		TEST_COMPARE(converted("logic_int_to_real", "logic_const_int", -123456), std::to_string(-123456.0));
		TEST_COMPARE(converted("logic_int_to_real", "logic_const_int", 2147483647), std::to_string(2147483647.0));
		const std::pair<double, std::string> rounding[] = { { 2.5, std::to_string(3.0) },	{ -2.5, std::to_string(-3.0) },
															{ 2.4, std::to_string(2.0) },	{ -2.6, std::to_string(-3.0) },
															{ 0.49, std::to_string(0.0) },	{ 2147483647.4, std::to_string(2147483647.0) },
															{ 2147483648.0, "X" },			{ -2147483649.0, "X" },
															{ std::numeric_limits<double>::infinity(), "X" } };
		for (const auto& [value, want] : rounding)
			TEST_ASSERT_M(converted("logic_real_to_int", "logic_const_real", value) == want, std::to_string(value));
	}

	// A restore inside a running TON, TOF and TP, inside a counter's counting and a flip-flop's state repeats the run: the
	// elapsed times, the last input of the edge detection and the counts are part of the snapshot. Also the round-trip
	// circuit of TST_snapshots (every block behaviour, a DIV by zero) with every action clicked.
	TEST_FUNCTION(snapshotsInsideTimers)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		{
			const Project project = threeTimers(0.010);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT(model != nullptr);
			if (model)
			{
				std::vector<Stimulus> stimuli;
				for (const char* pin : { "S1.OUT", "S2.OUT", "S3.OUT" })
				{
					stimuli.push_back(BridgeTestHelpers::toggledAt(project, pin, 0.002));
					stimuli.push_back(BridgeTestHelpers::toggledAt(project, pin, 0.008));
				}
				std::shared_ptr<const Frame> last;
				// The snapshot at 5 ms: TON and TP running, at 11 ms: TOF and TP running.
				for (const double at : { 0.005, 0.011 })
				{
					const std::string failure = SnapshotTestHelpers::repeatAfterRestore(model, stimuli, at, 0.030, &last);
					TEST_ASSERT_M(failure.empty(), failure);
				}
			}
		}
		{
			const Project project = twoInputs("logic_ctu", "logic_switch", "logic_switch", { { Keys::kPreset, 2.0 } });
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT(model != nullptr);
			if (model)
			{
				std::vector<Stimulus> stimuli;
				for (const double at : { 0.002, 0.004, 0.006, 0.008, 0.010, 0.012 })
					stimuli.push_back(BridgeTestHelpers::toggledAt(project, "S1.OUT", at));
				std::shared_ptr<const Frame> last;
				const std::string failure = SnapshotTestHelpers::repeatAfterRestore(model, stimuli, 0.007, 0.020, &last);
				TEST_ASSERT_M(failure.empty(), failure);
			}
		}
		const Project project = SnapshotTestHelpers::roundTripCircuits().at("logicBlocks")();
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		std::vector<Stimulus> stimuli;
		const double end = SnapshotTestHelpers::clickEverything(*model, stimuli) + 0.5;
		std::shared_ptr<const Frame> last;
		const std::string failure = SnapshotTestHelpers::repeatAfterRestore(model, stimuli, end / 2, end, &last);
		TEST_ASSERT_M(failure.empty(), failure);
		TEST_ASSERT(last && SimulationTestHelpers::count(*last, LogEntry::Kind::Event, kDivisionByZero) == 1);
	}

	// The golden timing table: TON, TOF and TP with PT 3 ms on the same input pattern, Q and ET (ms) per step.
	TEST_FUNCTION(goldenTimingTable)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicBlockTestHelpers;

		const Project project = threeTimers(0.003);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		const std::string pattern = "0111110010110000";
		std::string in, tonQ, tonEt, tofQ, tofEt, tpQ, tpEt;
		char last = '0';
		for (const char level : pattern)
		{
			if (level != last)
				for (const char* pin : { "S1.OUT", "S2.OUT", "S3.OUT" })
					toggle(simulation, project, pin);
			last = level;
			step(simulation);
			in += valueOf(simulation, project, "S1.OUT");
			tonQ += valueOf(simulation, project, "K1.Q");
			tonEt += std::to_string(elapsedMs(simulation, project, "K1.ET"));
			tofQ += valueOf(simulation, project, "K2.Q");
			tofEt += std::to_string(elapsedMs(simulation, project, "K2.ET"));
			tpQ += valueOf(simulation, project, "K3.Q");
			tpEt += std::to_string(elapsedMs(simulation, project, "K3.ET"));
		}
		const std::string table = "IN     " + in + "\nTON Q  " + tonQ + "\nTON ET " + tonEt + "\nTOF Q  " + tofQ + "\nTOF ET " + tofEt + "\nTP Q   " + tpQ
								  + "\nTP ET  " + tpEt + "\n";
		const std::string golden = "IN     0111110010110000\n"
								   "TON Q  0000110000000000\n"
								   "TON ET 0012330000010000\n"
								   "TOF Q  0111111111111110\n"
								   "TOF ET 0000000100000123\n"
								   "TP Q   0111000011100000\n"
								   "TP ET  0012330001230000\n";
		TEST_COMPARE(table, golden);
	}
};

TEST_INSTANTIATE(TST_logicBlocks);
