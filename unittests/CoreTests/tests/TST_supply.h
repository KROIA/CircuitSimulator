// @file TST_supply.h
// @brief The behavioural power supply (T-179, D-060 Q10): off without input, on from 0.85 x the rated input voltage and
// off below 0.75 x, with a linked contact signalling DC OK; 24 V at 4 A; 6 A limits to the rated current with
// runtime.supplyOverload until the load is back; the input current is P_out / efficiency / 230 V within 1 %; with an
// MCB in front a short on the output is limited by the supply and does not trip the MCB, a short on the input side
// trips it; the limit holds in the step a short appears, so a B6 MCB on the output side does not trip either and the
// output current never exceeds the rated current (I-046); the overload message follows the load; the library part;
// the supply golden round-trips and simulates.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_idealWires.h"
#include "tests/TST_protection.h"
#include "tests/TST_tunable.h"
#include <QFile>
#include <cmath>

namespace SupplyTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;
	using namespace SimulationTestHelpers;

	const QUuid kSupplyRoot = QUuid(QStringLiteral("{1c87ed9c-7a22-448a-8a68-c457a7b7af60}"));
	constexpr double kInput = 230;	// V, rated input voltage

	inline QString supplyGoldenPath() { return QStringLiteral(CS_FIXTURES_DIR "/supply/supply.csim"); }

	// Mains X1 (grid1, 230 V) at (0,10), the MCB F1 (mcb1n, `mcbRating` A curve B) at (8,16), the power supply T1
	// at (20,24) with its input behind F1, the resistor R1 (`ohm`) at (18,32) on its output and the pushbutton S1 at
	// (20,32) across R1 (shorts the output while held); the pushbutton S2 at (14,22) shorts L to N between F1 and T1
	// while held (an input-side fault). With `dcOk` an aux contact NO of T1 at (30,10), not wired. With `outputMcb`
	// (A, curve B) the MCB F2 (mcb1) at (12,30) sits between T1.L+ and R1/S1 (I-046).
	inline Project supplyCircuit(const Project& library, double ohm, double mcbRating = 10, bool dcOk = false,
								 const QUuid& root = QUuid::createUuid(), double outputMcb = 0)
	{
		std::vector<PartAt> parts = { { "grid1", 0, 10, "X1" },
									  { "mcb1n", 8, 16, "F1", { { Keys::kRatedCurrent, mcbRating } } },
									  { "psu", 20, 24, "T1" },
									  { "pb_no", 14, 22, "S2" },
									  { "resistor", 18, 32, "R1", { { Keys::kResistance, ohm } } },
									  { "pb_no", 20, 32, "S1" } };
		if (dcOk)
			parts.push_back({ "no", 30, 10, "T1" });
		std::vector<WireAt> wires = {
			{ 2, 8, 8, 8 }, { 8, 8, 8, 14 },										// L to F1.1
			{ 2, 10, 10, 10 }, { 10, 10, 10, 14 },									// N to F1.N
			{ 2, 12, 24, 12 }, { 24, 12, 24, 18 }, { 24, 18, 22, 18 }, { 22, 18, 22, 20 },	// PE to T1.PE
			{ 8, 18, 8, 20 }, { 8, 20, 14, 20 }, { 14, 20, 18, 20 },				// F1.2 to S2.1 and T1.L
			{ 10, 18, 10, 24 }, { 10, 24, 14, 24 }, { 14, 24, 20, 24 }, { 20, 24, 20, 20 },	// F1.N' to S2.2 and T1.N
			{ 18, 28, 18, 30 }, { 18, 30, 20, 30 },								// T1.L+ to R1.1 and S1.1
			{ 18, 34, 20, 34 }, { 20, 34, 22, 34 }, { 22, 34, 22, 28 },			// R1.2 and S1.2 to T1.M
		};
		if (outputMcb > 0)
		{
			parts.push_back({ "mcb1", 12, 30, "F2", { { Keys::kRatedCurrent, outputMcb }, { Keys::kCurve, Keys::kCurveB } } });
			wires.erase(wires.begin() + 15);												// T1.L+ to R1.1 directly
			wires.insert(wires.end(), { { 18, 28, 12, 28 }, { 12, 32, 16, 32 }, { 16, 32, 16, 30 }, { 16, 30, 18, 30 } });	// T1.L+ to F2.1, F2.2 to R1.1
		}
		return buildCircuit(library, parts, wires, root);
	}

	inline bool active(const Frame& frame, const char* code, QStringList* arguments = nullptr)
	{
		for (const Diagnostic& diagnostic : frame.active)
			if (diagnostic.code == QLatin1String(code))
			{
				if (arguments)
					*arguments = diagnostic.arguments;
				return true;
			}
		return false;
	}

	inline double output(const Simulation& simulation, const Project& project)
	{
		return IdealWireTestHelpers::across(simulation, project, "T1.L+", "T1.M");
	}

	inline double inputCurrent(const Simulation& simulation, const Project& project)
	{
		const NetworkSolver::Value current = IdealWireTestHelpers::pinCurrent(simulation, project, "T1.L");
		return std::hypot(current.dc, std::abs(current.ac));
	}

	inline void setParameter(Simulation& simulation, const Project& project, const char* part, const QString& key, double value)
	{
		simulation.post(TunableTestHelpers::parameterStimulus(project, part, key, value, simulation.time()));
	}

	inline void hold(Simulation& simulation, const Project& project, const char* pushbutton, bool held)
	{
		post(simulation, project, pushbutton, Keys::kSwitchManual, Stimulus::Kind::SetInput, held);
	}
}

