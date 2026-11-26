// @file TST_protection.h
// @brief Protective devices and motor rated data (T-165, D-058, D-060 Q1/Q2): the motor protection switch against the
// trip model (Ir = In holds for 2 h, 1.25 x Ir trips within class 10, 7.2 x Ir after 4..10 s); a short circuit trips
// MCB and MPS magnetically in one step before the source breaker; MCB B and C at the edge of their magnetic trip;
// switching on is refused while hot and allowed after cooling; a linked aux contact follows; pole currents in meshed
// wiring; Pause When "any protection trip"; the motor's current in star is a third of delta; an old Motor3 with a
// winding resistance runs as before; the parts survive save and load.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_behaviours.h"
#include "tests/TST_blockFromSelection.h"
#include "tests/TST_simulation.h"
#include <QTemporaryDir>
#include <cmath>

namespace ProtectionTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SimulationTestHelpers;

	constexpr double kTripRatio = 1.13;
	constexpr double kMpsTimeConstant = 240;	// s, class 10
	constexpr double kMcbTimeConstant = 156;	// s

	// Thermal trip time from cold at `multiple` x the setting (D-060 Q1).
	inline double tripTime(double timeConstant, double multiple)
	{
		return -timeConstant * std::log(1 - kTripRatio * kTripRatio / (multiple * multiple));
	}

	// The rated voltage of a lamp (3 W, its power is read-only) that draws `amps` at 24 V: 24 V / (U^2 / 3 W).
	inline double lampVoltage(double amps)
	{
		return std::sqrt(24.0 * 3.0 / amps);
	}

	// DC supply G1 (24 V) at (2,10), an MCB F1 (mcb1) at (6,6) and a lamp H1 at (6,12) drawing `amps`; a pushbutton S1
	// at (10,12) across the lamp shorts it while held. `extra` parts follow (an aux contact at (14,6), lamp H2 at (14,12)).
	inline Project mcbLoop(const Project& library, double ratedCurrent, const QString& curve, double amps, bool auxContact = false)
	{
		std::vector<PartAt> parts = { { "supply", 2, 10, "G1" },
									  { "mcb1", 6, 6, "F1", { { Keys::kRatedCurrent, ratedCurrent }, { Keys::kCurve, curve } } },
									  { "lamp", 6, 12, "H1", { { Keys::kRatedVoltage, lampVoltage(amps) } } },
									  { "pb_no", 10, 12, "S1" } };
		std::vector<WireAt> wires = { { 2, 8, 2, 4 }, { 2, 4, 6, 4 }, { 6, 8, 6, 10 }, { 6, 10, 10, 10 }, { 6, 14, 6, 16 }, { 6, 16, 10, 16 },
									  { 10, 16, 10, 14 }, { 6, 16, 2, 16 }, { 2, 16, 2, 12 } };
		if (auxContact)
		{
			parts.push_back({ "no", 14, 6, "F1" });
			parts.push_back({ "lamp", 14, 12, "H2" });
			wires.insert(wires.end(), { { 6, 4, 14, 4 }, { 14, 8, 14, 10 }, { 14, 14, 14, 16 }, { 14, 16, 10, 16 } });
		}
		return buildCircuit(library, parts, wires);
	}

	// Mains 3~ X1 at (0,10), a motor protection switch Q1 (mps3) at (10,14) set to `setting` A, and the motor M1 at
	// (12,20) (motor3: 2.2 A at 400 V, load 1); a pushbutton S1 at (8,20) shorts L1 to N behind Q1 while held.
	inline Project mpsCircuit(const Project& library, double setting)
	{
		return buildCircuit(library,
			{ { "grid3", 0, 10, "X1" }, { "mps3", 10, 14, "Q1", { { Keys::kCurrentSetting, setting } } }, { "motor3", 12, 20, "M1" }, { "pb_no", 8, 20, "S1" } },
			{ { 2, 6, 10, 6 }, { 10, 6, 10, 12 }, { 2, 8, 12, 8 }, { 12, 8, 12, 12 }, { 2, 10, 14, 10 }, { 14, 10, 14, 12 },
			  { 10, 16, 10, 18 }, { 12, 16, 12, 18 }, { 14, 16, 14, 18 },
			  { 10, 16, 8, 16 }, { 8, 16, 8, 18 }, { 8, 22, 8, 24 }, { 8, 24, 6, 24 }, { 6, 24, 6, 12 }, { 6, 12, 2, 12 } });
	}

	// One click on the switchManual of the part `notation` names: down for a step, up for a step (`step` s each).
	inline void click(Simulation& simulation, const Project& project, const char* notation, double step = Simulation::defaultStep)
	{
		post(simulation, project, notation, Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(step);
		post(simulation, project, notation, Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
		simulation.advance(step);
	}

	// Steps of `step` s until `tripped` turns true or `limit` s pass; the time of the step that tripped, or -1.
	inline double runUntilTripped(Simulation& simulation, const Project& project, const char* tripped, double limit, double step)
	{
		while (simulation.time() < limit)
		{
			simulation.advance(step);
			if (flag(simulation, project, tripped))
				return simulation.time();
		}
		return -1;
	}

	inline QString cause(const Simulation& simulation, const Project& project, const char* notation)
	{
		return BehaviourTestHelpers::choice(simulation, project, notation);
	}

	// The argument `index` of the last runtime.protectionTripped in the log; empty without one.
	inline QString tripArgument(const Frame& frame, int index)
	{
		QString argument;
		for (const LogEntry& entry : frame.log)
			if (entry.diagnostic.code == QLatin1String("runtime.protectionTripped"))
				argument = entry.diagnostic.arguments.value(index);
		return argument;
	}
}

class TST_protection : public UnitTest::Test
{
	TEST_CLASS(TST_protection)
public:
	TST_protection()
		: Test("TST_protection")
	{
		ADD_TEST(TST_protection::mpsAtSettingHolds);
		ADD_TEST(TST_protection::mpsOverloadTripsWithinClass10);
		ADD_TEST(TST_protection::mpsLockedRotor);
		ADD_TEST(TST_protection::shortCircuitTripsMagnetically);
		ADD_TEST(TST_protection::mcbCurves);
		ADD_TEST(TST_protection::switchOnRefusedWhileHot);
		ADD_TEST(TST_protection::auxContactFollows);
		ADD_TEST(TST_protection::meshedPoleCurrents);
		ADD_TEST(TST_protection::pauseWhenProtectionTrip);
		ADD_TEST(TST_protection::starIsAThirdOfDelta);
		ADD_TEST(TST_protection::oldMotorUnchanged);
		ADD_TEST(TST_protection::roundTrip);
	}

private:
	// Ir = In (2.2 A): the heat settles at 1 / 1.13^2 of the trip level; no trip in 2 h, no overload warning.
	TEST_FUNCTION(mpsAtSettingHolds)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project project = mpsCircuit(loadOrEmpty(kLibraryPath), 2.2);
		Simulation simulation(compiled(project), 0.5);
		click(simulation, project, "Q1.tripped", 0.5);
		TEST_ASSERT(flag(simulation, project, "Q1.closed"));
		TEST_ASSERT(flag(simulation, project, "M1.on"));
		TEST_COMPARE_F(number(simulation, project, "M1.current"), 2.2, 0.01);
		TEST_COMPARE_F(number(simulation, project, "Q1.current"), 2.2, 0.01);
		TEST_COMPARE_F(runUntilTripped(simulation, project, "Q1.tripped", 7200, 0.5), -1.0, 0.0);
		TEST_ASSERT(flag(simulation, project, "Q1.closed"));
		TEST_COMPARE_F(number(simulation, project, "Q1.thermal"), 1 / (kTripRatio * kTripRatio), 0.01);
		TEST_ASSERT(simulation.frame()->active.empty());
	}

	// Ir = 0.8 In: 1.25 x Ir trips thermally after 408 s (class 10: below 2 h at 1.2 x Ir); the motor warns of overload
	// while it runs.
	TEST_FUNCTION(mpsOverloadTripsWithinClass10)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project project = mpsCircuit(loadOrEmpty(kLibraryPath), 0.8 * 2.2);
		Simulation simulation(compiled(project), 0.5);
		const double started = simulation.time();	// it heats from the step that switches it on
		click(simulation, project, "Q1.tripped", 0.5);
		const double expected = tripTime(kMpsTimeConstant, 1.25);
		TEST_COMPARE_F(expected, 407.9, 0.5);
		const double tripped = runUntilTripped(simulation, project, "Q1.tripped", 7200, 0.5);
		TEST_ASSERT_M(tripped > 0 && tripped - started >= expected && tripped - started <= expected + 0.5, std::to_string(tripped - started));
		TEST_ASSERT(!flag(simulation, project, "Q1.closed"));
		TEST_COMPARE(cause(simulation, project, "Q1.cause"), QString("thermal"));
		TEST_COMPARE(tripArgument(*simulation.frame(), 0), QString("thermal"));
		simulation.advance(1.0);
		TEST_ASSERT(!flag(simulation, project, "M1.on"));
	}

	// 7.2 x Ir (locked rotor) trips after 4..10 s (class 10); the model gives 5.99 s.
	TEST_FUNCTION(mpsLockedRotor)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project project = mpsCircuit(loadOrEmpty(kLibraryPath), 2.2 / 7.2);
		Simulation simulation(compiled(project), 0.01);
		const double started = simulation.time();
		click(simulation, project, "Q1.tripped", 0.01);
		const double tripped = runUntilTripped(simulation, project, "Q1.tripped", 20, 0.01) - started;
		TEST_ASSERT_M(tripped >= 4 && tripped <= 10, std::to_string(tripped));
		TEST_COMPARE_F(tripped, tripTime(kMpsTimeConstant, 7.2), 0.02);
		TEST_COMPARE(cause(simulation, project, "Q1.cause"), QString("thermal"));
	}

	// A short behind an MCB (DC) or a motor protection switch (3~) trips it magnetically in the step it appears: the
	// source breaker (10 ms) never trips, there is no runtime.shortCircuit, and runtime.protectionTripped has the cause.
	TEST_FUNCTION(shortCircuitTripsMagnetically)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		struct Case
		{
			Project project;
			const char* device;
			const char* source;
		};
		const Case cases[] = { { mcbLoop(library, 10, Keys::kCurveB, 1), "F1.tripped", "G1.tripped" }, { mpsCircuit(library, 2.2), "Q1.tripped", "X1.tripped" } };
		for (const Case& test : cases)
		{
			Simulation simulation(compiled(test.project));
			click(simulation, test.project, test.device);
			TEST_ASSERT_M(!flag(simulation, test.project, test.device), test.device);
			post(simulation, test.project, "S1.13", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
			simulation.advance(Simulation::defaultStep);
			TEST_ASSERT_M(flag(simulation, test.project, test.device), test.device);	// in the step of the short
			simulation.advance(0.1);
			TEST_ASSERT_M(!flag(simulation, test.project, test.source), test.device);
			const Frame& frame = *simulation.frame();
			TEST_COMPARE(count(frame, LogEntry::Kind::Event, "runtime.shortCircuit"), 0);
			TEST_COMPARE(count(frame, LogEntry::Kind::Event, "runtime.protectionTripped"), 1);
			TEST_COMPARE(tripArgument(frame, 0), QString("magnetic"));
			TEST_ASSERT_M(tripArgument(frame, 1).toDouble() > 50, tripArgument(frame, 1).toStdString());
		}
	}

	// MCB In = 2 A: curve B holds 4.9 x In and trips magnetically at 5.1 x In in the step it switches on; curve C holds
	// 9.9 x In and trips at 10.1 x In.
	TEST_FUNCTION(mcbCurves)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		struct Case
		{
			const char* curve;
			double multiple;
			bool trips;
		};
		const Case cases[] = { { "B", 4.9, false }, { "B", 5.1, true }, { "C", 9.9, false }, { "C", 10.1, true } };
		for (const Case& test : cases)
		{
			const std::string name = std::string(test.curve) + " " + std::to_string(test.multiple);
			const Project project = mcbLoop(library, 2, QString::fromLatin1(test.curve), 2 * test.multiple);
			Simulation simulation(compiled(project));
			post(simulation, project, "F1.tripped", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
			simulation.advance(Simulation::defaultStep);
			TEST_ASSERT_M(flag(simulation, project, "F1.tripped") == test.trips, name);
			if (!test.trips)
			{
				TEST_COMPARE_F(number(simulation, project, "F1.current"), 2 * test.multiple, 1e-6);
				simulation.advance(0.1);
				TEST_ASSERT_M(!flag(simulation, project, "F1.tripped") && flag(simulation, project, "F1.closed"), name);
			}
			else
				TEST_COMPARE(cause(simulation, project, "F1.cause"), QString("magnetic"));
		}
	}

	// MCB In = 2 A at 2 x In trips thermally after 60 s; switching on is refused while the heat is above 0.9 of the trip
	// level (16.4 s of cooling) and allowed after; the cause clears with the switch-on.
	TEST_FUNCTION(switchOnRefusedWhileHot)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project project = mcbLoop(loadOrEmpty(kLibraryPath), 2, Keys::kCurveB, 4);
		Simulation simulation(compiled(project), 0.01);
		const double started = simulation.time();
		click(simulation, project, "F1.tripped", 0.01);
		const double tripped = runUntilTripped(simulation, project, "F1.tripped", 100, 0.01) - started;
		TEST_ASSERT_M(std::abs(tripped - tripTime(kMcbTimeConstant, 2)) < 0.02, std::to_string(tripped));
		TEST_COMPARE(cause(simulation, project, "F1.cause"), QString("thermal"));
		TEST_COMPARE_F(number(simulation, project, "F1.thermal"), 1.0, 1e-9);

		simulation.advance(10);
		click(simulation, project, "F1.tripped", 0.01);
		TEST_ASSERT(!flag(simulation, project, "F1.closed"));
		TEST_ASSERT(flag(simulation, project, "F1.tripped"));
		TEST_ASSERT(number(simulation, project, "F1.thermal") > 0.9);

		simulation.advance(10);
		TEST_ASSERT(number(simulation, project, "F1.thermal") < 0.9);
		click(simulation, project, "F1.tripped", 0.01);
		TEST_ASSERT(flag(simulation, project, "F1.closed"));
		TEST_ASSERT(!flag(simulation, project, "F1.tripped"));
		TEST_COMPARE(cause(simulation, project, "F1.cause"), QString());
		click(simulation, project, "F1.tripped", 0.01);	// a click switches it off again
		TEST_ASSERT(!flag(simulation, project, "F1.closed"));
		TEST_ASSERT(!flag(simulation, project, "F1.tripped"));
	}

	// An aux NO contact of F1 follows the MCB: it closes after the switch-on and opens after a trip.
	TEST_FUNCTION(auxContactFollows)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project project = mcbLoop(loadOrEmpty(kLibraryPath), 10, Keys::kCurveB, 1, true);
		Simulation simulation(compiled(project));
		simulation.advance(0.01);
		TEST_ASSERT(!flag(simulation, project, "F1.13.closed"));
		click(simulation, project, "F1.tripped");
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "F1.13.closed"));
		TEST_ASSERT(flag(simulation, project, "H2.on"));
		post(simulation, project, "S1.13", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "F1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "F1.13.closed"));
		TEST_ASSERT(!flag(simulation, project, "H2.on"));
	}

	// Pole currents in meshed wiring (D-053: the connections of a net share its current as equal conductances, a pole
	// and a drawn wire segment 1 each): from the junction at (6,4) to the one at (10,16) F1 is a path of 3 (F1, two
	// segments), F2 + F3 one of 5 (F2, F3, three segments), so of the lamp's 3 A F1 carries 5/8 and F2, F3 3/8 each;
	// the poles add up to the load current.
	TEST_FUNCTION(meshedPoleCurrents)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "supply", 2, 10, "G1" }, { "mcb1", 6, 6, "F1" }, { "mcb1", 10, 6, "F2" }, { "mcb1", 10, 12, "F3" },
			  { "lamp", 14, 18, "H1", { { Keys::kRatedVoltage, lampVoltage(3) } } } },
			{ { 2, 8, 2, 4 }, { 2, 4, 6, 4 }, { 6, 4, 10, 4 }, { 10, 8, 10, 10 }, { 6, 8, 6, 16 }, { 10, 14, 10, 16 }, { 6, 16, 10, 16 },
			  { 10, 16, 14, 16 }, { 14, 20, 14, 22 }, { 14, 22, 2, 22 }, { 2, 22, 2, 12 } });
		Simulation simulation(compiled(project));
		for (const char* device : { "F1.tripped", "F2.tripped", "F3.tripped" })
			post(simulation, project, device, Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		const double f1 = number(simulation, project, "F1.current");
		const double f2 = number(simulation, project, "F2.current");
		const double f3 = number(simulation, project, "F3.current");
		TEST_COMPARE_F(f1, 1.875, 1e-6);
		TEST_COMPARE_F(f2, 1.125, 1e-6);
		TEST_COMPARE_F(f3, 1.125, 1e-6);
		TEST_COMPARE_F(f1 + f2, 3.0, 1e-6);
		TEST_ASSERT(number(simulation, project, "F1.thermal") > number(simulation, project, "F2.thermal"));
	}

	// Pause When "any protection trip" (T-182) stops the run at the step where the MCB's `tripped` rises.
	TEST_FUNCTION(pauseWhenProtectionTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, mcbLoop(loadOrEmpty(kLibraryPath), 10, Keys::kCurveB, 1), dir,
															   QStringLiteral("mcb.csim")));
		TEST_ASSERT(session.run(QStringLiteral("sim.pauseWhen"), { { "protectionTrip", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		for (const bool down : { true, false })
		{
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "F1.switchManual" }, { "kind", "set" }, { "value", down } }).ok);
			TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		}
		TEST_ASSERT(session.run(QStringLiteral("query.signal"), { { "signal", "F1.closed" } }).data.toBool());
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "kind", "set" }, { "value", true } }).ok);
		const CommandResult paused = session.run(QStringLiteral("sim.advance"), { { "seconds", 1.0 } });
		TEST_ASSERT(paused.ok);
		TEST_ASSERT_M(paused.data.toDouble() > 0.2 && paused.data.toDouble() < 0.21, std::to_string(paused.data.toDouble()));
		TEST_ASSERT(session.run(QStringLiteral("query.signal"), { { "signal", "F1.tripped" } }).data.toBool());
		TEST_ASSERT(!session.run(QStringLiteral("query.signal"), { { "signal", "G1.tripped" } }).data.toBool());
		const QVariantMap listed = session.run(QStringLiteral("query.pauseWhen")).data.toMap();
		TEST_ASSERT(listed.contains("hit"));
	}

	// motor3yd at 400 V: in star (bridge U2-V2-W2) the line current is a third of delta (U1-W2, V1-U2, W1-V2), and
	// delta draws the rated 2.2 A; motor3 draws 2.2 A; a load share of 1.2 raises runtime.motorOverload.
	TEST_FUNCTION(starIsAThirdOfDelta)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace BehaviourTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project star = motorCircuit(library, "motor3yd", { 0, 1, 2 });
		Simulation inStar(compiled(star));
		inStar.advance(0.01);
		TEST_COMPARE(choice(inStar, star, "M1.mode"), QString("star"));
		const double starAmps = number(inStar, star, "M1.current");

		Project delta = motorCircuit(library, "motor3yd", { 0, 1, 2 });
		Definition* root = delta.definition(delta.root);
		root->remove(root->sheets().front().wires().back().id());	// the star bridge
		for (const WireAt& wire : std::vector<WireAt>{ { 14, 22, 14, 24 }, { 14, 24, 6, 24 }, { 6, 24, 6, 16 }, { 6, 16, 10, 16 }, { 10, 22, 10, 26 },
													   { 10, 26, 4, 26 }, { 4, 26, 4, 14 }, { 4, 14, 12, 14 }, { 12, 22, 12, 28 }, { 12, 28, 16, 28 },
													   { 16, 28, 16, 12 }, { 16, 12, 14, 12 } })
			root->addWire(root->sheets().front().id(), { {}, { QPoint(wire.x1, wire.y1), QPoint(wire.x2, wire.y2) } });
		Simulation inDelta(compiled(delta));
		inDelta.advance(0.01);
		TEST_COMPARE(choice(inDelta, delta, "M1.mode"), QString("delta"));
		const double deltaAmps = number(inDelta, delta, "M1.current");
		TEST_COMPARE_F(deltaAmps, 2.2, 0.022);
		TEST_ASSERT_M(std::abs(starAmps / deltaAmps - 1.0 / 3) <= 0.01 / 3, std::to_string(starAmps) + " / " + std::to_string(deltaAmps));
		TEST_ASSERT(inDelta.frame()->active.empty());

		const Project plain = motorCircuit(library, "motor3", { 0, 1, 2 });
		Simulation direct(compiled(plain));
		direct.advance(0.01);
		TEST_COMPARE_F(number(direct, plain, "M1.current"), 2.2, 0.022);

		Project heavy = motorCircuit(library, "motor3", { 0, 1, 2 });
		Definition* heavyRoot = heavy.definition(heavy.root);
		heavyRoot->instance(heavyRoot->sheets().front().instances().back().id())->parameters[Keys::kLoadFactor] = 1.2;
		Simulation overloaded(compiled(heavy));
		overloaded.advance(0.01);
		TEST_COMPARE_F(number(overloaded, heavy, "M1.current"), 2.64, 0.03);
		const std::vector<Diagnostic>& active = overloaded.frame()->active;
		TEST_ASSERT(active.size() == 1 && active.front().code == "runtime.motorOverload");
	}

	// The motor3yd of revision 2 (as the star-delta example embedded it until T-187: windingResistance 320 ohm, no rated
	// data; kept as the fixture stardelta-before-t187.csim) runs as before: star on 230 V windings, 230 / 320 A, no
	// overload warning.
	TEST_FUNCTION(oldMotorUnchanged)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace BehaviourTestHelpers;

		Project library = loadOrEmpty(kLibraryPath);
		const Project before = loadOrEmpty(QStringLiteral(CS_FIXTURES_DIR "/stardelta-before-t187.csim"));
		if (const Definition* embedded = before.definition(stableId("motor3yd")))
		{
			library.removeDefinition(embedded->id());
			library.addDefinition(*embedded);
		}
		const Definition* old = library.definition(stableId("motor3yd"));
		TEST_ASSERT(old && old->revision == 2 && old->parameter(Keys::kWindingResistance) && !old->parameter(Keys::kRatedCurrent));
		const Project project = motorCircuit(library, "motor3yd", { 0, 1, 2 });
		Simulation simulation(compiled(project));
		simulation.advance(0.01);
		TEST_ASSERT(flag(simulation, project, "M1.on"));
		TEST_COMPARE(choice(simulation, project, "M1.mode"), QString("star"));
		TEST_COMPARE_F(number(simulation, project, "M1.current"), 400 / std::sqrt(3.0) / 320, 0.002);
		TEST_ASSERT(simulation.frame()->active.empty());
	}

	// A circuit with the protection parts and the new motor saves and loads byte-identical.
	TEST_FUNCTION(roundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project project = buildCircuit(library, { { "mcb1", 2, 4, "F1" }, { "mcb1n", 8, 4, "F2" }, { "mcb3", 14, 4, "F3" },
														  { "mps3", 24, 4, "Q1", { { Keys::kCurrentSetting, 1.8 } } }, { "motor3", 26, 12, "M1" } },
											 {});
		const QByteArray written = writeProject(project);
		Project loaded;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, loaded, error), describe(error));
		TEST_ASSERT(writeProject(loaded) == written);
		for (const char* type : { "mcb1", "mcb1n", "mcb3", "mps3" })
		{
			const Definition* part = loaded.definition(stableId(type));
			TEST_ASSERT_M(part && part->behaviour == Keys::kProtection && part->drives == Keys::kClosed && part->category == QLatin1String("protection"), type);
		}
		const CompileResult compiledProject = compile(loaded, loaded.root);
		TEST_ASSERT(compiledProject.model != nullptr);
	}
};

TEST_INSTANTIATE(TST_protection);
