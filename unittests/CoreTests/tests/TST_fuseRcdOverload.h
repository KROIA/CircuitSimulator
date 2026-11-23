// @file TST_fuseRcdOverload.h
// @brief Fuse, RCD and thermal overload relay (T-171, D-060 Q1/Q3/Q4): a 10 A gG fuse holds 10 A for an hour and
// blows at 2300 A in one step before the source breaker, replace restores it, switchManual removes and inserts it; an
// RCD trips on a 230 mA fault after 20 ms (+1 step) but not on 10 mA, its test button trips it, a balanced load leaves
// no residual current; an overload relay at 0.58 x In in the winding circuit of a delta motor at load 1.3 trips after
// the class 10 time, 95-96 opens the control circuit and 97-98 closes, reset is refused while hot; the parts survive
// save and load.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_protection.h"
#include <cmath>

namespace FuseRcdOverloadTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SimulationTestHelpers;

	// The rated voltage of a lamp (3 W, its power is read-only) that is `ohms`: U = sqrt(3 W x R).
	inline double lampForOhms(double ohms)
	{
		return std::sqrt(3.0 * ohms);
	}

	// Mains 1~ X1 at (0,10), a fuse F1 (fuse1, In 10 A) at (6,6) and a lamp H1 at (6,12) of `ohms`; a pushbutton S1 at
	// (10,12) across the lamp shorts it while held.
	inline Project fuseLoop(const Project& library, double ohms)
	{
		return buildCircuit(library,
			{ { "grid1", 0, 10, "X1" }, { "fuse1", 6, 6, "F1" }, { "lamp", 6, 12, "H1", { { Keys::kRatedVoltage, lampForOhms(ohms) } } }, { "pb_no", 10, 12, "S1" } },
			{ { 2, 8, 4, 8 }, { 4, 8, 4, 4 }, { 4, 4, 6, 4 }, { 6, 8, 6, 10 }, { 6, 10, 10, 10 }, { 6, 14, 10, 14 }, { 6, 14, 6, 16 }, { 6, 16, 3, 16 },
			  { 3, 16, 3, 10 }, { 3, 10, 2, 10 } });
	}

	// Mains 1~ X1 at (0,10), an RCD F1 (rcd2) at (6,6), a lamp H1 at (6,12) of 230 ohm from L' to N'; a pushbutton S1 at
	// (12,18) puts the fault H2 (a lamp of `faultOhms`, at (12,12)) from L' to PE while held.
	inline Project rcdLoop(const Project& library, double faultOhms)
	{
		return buildCircuit(library,
			{ { "grid1", 0, 10, "X1" }, { "rcd2", 6, 6, "F1" }, { "lamp", 6, 12, "H1", { { Keys::kRatedVoltage, lampForOhms(230) } } },
			  { "lamp", 12, 12, "H2", { { Keys::kRatedVoltage, lampForOhms(faultOhms) } } }, { "pb_no", 12, 18, "S1" } },
			{ { 2, 8, 4, 8 }, { 4, 8, 4, 4 }, { 4, 4, 6, 4 }, { 2, 10, 3, 10 }, { 3, 10, 3, 2 }, { 3, 2, 8, 2 }, { 8, 2, 8, 4 },
			  { 6, 8, 6, 10 }, { 6, 14, 6, 16 }, { 6, 16, 8, 16 }, { 8, 16, 8, 8 },
			  { 6, 10, 12, 10 }, { 12, 14, 12, 16 }, { 12, 20, 12, 22 }, { 12, 22, 2, 22 }, { 2, 22, 2, 12 } });
	}

	// One press of `action` on the part `notation` names: down for a step, up for a step (`step` s each).
	inline void press(Simulation& simulation, const Project& project, const char* notation, const QString& action, double step = Simulation::defaultStep)
	{
		post(simulation, project, notation, action, Stimulus::Kind::SetInput, true);
		simulation.advance(step);
		post(simulation, project, notation, action, Stimulus::Kind::SetInput, false);
		simulation.advance(step);
	}

	inline bool raised(const Frame& frame, const char* code)
	{
		return std::any_of(frame.active.begin(), frame.active.end(), [code](const Diagnostic& diagnostic) { return diagnostic.code == QLatin1String(code); });
	}
}