class TST_supply : public UnitTest::Test
{
	TEST_CLASS(TST_supply)
public:
	TST_supply()
		: Test("TST_supply")
	{
		ADD_TEST(TST_supply::libraryPart);
		ADD_TEST(TST_supply::switchesWithInputVoltage);
		ADD_TEST(TST_supply::ratedLoad);
		ADD_TEST(TST_supply::overloadLimitsCurrent);
		ADD_TEST(TST_supply::inputCurrentFromEfficiency);
		ADD_TEST(TST_supply::outputShortDoesNotTripMcb);
		ADD_TEST(TST_supply::outputShortDoesNotTripOutputMcb);
		ADD_TEST(TST_supply::overloadArgumentsFollowLoad);
		ADD_TEST(TST_supply::supplyGolden);
	}

private:
	// "Power supply 230 V AC / 24 V DC": behaviour PowerSupply, category sources, tag letter T, pins L N PE L+ M, drives
	// its device with `on` (DC OK); rated 24 V 5 A, efficiency 0.9.
	TEST_FUNCTION(libraryPart)
	{
		TEST_START;
		using namespace SupplyTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Definition* part = library.definition(stableId("psu"));
		TEST_ASSERT(part != nullptr);
		if (!part)
			return;
		TEST_COMPARE(part->behaviour, Keys::kPowerSupply);
		TEST_COMPARE(part->category, QString("sources"));
		TEST_COMPARE(part->tagLetter, QString("T"));
		TEST_COMPARE(part->drives, Keys::kOn);
		TEST_COMPARE(localized(part->name, "en"), QString("Power supply 230 V AC / 24 V DC"));
		TEST_COMPARE(localized(part->name, "de"), QString::fromUtf8("Netzgerät 230 V AC / 24 V DC"));
		QStringList pins;
		for (const PinDecl& pin : part->pins())
			pins << pin.name;
		TEST_COMPARE(pins, QStringList({ "L", "N", "PE", "L+", "M" }));
		TEST_ASSERT(part->parameter(Keys::kRatedVoltage) && part->parameter(Keys::kRatedVoltage)->defaultValue == ParameterValue(24.0));
		TEST_ASSERT(part->parameter(Keys::kRatedCurrent) && part->parameter(Keys::kRatedCurrent)->defaultValue == ParameterValue(5.0));
		TEST_ASSERT(part->parameter(Keys::kEfficiency) && part->parameter(Keys::kEfficiency)->defaultValue == ParameterValue(0.9));
		TEST_ASSERT(part->parameter(Keys::kInputVoltage) && part->parameter(Keys::kInputVoltage)->defaultValue == ParameterValue(230.0));
	}

