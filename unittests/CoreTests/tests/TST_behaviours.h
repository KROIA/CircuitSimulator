// @file TST_behaviours.h
// @brief Tests of the behaviours (02 section 1): coil thresholds, delays and timing, the relay buzzer, transformers,
// the transformer's secondary protection and undervoltage, the trip delay of DC and AC sources, the three-phase motor,
// contacts, and both examples running.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_simulation.h"
#include <array>

namespace BehaviourTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SimulationTestHelpers;

	// DC supply G1 at (2,10), a contact at (6,10) and a two-pin load at (10,10) in one loop (the geometry of loop()).
	inline Project loadLoop(const Project& library, const char* contact, const QString& contactTag, const PartAt& load,
							const std::vector<PartAt>& extra = {})
	{
		std::vector<PartAt> parts = { { "supply", 2, 10, "G1" }, { contact, 6, 10, contactTag }, load };
		parts.insert(parts.end(), extra.begin(), extra.end());
		return buildCircuit(library, parts, { { 2, 8, 6, 8 }, { 6, 12, 10, 12 }, { 10, 8, 10, 4 }, { 10, 4, 0, 4 }, { 0, 4, 0, 12 }, { 0, 12, 2, 12 } });
	}

	inline QString choice(const Simulation& simulation, const Project& project, const char* notation)
	{
		const std::optional<SignalValue> value = simulation.frame()->value(project, project.root, QString::fromLatin1(notation));
		const QString* text = value ? std::get_if<QString>(&*value) : nullptr;
		return text ? *text : QStringLiteral("<none>");
	}

	inline void press(Simulation& simulation, const Project& project, const char* part, double seconds)
	{
		post(simulation, project, part, Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(seconds);
		post(simulation, project, part, Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
	}

	// Mains 3~ X1 at (0,10) (L1 (2,6), L2 (2,8), L3 (2,10)) and a motor M1 at (12,20) with its line terminals at
	// (10,18), (12,18), (14,18). `lineOf[k]` is the phase (0..2) wired to terminal k, -1 for none. A Y/D motor gets
	// a star bridge U2-V2-W2.
	inline Project motorCircuit(const Project& library, const char* motor, const std::array<int, 3>& lineOf)
	{
		std::vector<WireAt> wires;
		for (int k = 0; k < 3; ++k)
		{
			if (lineOf[std::size_t(k)] < 0)
				continue;
			const int y = 6 + 2 * lineOf[std::size_t(k)];
			const int x = 10 + 2 * k;
			wires.push_back({ 2, y, x, y });
			wires.push_back({ x, y, x, 18 });
		}
		if (QLatin1String(motor) == QLatin1String("motor3yd"))
			wires.push_back({ 10, 22, 14, 22 });
		return buildCircuit(library, { { "grid3", 0, 10, "X1" }, { motor, 12, 20, "M1" } }, wires);
	}

	// Mains 1~ X1 at (0,10) feeding a 230/24 V transformer T1 at (11,10): 1U1 (10,7), 1U2 (12,7), 2U1 (10,13), 2U2 (12,13).
	inline std::vector<WireAt> transformerFeed()
	{
		return { { 2, 8, 4, 8 }, { 4, 8, 4, 4 }, { 4, 4, 10, 4 }, { 10, 4, 10, 7 }, { 2, 10, 6, 10 }, { 6, 10, 6, 2 }, { 6, 2, 12, 2 }, { 12, 2, 12, 7 } };
	}
}

class TST_behaviours : public UnitTest::Test
{
	TEST_CLASS(TST_behaviours)
public:
	TST_behaviours()
		: Test("TST_behaviours")
	{
		ADD_TEST(TST_behaviours::coilThresholds);
		ADD_TEST(TST_behaviours::coilDelays);
		ADD_TEST(TST_behaviours::onDelayTimer);
		ADD_TEST(TST_behaviours::offDelayTimer);
		ADD_TEST(TST_behaviours::relayBuzzer);
		ADD_TEST(TST_behaviours::transformer1);
		ADD_TEST(TST_behaviours::transformer3);
		ADD_TEST(TST_behaviours::shortedSecondaryTrips);
		ADD_TEST(TST_behaviours::transformerUndervoltage);
		ADD_TEST(TST_behaviours::sourceTripDelay);
		ADD_TEST(TST_behaviours::acGridTripDelay);
		ADD_TEST(TST_behaviours::motor3);
		ADD_TEST(TST_behaviours::contacts);
		ADD_TEST(TST_behaviours::latchExample);
		ADD_TEST(TST_behaviours::starDeltaExample);
	}

private:
	// K1 (24 V, 4 W: 144 ohm) behind H1 (96 ohm) gets 0.6 x 24 V: below the pull-in threshold (0.7), above the
	// drop-out threshold (0.5). S2 bridges H1.
	TEST_FUNCTION(coilThresholds)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "supply", 2, 10, "G1" }, { "lamp", 6, 6, "H1", { { Keys::kRatedVoltage, std::sqrt(288.0) } } }, { "sw_no", 8, 6, "S2" },
			  { "coil", 12, 10, "K1" } },
			{ { 2, 8, 2, 4 }, { 2, 4, 6, 4 }, { 6, 4, 8, 4 }, { 6, 8, 8, 8 }, { 8, 8, 12, 8 }, { 12, 12, 2, 12 } });
		Simulation simulation(compiled(project));
		simulation.advance(0.050);
		TEST_COMPARE_F(number(simulation, project, "K1.A1") - number(simulation, project, "K1.A2"), 14.4, 0.01);
		TEST_ASSERT(!flag(simulation, project, "K1.on"));

		post(simulation, project, "S2.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.050);
		TEST_ASSERT(flag(simulation, project, "K1.on"));
		TEST_ASSERT(flag(simulation, project, "K1.output"));

		// Back to 0.6 x rated: held (hysteresis).
		post(simulation, project, "S2.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.050);
		TEST_ASSERT(!flag(simulation, project, "S2.closed"));
		TEST_ASSERT(flag(simulation, project, "K1.on"));
		TEST_ASSERT(flag(simulation, project, "K1.output"));
	}

	// Pull-in delay 15 ms, drop-out delay 10 ms (library defaults); the device follows the output.
	TEST_FUNCTION(coilDelays)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project project = loadLoop(loadOrEmpty(kLibraryPath), "sw_no", "S1", { "coil", 10, 10, "K1" });
		Simulation simulation(compiled(project));
		simulation.advance(0.002);
		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "K1.on"));
		TEST_ASSERT(!flag(simulation, project, "K1.output"));
		simulation.advance(0.014);
		TEST_ASSERT(!flag(simulation, project, "K1.output"));
		simulation.advance(0.001);	// 15 ms after the voltage came
		TEST_ASSERT(flag(simulation, project, "K1.output"));
		TEST_ASSERT(flag(simulation, project, "K1.actuated"));
		TEST_COMPARE_F(number(simulation, project, "K1.progress"), 0.0, 1e-12);

		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "K1.on"));
		TEST_ASSERT(flag(simulation, project, "K1.output"));
		simulation.advance(0.009);
		TEST_ASSERT(flag(simulation, project, "K1.output"));
		simulation.advance(0.001);	// 10 ms after the voltage went
		TEST_ASSERT(!flag(simulation, project, "K1.output"));
		TEST_ASSERT(!flag(simulation, project, "K1.actuated"));
	}

	TEST_FUNCTION(onDelayTimer)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project project = loadLoop(loadOrEmpty(kLibraryPath), "sw_no", "S1", { "ton", 10, 10, "T1", { { Keys::kPreset, 0.2 } } });
		Simulation simulation(compiled(project));
		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.115);	// armature after 15 ms, then 100 ms of 200
		TEST_ASSERT(flag(simulation, project, "T1.on"));
		TEST_ASSERT(!flag(simulation, project, "T1.output"));
		TEST_COMPARE_F(number(simulation, project, "T1.progress"), 0.5, 1e-9);
		simulation.advance(0.100);
		TEST_ASSERT(!flag(simulation, project, "T1.output"));
		simulation.advance(0.001);	// 15 ms + 200 ms
		TEST_ASSERT(flag(simulation, project, "T1.output"));
		TEST_COMPARE_F(number(simulation, project, "T1.progress"), 1.0, 1e-9);

		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.010);
		TEST_ASSERT(flag(simulation, project, "T1.output"));
		simulation.advance(0.001);	// drop-out delay, no timing on release
		TEST_ASSERT(!flag(simulation, project, "T1.output"));
		TEST_COMPARE_F(number(simulation, project, "T1.progress"), 0.0, 1e-12);
	}

	TEST_FUNCTION(offDelayTimer)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project project = loadLoop(loadOrEmpty(kLibraryPath), "sw_no", "S1", { "tof", 10, 10, "T1", { { Keys::kPreset, 0.2 } } });
		Simulation simulation(compiled(project));
		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.015);
		TEST_ASSERT(!flag(simulation, project, "T1.output"));
		simulation.advance(0.001);	// pull-in delay, no timing on energising
		TEST_ASSERT(flag(simulation, project, "T1.output"));
		simulation.advance(0.050);

		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.110);	// drop-out after 10 ms, then 100 ms of 200
		TEST_ASSERT(!flag(simulation, project, "T1.on"));
		TEST_ASSERT(flag(simulation, project, "T1.output"));
		TEST_COMPARE_F(number(simulation, project, "T1.progress"), 0.5, 1e-9);
		simulation.advance(0.100);
		TEST_ASSERT(flag(simulation, project, "T1.output"));
		simulation.advance(0.001);	// 10 ms + 200 ms
		TEST_ASSERT(!flag(simulation, project, "T1.output"));
		TEST_COMPARE_F(number(simulation, project, "T1.progress"), 0.0, 1e-12);
	}

	// K1 fed through its own NC contact: it pulls in after 15 ms, opens its contact one step later, drops out
	// 10 ms after that and closes the contact one step later again. The output is high for 10 + 1 steps and
	// low for 15 + 1 steps: a 27 ms period.
	TEST_FUNCTION(relayBuzzer)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project project = loadLoop(loadOrEmpty(kLibraryPath), "nc", "K1", { "coil", 10, 10, "K1" });
		Simulation simulation(compiled(project));
		std::vector<int> rising;
		std::vector<int> falling;
		bool last = false;
		for (int step = 0; step < 300; ++step)
		{
			simulation.advance(0.001);
			const bool output = flag(simulation, project, "K1.output");
			if (output != last)
				(output ? rising : falling).push_back(step);
			last = output;
		}
		TEST_ASSERT(rising.size() >= 10);
		TEST_ASSERT(!rising.empty() && rising.front() == 15);
		bool periodic = rising.size() >= 2 && falling.size() >= 2;
		for (std::size_t k = 0; k + 1 < rising.size() && k < falling.size(); ++k)
			periodic = periodic && falling[k] - rising[k] == 11 && rising[k + 1] - rising[k] == 27;
		TEST_ASSERT(periodic);
		TEST_COMPARE(simulation.frame()->log.size(), std::size_t(0));
	}

	TEST_FUNCTION(transformer1)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		// Secondary: 2U1 (10,13) - H1 X1 (10,15), H1 X2 (10,19) - 2U2 (12,13).
		std::vector<WireAt> wires = transformerFeed();
		wires.insert(wires.end(), { { 10, 13, 10, 15 }, { 10, 19, 12, 19 }, { 12, 19, 12, 13 } });
		const Project project = buildCircuit(loadOrEmpty(kLibraryPath), { { "grid1", 0, 10, "X1" }, { "tr1", 11, 10, "T1" }, { "lamp", 10, 17, "H1" } }, wires);
		Simulation simulation(compiled(project));
		simulation.advance(0.002);
		// The secondary is anchored at 2U2 and carries no GMIN (I-002): its pins read 24 V and 0 V against the reference.
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_COMPARE_F(number(simulation, project, "H1.X1"), 24.0, 0.24);
		TEST_COMPARE_F(number(simulation, project, "H1.X2"), 0.0, 0.24);
		TEST_COMPARE_F(number(simulation, project, "T1.2U1") - number(simulation, project, "T1.2U2"), 24.0, 0.24);
		TEST_COMPARE_F(number(simulation, project, "H1.X1.i"), 0.125, 1e-4);		// 24 V / 192 ohm; AC readings are RMS magnitudes
		TEST_COMPARE_F(number(simulation, project, "T1.1U1.i"), 3.0 / 230, 1e-5);	// 3 W from the primary
		TEST_COMPARE_F(number(simulation, project, "T1.2U1.i"), 0.125, 1e-4);
		TEST_COMPARE(label(simulation, project, "H1.X2"), QString("N"));
		TEST_ASSERT(!flag(simulation, project, "T1.tripped"));
	}

	// Yyn 400/400 V: a 400 V lamp between 2U and 2V gets the line voltage; a 230 V lamp between 2U and 2N alone gets
	// the phase voltage, as the primary star is tied to the earthed N (I-002).
	TEST_FUNCTION(transformer3)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		// tr3 T1 at (20,10): 1U (18,7), 1V (20,7), 1W (22,7), 2U (17,13), 2V (19,13); H1 at (17,17).
		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "grid3", 0, 10, "X1" }, { "tr3", 20, 10, "T1" }, { "lamp", 17, 17, "H1", { { Keys::kRatedVoltage, 400.0 } } } },
			{ { 2, 6, 18, 6 }, { 18, 6, 18, 7 }, { 2, 8, 4, 8 }, { 4, 8, 4, 4 }, { 4, 4, 20, 4 }, { 20, 4, 20, 7 }, { 2, 10, 6, 10 }, { 6, 10, 6, 2 },
			  { 6, 2, 22, 2 }, { 22, 2, 22, 7 }, { 17, 13, 17, 15 }, { 17, 19, 19, 19 }, { 19, 19, 19, 13 } });
		Simulation simulation(compiled(project));
		simulation.advance(0.002);
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_COMPARE_F(number(simulation, project, "H1.X1.i"), 3.0 / 400, 1e-5);	// 400 V / (400^2 / 3 W)
		TEST_COMPARE(label(simulation, project, "T1.2N"), QString("N"));
		TEST_ASSERT(simulation.frame()->log.empty());

		// 2N (23,13) - H1 X2 (17,19): the single load between 2U and 2N.
		const Project phase = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "grid3", 0, 10, "X1" }, { "tr3", 20, 10, "T1" }, { "lamp", 17, 17, "H1", { { Keys::kRatedVoltage, 230.0 } } } },
			{ { 2, 6, 18, 6 }, { 18, 6, 18, 7 }, { 2, 8, 4, 8 }, { 4, 8, 4, 4 }, { 4, 4, 20, 4 }, { 20, 4, 20, 7 }, { 2, 10, 6, 10 }, { 6, 10, 6, 2 },
			  { 6, 2, 22, 2 }, { 22, 2, 22, 7 }, { 17, 13, 17, 15 }, { 17, 19, 23, 19 }, { 23, 19, 23, 13 } });
		Simulation single(compiled(phase));
		single.advance(0.002);
		TEST_ASSERT(flag(single, phase, "H1.on"));
		TEST_COMPARE_F(number(single, phase, "H1.X1"), 230.0, 2.3);	// 400 V / sqrt(3)
		TEST_COMPARE_F(number(single, phase, "H1.X2"), 0.0, 2.3);
		TEST_COMPARE_F(number(single, phase, "H1.X1.i"), number(single, phase, "H1.X1") * 3.0 / (230.0 * 230.0), 1e-5);
		TEST_ASSERT(!flag(single, phase, "H1.warning"));
		TEST_ASSERT(single.frame()->log.empty() && single.frame()->active.empty());
	}

	// A 230/24 V secondary shorted through 10 wire segments: the ideal wires loop the secondary, so it draws through
	// its fault resistance (0.1 ohm, D-053): 240 A on the secondary, only 25 A on the primary, so the mains stay on
	// and the transformer itself trips after the default 10 ms.
	// tr1 and tr3 declare no `tripDelay` by design (T-027): the web app's transformer never trips (only voltage
	// sources and earth ties are checked against I_SHORT, latched at once), so there is no reference for a delay.
	TEST_FUNCTION(shortedSecondaryTrips)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const char* transformer : { "tr1", "tr3" })
		{
			const Definition* part = library.definition(stableId(transformer));
			TEST_ASSERT_M(part && !part->parameter(Keys::kTripDelay), transformer);
		}

		std::vector<WireAt> wires = transformerFeed();
		const std::vector<QPoint> chain = { { 10, 13 }, { 10, 14 }, { 10, 15 }, { 10, 16 }, { 10, 17 }, { 11, 17 },
											{ 12, 17 }, { 12, 16 }, { 12, 15 }, { 12, 14 }, { 12, 13 } };
		for (std::size_t k = 1; k < chain.size(); ++k)
			wires.push_back({ chain[k - 1].x(), chain[k - 1].y(), chain[k].x(), chain[k].y() });
		const Project project = buildCircuit(loadOrEmpty(kLibraryPath), { { "grid1", 0, 10, "X1" }, { "tr1", 11, 10, "T1" } }, wires);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		Simulation simulation(model);
		simulation.advance(0.005);
		const double secondary = number(simulation, project, "T1.2U1.i");
		TEST_ASSERT_M(secondary > 200 && secondary < 245, std::to_string(secondary));
		const double primary = number(simulation, project, "X1.L.i");
		TEST_ASSERT_M(primary > 20 && primary < 50, std::to_string(primary));
		TEST_ASSERT(!flag(simulation, project, "T1.tripped"));
		simulation.advance(0.005);
		TEST_ASSERT(flag(simulation, project, "T1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "X1.tripped"));

		const std::shared_ptr<const Frame> frame = simulation.frame();
		std::set<std::tuple<int, int, int, int>> marked;
		for (int segment : frame->overCurrentSegments)
		{
			const RuntimeModel::WireSegment& piece = model->segments[std::size_t(segment)];
			marked.insert({ piece.from.x(), piece.from.y(), piece.to.x(), piece.to.y() });
		}
		std::set<std::tuple<int, int, int, int>> shorted;
		for (std::size_t k = 1; k < chain.size(); ++k)
			shorted.insert({ chain[k - 1].x(), chain[k - 1].y(), chain[k].x(), chain[k].y() });
		TEST_ASSERT(marked == shorted);
		TEST_COMPARE(count(*frame, LogEntry::Kind::Event, "runtime.shortCircuit"), 1);
		TEST_ASSERT(!frame->log.empty() && frame->log.back().diagnostic.locations.front().element == partOf(project, "T1.tripped").back());

		// Tripped, the secondary is dead; reset with the short still there trips again.
		simulation.advance(0.005);
		TEST_COMPARE_F(number(simulation, project, "T1.2U1.i"), 0.0, 1e-6);
		post(simulation, project, "T1.tripped", Keys::kReset, Stimulus::Kind::SetInput, true);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "T1.tripped"));
		TEST_ASSERT(simulation.frame()->overCurrentSegments.empty());
		simulation.advance(0.009);
		TEST_ASSERT(flag(simulation, project, "T1.tripped"));
		TEST_COMPARE(count(*simulation.frame(), LogEntry::Kind::Event, "runtime.shortCircuit"), 2);
	}

	// The trip delay is the source's `tripDelay` parameter: 10 ms in the library, 20 ms when the part says so.
	TEST_FUNCTION(sourceTripDelay)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		// Supply G1 at (2,10) shorted: L+ (2,8) - (4,8) - (4,12) - M (2,12).
		Project project = buildCircuit(loadOrEmpty(kLibraryPath), { { "supply", 2, 10, "G1" } }, { { 2, 8, 4, 8 }, { 4, 8, 4, 12 }, { 4, 12, 2, 12 } });
		for (const double delay : { 0.010, 0.020 })
		{
			for (const auto& entry : project.definitions())
				for (ParameterDecl& decl : project.definition(entry.first)->parameters)
					if (decl.key == Keys::kTripDelay)
						decl.defaultValue = delay;
			Simulation simulation(compiled(project));
			simulation.advance(delay - 0.0015);
			TEST_ASSERT_M(!flag(simulation, project, "G1.tripped"), std::to_string(delay));
			simulation.advance(0.003);
			TEST_ASSERT_M(flag(simulation, project, "G1.tripped"), std::to_string(delay));
		}
	}

	// AC grids take the same `tripDelay` parameter: set to 20 ms, a short L-N on mains 1~ and L1-L2 on mains 3~ trips
	// only after 20 ms (the library default is 10 ms).
	TEST_FUNCTION(acGridTripDelay)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const double delay = 0.020;
		const struct
		{
			const char* grid;
			std::vector<WireAt> shortWires;
		} cases[] = {
			{ "grid1", { { 2, 8, 4, 8 }, { 4, 8, 4, 10 }, { 4, 10, 2, 10 } } },	// L (2,8) - N (2,10)
			{ "grid3", { { 2, 6, 4, 6 }, { 4, 6, 4, 8 }, { 4, 8, 2, 8 } } },	// L1 (2,6) - L2 (2,8)
		};
		for (const auto& test : cases)
		{
			const Definition* part = library.definition(stableId(test.grid));
			const ParameterDecl* decl = part ? part->parameter(Keys::kTripDelay) : nullptr;
			TEST_ASSERT_M(decl && std::get<double>(decl->defaultValue) < delay, test.grid);
			// tripDelay is read-only on the instance: the part's default says 20 ms.
			Project project = buildCircuit(library, { { test.grid, 0, 10, "X1" } }, test.shortWires);
			for (ParameterDecl& changed : project.definition(stableId(test.grid))->parameters)
				if (changed.key == Keys::kTripDelay)
					changed.defaultValue = delay;
			Simulation simulation(compiled(project));
			simulation.advance(delay - 0.0015);
			TEST_ASSERT_M(!flag(simulation, project, "X1.tripped"), test.grid);
			simulation.advance(0.003);
			TEST_ASSERT_M(flag(simulation, project, "X1.tripped"), test.grid);
			TEST_COMPARE(count(*simulation.frame(), LogEntry::Kind::Event, "runtime.shortCircuit"), 1);
		}
	}

	// Primary voltage below the rating: an ideal transformer passes 230 V x 24 / rated to the secondary, and the 24 V
	// lamp lights from 0.7 x 24 = 16.8 V, as the web app (X ratio vp / vs, lamp on at v >= 0.7 x volt).
	TEST_FUNCTION(transformerUndervoltage)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		std::vector<WireAt> wires = transformerFeed();
		wires.insert(wires.end(), { { 10, 13, 10, 15 }, { 10, 19, 12, 19 }, { 12, 19, 12, 13 } });
		const struct
		{
			double rated;	// primary rating of T1 (V)
			bool on;
		} cases[] = { { 230.0, true }, { 320.0, true }, { 340.0, false }, { 400.0, false } };	// 24, 17.25, 16.2, 13.8 V
		for (const auto& test : cases)
		{
			const std::string name = std::to_string(test.rated);
			const Project project = buildCircuit(library,
				{ { "grid1", 0, 10, "X1" }, { "tr1", 11, 10, "T1", { { Keys::kPrimaryVoltage, test.rated } } }, { "lamp", 10, 17, "H1" } }, wires);
			Simulation simulation(compiled(project));
			simulation.advance(0.005);
			const double volts = number(simulation, project, "H1.X1") - number(simulation, project, "H1.X2");
			TEST_ASSERT_M(std::abs(volts - 230.0 * 24.0 / test.rated) <= 0.01 * 24.0, name + ": " + std::to_string(volts));
			TEST_ASSERT_M(flag(simulation, project, "H1.on") == test.on, name);
			TEST_ASSERT_M(!flag(simulation, project, "H1.warning") && !flag(simulation, project, "T1.tripped"), name);
		}
	}

	TEST_FUNCTION(motor3)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		struct Case
		{
			const char* motor;
			std::array<int, 3> lineOf;
			bool on;
			double speed;
			const char* mode;
			bool warning;
		};
		const Case cases[] = {
			{ "motor3yd", { 0, 1, 2 }, true, 1, "star", false },	// star on 230 V windings
			{ "motor3yd", { 1, 0, 2 }, true, -1, "star", false },	// L1 and L2 swapped: reverse
			{ "motor3yd", { 0, 1, -1 }, false, 0, "", true },		// L3 missing
			{ "motor3", { 0, 1, 2 }, true, 1, "", false },			// no Y/D terminals: no mode
			{ "motor3", { 0, 1, -1 }, false, 0, "", true },			// L3 missing on the delta inside (I-002)
			{ "motor3", { 2, -1, 0 }, false, 0, "", true },			// L2 missing
		};
		for (const Case& test : cases)
		{
			const Project project = motorCircuit(library, test.motor, test.lineOf);
			Simulation simulation(compiled(project));
			simulation.advance(0.002);
			const std::string name = std::string(test.motor) + " " + std::to_string(test.lineOf[0]) + std::to_string(test.lineOf[1]);
			TEST_ASSERT_M(flag(simulation, project, "M1.on") == test.on, name);
			TEST_ASSERT_M(number(simulation, project, "M1.speed") == test.speed, name);
			TEST_ASSERT_M(choice(simulation, project, "M1.mode") == QLatin1String(test.mode), name);
			TEST_ASSERT_M(flag(simulation, project, "M1.warning") == test.warning, name);
			const std::vector<Diagnostic>& active = simulation.frame()->active;
			TEST_ASSERT_M(active.size() == (test.warning ? 1u : 0u) && (!test.warning || active.front().code == "runtime.phaseMissing"), name);
		}
	}

	// Pushbutton S1 (1-2) drives device S1; aux NC contact S1 (3-4: a hand-operated device numbers in order, T-216) follows;
	// switch S2 is NC.
	TEST_FUNCTION(contacts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project project = buildCircuit(loadOrEmpty(kLibraryPath), { { "pb_no", 20, 10, "S1" }, { "nc", 24, 10, "S1" }, { "sw_nc", 28, 10, "S2" } }, {});
		Simulation simulation(compiled(project));
		simulation.advance(0.002);
		TEST_ASSERT(!flag(simulation, project, "S1.1.closed"));
		TEST_ASSERT(flag(simulation, project, "S1.3.closed"));
		TEST_ASSERT(flag(simulation, project, "S2.closed"));

		post(simulation, project, "S1.1.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "S1.1.closed"));
		TEST_ASSERT(flag(simulation, project, "S1.actuated"));
		TEST_ASSERT(flag(simulation, project, "S1.3.closed"));		// follows one step later
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "S1.3.closed"));
		post(simulation, project, "S1.1.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "S1.1.closed"));	// opens in the same step (web-app parity)
		TEST_ASSERT(!flag(simulation, project, "S1.actuated"));
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "S1.3.closed"));

		// switchManual of the aux contact (a key on a relay contact) operates only that contact.
		post(simulation, project, "S1.3.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(0.002);
		TEST_ASSERT(!flag(simulation, project, "S1.3.closed"));
		TEST_ASSERT(!flag(simulation, project, "S1.1.closed"));
		TEST_ASSERT(!flag(simulation, project, "S1.actuated"));

		// A switch flips on every toggle, in the step it is applied.
		post(simulation, project, "S2.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "S2.closed"));
		TEST_ASSERT(flag(simulation, project, "S2.actuated"));
		post(simulation, project, "S2.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "S2.closed"));
	}

	// The web app's latch: S2 starts K1, which holds itself and runs M1; T1 lights H1 3 s later; S1 stops.
	TEST_FUNCTION(latchExample)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		Simulation simulation(compiled(project));
		simulation.advance(0.050);
		TEST_ASSERT(!flag(simulation, project, "K1.on") && !flag(simulation, project, "M1.on"));

		press(simulation, project, "S2.closed", 0.050);
		simulation.advance(0.100);
		TEST_ASSERT(!flag(simulation, project, "S2.closed"));
		TEST_ASSERT(flag(simulation, project, "K1.output"));		// latched
		TEST_ASSERT(flag(simulation, project, "M1.on"));
		TEST_ASSERT(flag(simulation, project, "T1.on"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		simulation.advance(1.0);
		TEST_ASSERT(flag(simulation, project, "K1.output"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		const double progress = number(simulation, project, "T1.progress");
		TEST_ASSERT_M(progress > 0.3 && progress < 0.5, std::to_string(progress));
		simulation.advance(2.0);
		TEST_ASSERT(flag(simulation, project, "T1.output"));
		TEST_ASSERT(flag(simulation, project, "H1.on"));

		press(simulation, project, "S1.closed", 0.050);
		simulation.advance(0.100);
		TEST_ASSERT(!flag(simulation, project, "K1.output"));		// released
		TEST_ASSERT(!flag(simulation, project, "M1.on"));
		TEST_ASSERT(!flag(simulation, project, "T1.output"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		simulation.advance(0.500);
		TEST_ASSERT(!flag(simulation, project, "K1.output"));
		TEST_ASSERT(simulation.frame()->log.empty());
	}

	// The web app's star-delta starter: S1 starts K1 + K2 (star); after T1's 3 s K2 drops, K3 pulls in (delta).
	TEST_FUNCTION(starDeltaExample)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;

		const Project project = loadOrEmpty(kStarDeltaPath);
		Simulation simulation(compiled(project));
		simulation.advance(0.050);
		TEST_ASSERT(!flag(simulation, project, "M1.on"));

		press(simulation, project, "S1.closed", 0.050);
		simulation.advance(0.200);
		TEST_ASSERT(flag(simulation, project, "K1.output"));
		TEST_ASSERT(flag(simulation, project, "K2.output"));
		TEST_ASSERT(!flag(simulation, project, "K3.output"));
		TEST_ASSERT(flag(simulation, project, "M1.on"));
		TEST_COMPARE(choice(simulation, project, "M1.mode"), QString("star"));
		TEST_COMPARE_F(number(simulation, project, "M1.speed"), 1.0, 1e-12);

		simulation.advance(3.0);
		TEST_ASSERT(flag(simulation, project, "T1.output"));
		TEST_ASSERT(!flag(simulation, project, "K2.output"));
		TEST_ASSERT(flag(simulation, project, "K3.output"));
		TEST_ASSERT(flag(simulation, project, "M1.on"));
		TEST_COMPARE(choice(simulation, project, "M1.mode"), QString("delta"));
		TEST_ASSERT(!flag(simulation, project, "X1.tripped") && !flag(simulation, project, "G1.tripped"));

		press(simulation, project, "S0.closed", 0.050);
		simulation.advance(0.100);
		TEST_ASSERT(!flag(simulation, project, "K1.output") && !flag(simulation, project, "K3.output"));
		TEST_ASSERT(!flag(simulation, project, "M1.on"));
		TEST_ASSERT(simulation.frame()->log.empty());
	}
};

TEST_INSTANTIATE(TST_behaviours);