class TST_fuseRcdOverload : public UnitTest::Test
{
	TEST_CLASS(TST_fuseRcdOverload)
public:
	TST_fuseRcdOverload()
		: Test("TST_fuseRcdOverload")
	{
		ADD_TEST(TST_fuseRcdOverload::fuseHoldsRatedCurrent);
		ADD_TEST(TST_fuseRcdOverload::fuseBlowsInOneStep);
		ADD_TEST(TST_fuseRcdOverload::fuseRemoveAndInsert);
		ADD_TEST(TST_fuseRcdOverload::rcdTripsOnFault);
		ADD_TEST(TST_fuseRcdOverload::rcdHoldsSmallFault);
		ADD_TEST(TST_fuseRcdOverload::rcdTestButton);
		ADD_TEST(TST_fuseRcdOverload::rcdBalancedLoad);
		ADD_TEST(TST_fuseRcdOverload::overloadRelayInDelta);
		ADD_TEST(TST_fuseRcdOverload::roundTrip);
	}

private:
	// In = 10 A carrying 10 A: the heat settles at 1 / 1.5^2 of the melting level; it holds for an hour.
	TEST_FUNCTION(fuseHoldsRatedCurrent)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace FuseRcdOverloadTestHelpers;

		const Project project = fuseLoop(loadOrEmpty(kLibraryPath), 23);
		Simulation simulation(compiled(project), 0.5);
		simulation.advance(0.5);
		TEST_ASSERT(flag(simulation, project, "F1.closed"));	// a fuse starts inserted
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_COMPARE_F(number(simulation, project, "F1.current"), 10.0, 0.01);
		TEST_COMPARE_F(runUntilTripped(simulation, project, "F1.tripped", 3600, 0.5), -1.0, 0.0);
		TEST_ASSERT(flag(simulation, project, "F1.closed"));
		TEST_COMPARE_F(number(simulation, project, "F1.thermal"), 1 / (1.5 * 1.5), 0.01);
		TEST_COMPARE_F(number(simulation, project, "F1.blown"), 0.0, 0.0);
	}

	// A short behind the fuse (230 V / 0.1 ohm = 2300 A) blows it in the step it appears: the source breaker never trips,
	// no runtime.shortCircuit, runtime.protectionTripped with the cause blown and runtime.fuseBlown until the replace,
	// which restores it.
	TEST_FUNCTION(fuseBlowsInOneStep)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace FuseRcdOverloadTestHelpers;

		const Project project = fuseLoop(loadOrEmpty(kLibraryPath), 230);
		Simulation simulation(compiled(project));
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		post(simulation, project, "S1.13", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(Simulation::defaultStep);
		TEST_ASSERT(flag(simulation, project, "F1.tripped"));	// in the step of the short
		TEST_COMPARE_F(number(simulation, project, "F1.blown"), 1.0, 0.0);
		TEST_COMPARE(cause(simulation, project, "F1.cause"), QString("blown"));
		simulation.advance(0.1);
		TEST_ASSERT(!flag(simulation, project, "X1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		{
			const Frame& frame = *simulation.frame();
			TEST_COMPARE(count(frame, LogEntry::Kind::Event, "runtime.shortCircuit"), 0);
			TEST_COMPARE(count(frame, LogEntry::Kind::Event, "runtime.protectionTripped"), 1);
			TEST_COMPARE(tripArgument(frame, 0), QString("blown"));
			TEST_ASSERT_M(tripArgument(frame, 1).toDouble() > 1000, tripArgument(frame, 1).toStdString());
			TEST_COMPARE(tripArgument(frame, 2), QString("10"));
			TEST_ASSERT(raised(frame, "runtime.fuseBlown"));
		}

		post(simulation, project, "S1.13", Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "F1.tripped"));	// stays blown
		press(simulation, project, "F1.tripped", Keys::kReplace);
		simulation.advance(0.01);
		TEST_ASSERT(!flag(simulation, project, "F1.tripped"));
		TEST_COMPARE_F(number(simulation, project, "F1.blown"), 0.0, 0.0);
		TEST_COMPARE(cause(simulation, project, "F1.cause"), QString());
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_ASSERT(!raised(*simulation.frame(), "runtime.fuseBlown"));
		TEST_COMPARE_F(number(simulation, project, "F1.thermal"), 0.0, 0.01);	// a new, cold link
	}

	// switchManual removes the fuse (isolating) and inserts it again; a replace on an intact fuse changes nothing.
	TEST_FUNCTION(fuseRemoveAndInsert)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace FuseRcdOverloadTestHelpers;

		const Project project = fuseLoop(loadOrEmpty(kLibraryPath), 230);
		Simulation simulation(compiled(project));
		simulation.advance(0.01);
		click(simulation, project, "F1.tripped");
		simulation.advance(0.01);
		TEST_ASSERT(!flag(simulation, project, "F1.closed"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		TEST_ASSERT(!flag(simulation, project, "F1.tripped"));
		press(simulation, project, "F1.tripped", Keys::kReplace);
		TEST_ASSERT(!flag(simulation, project, "F1.closed"));
		click(simulation, project, "F1.tripped");
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "F1.closed"));
		TEST_ASSERT(flag(simulation, project, "H1.on"));
	}

	// A 1 kohm fault from L' to PE (230 mA) trips the RCD after 20 ms (+1 step); the cause is residual.
	TEST_FUNCTION(rcdTripsOnFault)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace FuseRcdOverloadTestHelpers;

		const Project project = rcdLoop(loadOrEmpty(kLibraryPath), 1000);
		Simulation simulation(compiled(project));
		TEST_ASSERT(!flag(simulation, project, "F1.closed"));	// it starts switched off
		click(simulation, project, "F1.tripped");
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "F1.closed"));
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_ASSERT(number(simulation, project, "F1.residual") < 1e-6);
		const double started = simulation.time();
		post(simulation, project, "S1.13", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		const double tripped = runUntilTripped(simulation, project, "F1.tripped", started + 0.1, Simulation::defaultStep) - started;
		TEST_ASSERT_M(tripped >= 0.02 - 1e-9 && tripped <= 0.021 + 1e-9, std::to_string(tripped));
		TEST_ASSERT(!flag(simulation, project, "F1.closed"));
		TEST_COMPARE(cause(simulation, project, "F1.cause"), QString("residual"));
		const Frame& frame = *simulation.frame();
		TEST_COMPARE(tripArgument(frame, 0), QString("residual"));
		TEST_COMPARE(tripArgument(frame, 1), QString("230"));
		TEST_COMPARE(tripArgument(frame, 2), QString("30"));
		simulation.advance(0.01);
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		TEST_ASSERT(!flag(simulation, project, "X1.tripped"));
	}

	// A 23 kohm fault (10 mA) stays below I delta n = 30 mA: no trip.
	TEST_FUNCTION(rcdHoldsSmallFault)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace FuseRcdOverloadTestHelpers;

		const Project project = rcdLoop(loadOrEmpty(kLibraryPath), 23000);
		Simulation simulation(compiled(project));
		click(simulation, project, "F1.tripped");
		post(simulation, project, "S1.13", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(0.2);
		TEST_ASSERT(flag(simulation, project, "F1.closed"));
		TEST_ASSERT(!flag(simulation, project, "F1.tripped"));
		TEST_COMPARE_F(number(simulation, project, "F1.residual"), 0.01, 1e-4);
	}

	// The test button (held) draws 2 x I delta n past the N pole and trips the RCD after 20 ms (+1 step).
	TEST_FUNCTION(rcdTestButton)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace FuseRcdOverloadTestHelpers;

		const Project project = rcdLoop(loadOrEmpty(kLibraryPath), 1000);
		Simulation simulation(compiled(project));
		click(simulation, project, "F1.tripped");
		simulation.advance(0.01);
		const double started = simulation.time();
		post(simulation, project, "F1.tripped", Keys::kTest, Stimulus::Kind::SetInput, true);
		const double tripped = runUntilTripped(simulation, project, "F1.tripped", started + 0.1, Simulation::defaultStep) - started;
		TEST_ASSERT_M(tripped >= 0.02 - 1e-9 && tripped <= 0.021 + 1e-9, std::to_string(tripped));
		TEST_COMPARE(cause(simulation, project, "F1.cause"), QString("residual"));
		TEST_COMPARE(tripArgument(*simulation.frame(), 1), QString("60"));
		post(simulation, project, "F1.tripped", Keys::kTest, Stimulus::Kind::SetInput, false);
		simulation.advance(0.01);
		click(simulation, project, "F1.tripped");	// switches on again
		simulation.advance(0.05);
		TEST_ASSERT(flag(simulation, project, "F1.closed"));
		TEST_ASSERT(!flag(simulation, project, "F1.tripped"));
	}

	// A balanced load leaves a residual current below 1 uA: 1+N with a lamp, 3+N with a star of three 5 A loads.
	TEST_FUNCTION(rcdBalancedLoad)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace FuseRcdOverloadTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project single = rcdLoop(library, 1000);
		Simulation onePhase(compiled(single));
		click(onePhase, single, "F1.tripped");
		onePhase.advance(0.05);
		TEST_COMPARE_F(number(onePhase, single, "F1.current"), 1.0, 1e-6);
		TEST_ASSERT(number(onePhase, single, "F1.residual") < 1e-6);

		const Project three = buildCircuit(library,
			{ { "grid3", 0, 20, "X1" }, { "rcd4", 10, 8, "F1" }, { "lamp", 10, 14, "H1", { { Keys::kRatedVoltage, lampForOhms(46) } } },
			  { "lamp", 12, 14, "H2", { { Keys::kRatedVoltage, lampForOhms(46) } } }, { "lamp", 14, 14, "H3", { { Keys::kRatedVoltage, lampForOhms(46) } } } },
			{ { 2, 16, 4, 16 }, { 4, 16, 4, 4 }, { 4, 4, 10, 4 }, { 10, 4, 10, 6 }, { 2, 18, 5, 18 }, { 5, 18, 5, 3 }, { 5, 3, 12, 3 }, { 12, 3, 12, 6 },
			  { 2, 20, 6, 20 }, { 6, 20, 6, 2 }, { 6, 2, 14, 2 }, { 14, 2, 14, 6 }, { 2, 22, 7, 22 }, { 7, 22, 7, 1 }, { 7, 1, 16, 1 }, { 16, 1, 16, 6 },
			  { 10, 10, 10, 12 }, { 12, 10, 12, 12 }, { 14, 10, 14, 12 }, { 10, 16, 12, 16 }, { 12, 16, 14, 16 }, { 14, 16, 16, 16 }, { 16, 16, 16, 10 } });
		Simulation threePhase(compiled(three));
		click(threePhase, three, "F1.tripped");
		threePhase.advance(0.05);
		TEST_ASSERT(flag(threePhase, three, "F1.closed"));
		TEST_COMPARE_F(number(threePhase, three, "F1.current"), 400 / std::sqrt(3.0) / 46, 1e-6);
		TEST_ASSERT_M(number(threePhase, three, "F1.residual") < 1e-6, std::to_string(number(threePhase, three, "F1.residual")));
		TEST_ASSERT(!flag(threePhase, three, "F1.tripped"));
	}

	// motor3yd in delta at load 1.3 with the overload relay F1 (Ir = 0.58 x 2.2 A) in the winding circuit (U2, V2, W2 to
	// the relay, its outputs to V1, W1, U1): the winding current 1.3 x 2.2 / sqrt(3) A trips it after the class 10 time;
	// 95-96 then opens the lamp H1 of the control circuit (24 V, G1) and 97-98 lights H2; reset is refused while hot.
	TEST_FUNCTION(overloadRelayInDelta)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace FuseRcdOverloadTestHelpers;

		const double setting = 0.58 * 2.2;
		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "grid3", 0, 10, "X1" }, { "motor3yd", 12, 20, "M1", { { Keys::kLoadFactor, 1.3 } } },
			  { "olr3", 10, 26, "F1", { { Keys::kCurrentSetting, setting } } }, { "supply", 42, 30, "G1" }, { "lamp", 16, 38, "H1" },
			  { "lamp", 18, 38, "H2" } },
			{ { 2, 6, 10, 6 }, { 10, 6, 10, 18 }, { 2, 8, 12, 8 }, { 12, 8, 12, 18 }, { 2, 10, 14, 10 }, { 14, 10, 14, 18 },
			  { 10, 22, 10, 24 }, { 12, 22, 12, 24 }, { 14, 22, 14, 24 },
			  { 10, 28, 10, 30 }, { 10, 30, 4, 30 }, { 4, 30, 4, 14 }, { 4, 14, 12, 14 },
			  { 12, 28, 12, 32 }, { 12, 32, 22, 32 }, { 22, 32, 22, 12 }, { 22, 12, 14, 12 },
			  { 14, 28, 14, 34 }, { 14, 34, 6, 34 }, { 6, 34, 6, 16 }, { 6, 16, 10, 16 },
			  { 42, 28, 42, 20 }, { 42, 20, 16, 20 }, { 16, 20, 16, 24 }, { 16, 28, 16, 36 }, { 16, 40, 16, 42 }, { 16, 42, 42, 42 }, { 42, 42, 42, 32 },
			  { 18, 20, 18, 24 }, { 18, 28, 18, 36 }, { 18, 40, 18, 42 } });
		Simulation simulation(compiled(project), 0.5);
		const double started = simulation.time();
		simulation.advance(0.5);
		TEST_COMPARE(BehaviourTestHelpers::choice(simulation, project, "M1.mode"), QString("delta"));
		TEST_ASSERT(flag(simulation, project, "F1.closed"));
		TEST_ASSERT(!flag(simulation, project, "F1.tripped"));
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_ASSERT(!flag(simulation, project, "H2.on"));
		const double winding = number(simulation, project, "F1.current");
		TEST_COMPARE_F(winding, 1.3 * 2.2 / std::sqrt(3.0), 0.03);
		const double expected = tripTime(kMpsTimeConstant, winding / setting);
		const double tripped = runUntilTripped(simulation, project, "F1.tripped", 7200, 0.5) - started;
		TEST_ASSERT_M(tripped >= expected - 0.5 && tripped <= expected + 1.0, std::to_string(tripped) + " / " + std::to_string(expected));
		TEST_COMPARE(cause(simulation, project, "F1.cause"), QString("thermal"));
		TEST_COMPARE(tripArgument(*simulation.frame(), 0), QString("thermal"));
		simulation.advance(0.5);
		TEST_ASSERT(!flag(simulation, project, "H1.on"));	// 95-96 opened the control circuit
		TEST_ASSERT(flag(simulation, project, "H2.on"));	// 97-98 closed
		TEST_ASSERT(flag(simulation, project, "M1.on"));	// the main poles still conduct

		press(simulation, project, "F1.tripped", Keys::kReset, 0.5);
		TEST_ASSERT(flag(simulation, project, "F1.tripped"));	// refused while hot
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
	}

	// A circuit with the new parts saves and loads byte-identical and compiles.
	TEST_FUNCTION(roundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project project = buildCircuit(library,
			{ { "fuse1", 2, 4, "F1" }, { "fuse3", 8, 4, "F2", { { Keys::kRatedCurrent, 16.0 } } }, { "rcd2", 18, 4, "F3" },
			  { "rcd4", 24, 4, "F4", { { Keys::kResidualCurrent, 0.1 } } }, { "olr3", 36, 4, "F5", { { Keys::kCurrentSetting, 1.6 } } } },
			{});
		const QByteArray written = writeProject(project);
		Project loaded;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, loaded, error), describe(error));
		TEST_ASSERT(writeProject(loaded) == written);
		for (const char* type : { "fuse1", "fuse3", "rcd2", "rcd4", "olr3" })
		{
			const Definition* part = loaded.definition(stableId(type));
			TEST_ASSERT_M(part && part->behaviour == Keys::kProtection && part->category == QLatin1String("protection") && part->tagLetter == QLatin1String("F"), type);
		}
		const CompileResult compiledProject = compile(loaded, loaded.root);
		TEST_ASSERT(compiledProject.model != nullptr);
	}
};

TEST_INSTANTIATE(TST_fuseRcdOverload);