	// Off while F1 is open (no input). With the mains at 0.8499 x 230 V it stays off; at 0.8501 x it switches on (24 V)
	// and the linked contact T1 13-14 (DC OK) closes a step later; it holds down to 0.7501 x and switches off at
	// 0.7499 x (no output, the contact opens); back at 0.8499 x it stays off (hysteresis).
	TEST_FUNCTION(switchesWithInputVoltage)
	{
		TEST_START;
		using namespace SupplyTestHelpers;

		const Project project = supplyCircuit(loadOrEmpty(kLibraryPath), 6, 10, true);
		Simulation simulation(compiled(project));
		setParameter(simulation, project, "X1.tripped", Keys::kVoltage, 0.8499 * kInput);	// X1 voltage is read-only: the instance value is not used
		simulation.advance(0.01);
		TEST_ASSERT(!flag(simulation, project, "T1.on"));
		TEST_ASSERT(output(simulation, project) < 1e-6);
		ProtectionTestHelpers::click(simulation, project, "F1.tripped");
		simulation.advance(0.05);
		TEST_ASSERT(flag(simulation, project, "F1.closed"));
		TEST_ASSERT(!flag(simulation, project, "T1.on"));
		TEST_ASSERT(output(simulation, project) < 1e-6);
		TEST_ASSERT(!flag(simulation, project, "T1.13.closed"));

		setParameter(simulation, project, "X1.tripped", Keys::kVoltage, 0.8501 * kInput);
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "T1.on"));
		TEST_COMPARE_F(output(simulation, project), 24.0, 1e-9);
		TEST_ASSERT(flag(simulation, project, "T1.13.closed"));

		setParameter(simulation, project, "X1.tripped", Keys::kVoltage, 0.7501 * kInput);
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "T1.on"));
		TEST_COMPARE_F(output(simulation, project), 24.0, 1e-9);

		setParameter(simulation, project, "X1.tripped", Keys::kVoltage, 0.7499 * kInput);
		simulation.advance(0.01);
		TEST_ASSERT(!flag(simulation, project, "T1.on"));
		TEST_ASSERT(output(simulation, project) < 1e-6);
		TEST_ASSERT(!flag(simulation, project, "T1.13.closed"));
		TEST_COMPARE_F(number(simulation, project, "T1.current"), 0.0, 1e-12);

		setParameter(simulation, project, "X1.tripped", Keys::kVoltage, 0.8499 * kInput);
		simulation.advance(0.05);
		TEST_ASSERT(!flag(simulation, project, "T1.on"));
	}

	// R1 = 6 ohm: 24 V at 4 A, load 0.8, no overload.
	TEST_FUNCTION(ratedLoad)
	{
		TEST_START;
		using namespace SupplyTestHelpers;

		const Project project = supplyCircuit(loadOrEmpty(kLibraryPath), 6);
		Simulation simulation(compiled(project));
		ProtectionTestHelpers::click(simulation, project, "F1.tripped");
		simulation.advance(0.02);
		TEST_ASSERT(flag(simulation, project, "T1.on"));
		TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, project, "R1.1", "R1.2"), 24.0, 1e-9);
		TEST_COMPARE_F(number(simulation, project, "T1.current"), 4.0, 1e-9);
		TEST_COMPARE_F(number(simulation, project, "T1.load"), 0.8, 1e-9);
		TEST_ASSERT(!active(*simulation.frame(), "runtime.supplyOverload"));
		TEST_COMPARE(count(*simulation.frame(), LogEntry::Kind::Raised, "runtime.supplyOverload"), 0);
	}

	// R1 = 4 ohm would draw 6 A: the output limits to 5 A (20 V) from the first solve on and raises
	// runtime.supplyOverload (6.00 A, 5 A); the load signal is 1. R1 back to 6 ohm (tunable): 24 V, 4 A, cleared.
	TEST_FUNCTION(overloadLimitsCurrent)
	{
		TEST_START;
		using namespace SupplyTestHelpers;

		const Project project = supplyCircuit(loadOrEmpty(kLibraryPath), 4);
		Simulation simulation(compiled(project));
		ProtectionTestHelpers::click(simulation, project, "F1.tripped");
		simulation.advance(0.02);
		TEST_ASSERT(flag(simulation, project, "T1.on"));
		TEST_COMPARE_F(number(simulation, project, "T1.current"), 5.0, 1e-9);
		TEST_COMPARE_F(output(simulation, project), 20.0, 1e-9);
		TEST_COMPARE_F(number(simulation, project, "T1.load"), 1.0, 1e-12);
		QStringList arguments;
		TEST_ASSERT(active(*simulation.frame(), "runtime.supplyOverload", &arguments));
		TEST_COMPARE(arguments, QStringList({ "6.00", "5" }));
		TEST_COMPARE(count(*simulation.frame(), LogEntry::Kind::Raised, "runtime.supplyOverload"), 1);

		setParameter(simulation, project, "R1.1", Keys::kResistance, 6.0);
		simulation.advance(0.01);
		TEST_COMPARE_F(output(simulation, project), 24.0, 1e-9);
		TEST_COMPARE_F(number(simulation, project, "T1.current"), 4.0, 1e-9);
		TEST_ASSERT(!active(*simulation.frame(), "runtime.supplyOverload"));
		TEST_COMPARE(count(*simulation.frame(), LogEntry::Kind::Cleared, "runtime.supplyOverload"), 1);
	}

	// The input draws P_out / efficiency: 96 W / 0.9 / 230 V = 0.4638 A (within 1 %), at efficiency 0.8 (tunable)
	// 96 W / 0.8 / 230 V; F1 reads the same current.
	TEST_FUNCTION(inputCurrentFromEfficiency)
	{
		TEST_START;
		using namespace SupplyTestHelpers;

		const Project project = supplyCircuit(loadOrEmpty(kLibraryPath), 6);
		Simulation simulation(compiled(project));
		ProtectionTestHelpers::click(simulation, project, "F1.tripped");
		simulation.advance(0.02);
		const double expected = 24.0 * 4.0 / 0.9 / kInput;
		const double drawn = inputCurrent(simulation, project);
		TEST_ASSERT_M(std::abs(drawn - expected) <= 0.01 * expected, std::to_string(drawn));
		TEST_ASSERT(std::abs(number(simulation, project, "F1.current") - expected) <= 0.01 * expected);

		setParameter(simulation, project, "T1.on", Keys::kEfficiency, 0.8);
		simulation.advance(0.01);
		const double lower = 24.0 * 4.0 / 0.8 / kInput;
		TEST_ASSERT_M(std::abs(inputCurrent(simulation, project) - lower) <= 0.01 * lower, std::to_string(inputCurrent(simulation, project)));
	}

	// F1 2 A curve B (magnetic trip at 10 A). A short on the output (S1) is limited by T1 to 5 A: the input draws only
	// a few watts, F1 holds for 1 s, T1 warns; released, T1 is back at 24 V. A short between L and N behind F1 (S2)
	// trips F1 magnetically in its step (not the mains), and T1 switches off.
	TEST_FUNCTION(outputShortDoesNotTripMcb)
	{
		TEST_START;
		using namespace SupplyTestHelpers;

		const Project project = supplyCircuit(loadOrEmpty(kLibraryPath), 6, 2);
		Simulation simulation(compiled(project));
		ProtectionTestHelpers::click(simulation, project, "F1.tripped");
		simulation.advance(0.02);
		TEST_COMPARE_F(output(simulation, project), 24.0, 1e-9);

		hold(simulation, project, "S1.13", true);
		simulation.advance(1.0);
		TEST_ASSERT(flag(simulation, project, "F1.closed"));
		TEST_ASSERT(!flag(simulation, project, "F1.tripped"));
		TEST_COMPARE_F(number(simulation, project, "T1.current"), 5.0, 1e-9);
		TEST_ASSERT(active(*simulation.frame(), "runtime.supplyOverload"));
		TEST_ASSERT_M(inputCurrent(simulation, project) < 0.05, std::to_string(inputCurrent(simulation, project)));
		TEST_ASSERT(number(simulation, project, "F1.thermal") < 0.01);

		hold(simulation, project, "S1.13", false);
		simulation.advance(0.01);
		TEST_COMPARE_F(output(simulation, project), 24.0, 1e-9);
		TEST_ASSERT(!active(*simulation.frame(), "runtime.supplyOverload"));

		hold(simulation, project, "S2.13", true);
		simulation.advance(Simulation::defaultStep);
		TEST_ASSERT(flag(simulation, project, "F1.tripped"));	// in the step of the fault
		simulation.advance(0.05);
		TEST_ASSERT(!flag(simulation, project, "X1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "T1.on"));
		const Frame& frame = *simulation.frame();
		TEST_COMPARE(count(frame, LogEntry::Kind::Event, "runtime.shortCircuit"), 0);
		TEST_COMPARE(count(frame, LogEntry::Kind::Event, "runtime.protectionTripped"), 1);
		TEST_COMPARE(ProtectionTestHelpers::tripArgument(frame, 0), QString("magnetic"));
	}

	// I-046: F2 B6 (magnetic trip at 30 A) on the output. A 1 s short on the output (S1) is limited in every step,
	// the step it appears in included: the output current (T1.L+ and F2) never exceeds 5 A x 1.01, F2 holds, T1
	// warns; released, 24 V. Without the in-step limit the first step would drive 24 V / 0.1 ohm = 240 A.
	TEST_FUNCTION(outputShortDoesNotTripOutputMcb)
	{
		TEST_START;
		using namespace SupplyTestHelpers;

		const Project project = supplyCircuit(loadOrEmpty(kLibraryPath), 6, 10, false, QUuid::createUuid(), 6);
		Simulation simulation(compiled(project));
		ProtectionTestHelpers::click(simulation, project, "F1.tripped");
		ProtectionTestHelpers::click(simulation, project, "F2.tripped");
		simulation.advance(0.02);
		TEST_ASSERT(flag(simulation, project, "F2.closed"));
		TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, project, "R1.1", "R1.2"), 24.0, 1e-9);

		const double limit = 5.0 * 1.01;
		double peak = 0;
		double peakMcb = 0;
		double peakSignal = 0;
		hold(simulation, project, "S1.13", true);
		const auto steps = int(std::lround(1.0 / Simulation::defaultStep));
		for (int k = 0; k < steps; ++k)
		{
			simulation.advance(Simulation::defaultStep);
			peak = std::max(peak, std::abs(IdealWireTestHelpers::pinCurrent(simulation, project, "T1.L+").dc));
			peakMcb = std::max(peakMcb, number(simulation, project, "F2.current"));
			peakSignal = std::max(peakSignal, number(simulation, project, "T1.current"));
		}
		TEST_ASSERT_M(peak <= limit, std::to_string(peak));
		TEST_ASSERT_M(peakMcb <= limit, std::to_string(peakMcb));
		TEST_ASSERT_M(peakSignal <= limit, std::to_string(peakSignal));
		TEST_COMPARE_F(number(simulation, project, "T1.current"), 5.0, 1e-9);
		TEST_ASSERT(flag(simulation, project, "F2.closed"));
		TEST_ASSERT(!flag(simulation, project, "F2.tripped"));
		TEST_ASSERT(active(*simulation.frame(), "runtime.supplyOverload"));
		TEST_COMPARE(count(*simulation.frame(), LogEntry::Kind::Event, "runtime.protectionTripped"), 0);

		hold(simulation, project, "S1.13", false);
		simulation.advance(0.01);
		TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, project, "R1.1", "R1.2"), 24.0, 1e-9);
		TEST_ASSERT(!active(*simulation.frame(), "runtime.supplyOverload"));
	}

	// I-046: the active runtime.supplyOverload follows the load. R1 = 4 ohm: (6.00 A, 5 A); R1 = 3 ohm (tunable): (8.00,
	// 5); the output shorted (S1, 0.1 ohm fault resistance): (240.00, 5). It is raised once, and the log keeps the
	// arguments it was raised with.
	TEST_FUNCTION(overloadArgumentsFollowLoad)
	{
		TEST_START;
		using namespace SupplyTestHelpers;

		const Project project = supplyCircuit(loadOrEmpty(kLibraryPath), 4);
		Simulation simulation(compiled(project));
		ProtectionTestHelpers::click(simulation, project, "F1.tripped");
		simulation.advance(0.02);
		QStringList arguments;
		TEST_ASSERT(active(*simulation.frame(), "runtime.supplyOverload", &arguments));
		TEST_COMPARE(arguments, QStringList({ "6.00", "5" }));

		setParameter(simulation, project, "R1.1", Keys::kResistance, 3.0);
		simulation.advance(0.01);
		TEST_COMPARE_F(number(simulation, project, "T1.current"), 5.0, 1e-9);
		TEST_ASSERT(active(*simulation.frame(), "runtime.supplyOverload", &arguments));
		TEST_COMPARE(arguments, QStringList({ "8.00", "5" }));

		hold(simulation, project, "S1.13", true);
		simulation.advance(0.01);
		TEST_ASSERT(active(*simulation.frame(), "runtime.supplyOverload", &arguments));
		TEST_COMPARE(arguments, QStringList({ "240.00", "5" }));

		const Frame& frame = *simulation.frame();
		TEST_COMPARE(count(frame, LogEntry::Kind::Raised, "runtime.supplyOverload"), 1);
		for (const LogEntry& entry : frame.log)
			if (entry.kind == LogEntry::Kind::Raised && entry.diagnostic.code == QLatin1String("runtime.supplyOverload"))
				TEST_COMPARE(entry.diagnostic.arguments, QStringList({ "6.00", "5" }));
	}

	// The supply golden (supplyCircuit with R1 = 6 ohm) round-trips byte for byte; read back it simulates 24 V on R1
	// once F1 is on.
	TEST_FUNCTION(supplyGolden)
	{
		TEST_START;
		using namespace SupplyTestHelpers;

		const Project project = supplyCircuit(loadOrEmpty(kLibraryPath), 6, 10, false, kSupplyRoot);
		const QByteArray written = FileTestHelpers::withCurrentVersion(writeProject(project));
		QFile golden(supplyGoldenPath());
		TEST_ASSERT(golden.open(QIODevice::ReadOnly));
		const QByteArray expected = FileTestHelpers::withCurrentVersion(golden.readAll());	// I-055: "writtenBy" ignored
		TEST_ASSERT_M(written == expected, FileTestHelpers::firstDifference(written, expected));

		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, read, error), LibraryTestHelpers::describe(error));
		TEST_ASSERT(writeProject(read) == expected);
		Simulation simulation(compiled(read));
		ProtectionTestHelpers::click(simulation, read, "F1.tripped");
		simulation.advance(0.02);
		TEST_COMPARE_F(IdealWireTestHelpers::across(simulation, read, "R1.1", "R1.2"), 24.0, 1e-9);
	}
};

TEST_INSTANTIATE(TST_supply);
