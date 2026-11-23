// @file TST_idealWires.h
// @brief Ideal wires and contacts (T-130, D-053): one solver node per net, so how the wires are drawn changes no
// voltage and no pin current; the display currents of the wire segments and contacts are derived after the solve
// (parallel paths split evenly); a source looped by ideal connections trips through its fault resistance. DC and AC.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_simulation.h"
#include <set>

namespace IdealWireTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SimulationTestHelpers;

	inline NetworkSolver::Value potentialAt(const Simulation& simulation, const Project& project, const char* pin)
	{
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const int node = frame->model->node(partOf(project, pin), refOf(project, pin).pin);
		return node >= 0 ? frame->electrical->nodes[std::size_t(node)] : NetworkSolver::Value{ std::nan(""), {} };
	}

	// Current into pin `k` (declared order) of the part a notation names.
	inline NetworkSolver::Value pinCurrentAt(const Simulation& simulation, const Project& project, const char* part, std::size_t k)
	{
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const int component = frame->model->component(partOf(project, part));
		if (component < 0 || k >= frame->electrical->pinCurrents[std::size_t(component)].size())
			return { std::nan(""), {} };
		return frame->electrical->pinCurrents[std::size_t(component)][k];
	}

	inline NetworkSolver::Value pinCurrent(const Simulation& simulation, const Project& project, const char* pin)
	{
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const int component = frame->model->component(partOf(project, pin));
		if (component < 0)
			return { std::nan(""), {} };
		const std::vector<Id>& pins = frame->model->components[std::size_t(component)].pins;
		return pinCurrentAt(simulation, project, pin, std::size_t(std::find(pins.begin(), pins.end(), refOf(project, pin).pin) - pins.begin()));
	}

	// RMS voltage between two pins.
	inline double across(const Simulation& simulation, const Project& project, const char* a, const char* b)
	{
		const NetworkSolver::Value va = potentialAt(simulation, project, a);
		const NetworkSolver::Value vb = potentialAt(simulation, project, b);
		return std::hypot(va.dc - vb.dc, std::abs(va.ac - vb.ac));
	}

	inline bool same(const NetworkSolver::Value& a, const NetworkSolver::Value& b, double tolerance)
	{
		return std::abs(a.dc - b.dc) <= tolerance && std::abs(a.ac - b.ac) <= tolerance;
	}

	inline double magnitude(const NetworkSolver::Value& value)
	{
		return std::hypot(value.dc, std::abs(value.ac));
	}

	// Sum over all wire segments of |current| x length: the same circuit drawn differently has the same total.
	inline double totalFlow(const Simulation& simulation)
	{
		const std::shared_ptr<const Frame> frame = simulation.frame();
		double total = 0;
		for (std::size_t k = 0; k < frame->model->segments.size(); ++k)
		{
			const RuntimeModel::WireSegment& segment = frame->model->segments[k];
			const QPoint along = segment.to - segment.from;
			total += magnitude(frame->electrical->currents[k]) * std::hypot(along.x(), along.y());
		}
		return total;
	}

	// The straight (horizontal or vertical) wire from (x1, y1) to (x2, y2) drawn as one wire per grid step.
	inline std::vector<WireAt> split(const WireAt& wire)
	{
		const int steps = std::abs(wire.x2 - wire.x1) + std::abs(wire.y2 - wire.y1);
		const int dx = (wire.x2 - wire.x1) / steps;
		const int dy = (wire.y2 - wire.y1) / steps;
		std::vector<WireAt> result;
		for (int k = 0; k < steps; ++k)
			result.push_back({ wire.x1 + dx * k, wire.y1 + dy * k, wire.x1 + dx * (k + 1), wire.y1 + dy * (k + 1) });
		return result;
	}

	inline std::vector<WireAt> splitAll(const std::vector<WireAt>& wires)
	{
		std::vector<WireAt> result;
		for (const WireAt& wire : wires)
		{
			const std::vector<WireAt> parts = split(wire);
			result.insert(result.end(), parts.begin(), parts.end());
		}
		return result;
	}

	// One circuit per supply: the source, a lamp at (10,10) (X1 (10,8), X2 (10,12)) and the wires between them.
	struct Supplied
	{
		const char* name;
		PartAt source;
		const char* plus;
		const char* minus;
		double volts;
		std::map<QString, ParameterValue> lamp;
		std::vector<WireAt> wires;		// the first one feeds the lamp's X1, the others return from X2
		WireAt shorting;				// across the source
	};

	inline std::vector<Supplied> supplies()
	{
		const std::map<QString, ParameterValue> rated230 = { { Keys::kRatedVoltage, 230.0 } };
		return {
			// DC supply G1 at (2,10): L+ (2,8), M (2,12).
			{ "dc", { "supply", 2, 10, "G1" }, "G1.L+", "G1.M", 24.0, {}, { { 2, 8, 10, 8 }, { 2, 12, 6, 12 }, { 6, 12, 10, 12 } }, { 2, 8, 2, 12 } },
			// Mains 1~ G1 at (0,10): L (2,8), N (2,10), PE (2,12); N reaches the lamp round (6,10)-(6,14)-(10,14).
			{ "ac", { "grid1", 0, 10, "G1" }, "G1.L", "G1.N", 230.0, rated230,
			  { { 2, 8, 10, 8 }, { 2, 10, 6, 10 }, { 6, 10, 6, 14 }, { 6, 14, 10, 14 }, { 10, 14, 10, 12 } }, { 2, 8, 2, 10 } },
		};
	}
}

class TST_idealWires : public UnitTest::Test
{
	TEST_CLASS(TST_idealWires)
public:
	TST_idealWires()
		: Test("TST_idealWires")
	{
		ADD_TEST(TST_idealWires::segmentationIndependence);
		ADD_TEST(TST_idealWires::parallelWiresSplitEvenly);
		ADD_TEST(TST_idealWires::parallelContactsSplitEvenly);
		ADD_TEST(TST_idealWires::shortedSourceTrips);
	}

private:
	// The same circuit drawn with one wire per stretch and with every wire cut at every grid point gives identical
	// node voltages, pin currents and total flow; the lamp gets the full source voltage (no wire drop), and every
	// piece in series carries the lamp current.
	TEST_FUNCTION(segmentationIndependence)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace IdealWireTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const Supplied& supply : supplies())
		{
			const std::string name = supply.name;
			const Project merged = buildCircuit(library, { supply.source, { "lamp", 10, 10, "H1", supply.lamp } }, supply.wires);
			const std::vector<WireAt> pieces = splitAll(supply.wires);
			const Project cut = buildCircuit(library, { supply.source, { "lamp", 10, 10, "H1", supply.lamp } }, pieces);
			const std::shared_ptr<const RuntimeModel> cutModel = compiled(cut);
			TEST_ASSERT_M(cutModel && cutModel->segments.size() == pieces.size(), name);
			if (!cutModel)
				continue;
			Simulation one(compiled(merged));
			Simulation many(cutModel);
			one.advance(0.002);
			many.advance(0.002);
			TEST_ASSERT_M(flag(one, merged, "H1.on") && flag(many, cut, "H1.on"), name);
			for (const char* pin : { supply.plus, supply.minus, "H1.X1", "H1.X2" })
			{
				TEST_ASSERT_M(same(potentialAt(one, merged, pin), potentialAt(many, cut, pin), 1e-9), name + " " + pin);
				TEST_ASSERT_M(same(pinCurrent(one, merged, pin), pinCurrent(many, cut, pin), 1e-12), name + " " + pin + ".i");
			}
			TEST_COMPARE_F(across(one, merged, "H1.X1", "H1.X2"), supply.volts, 1e-6);
			TEST_COMPARE_F(totalFlow(one), totalFlow(many), 1e-9);
			const double lamp = magnitude(pinCurrent(many, cut, "H1.X1"));
			TEST_ASSERT_M(lamp > 0.001, name);
			const std::shared_ptr<const Frame> frame = many.frame();
			for (std::size_t k = 0; k < cutModel->segments.size(); ++k)
				TEST_ASSERT_M(std::abs(magnitude(frame->electrical->currents[k]) - lamp) < 1e-9, name + " segment " + std::to_string(k));
		}
	}

	// Two wire paths between (4,8) and (8,8) with the same number of drawn segments, one above and one below the
	// rail: each carries half the lamp current, in the same direction.
	TEST_FUNCTION(parallelWiresSplitEvenly)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace IdealWireTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const Supplied& supply : supplies())
		{
			const std::string name = supply.name;
			std::vector<WireAt> wires = { { 2, 8, 4, 8 }, { 4, 8, 4, 6 }, { 4, 6, 8, 6 }, { 8, 6, 8, 8 }, { 4, 8, 4, 9 }, { 4, 9, 8, 9 }, { 8, 9, 8, 8 },
										  { 8, 8, 10, 8 } };
			wires.insert(wires.end(), supply.wires.begin() + 1, supply.wires.end());	// the return path
			const Project project = buildCircuit(library, { supply.source, { "lamp", 10, 10, "H1", supply.lamp } }, wires);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, name);
			if (!model)
				continue;
			const int upperAt = segmentFrom(*model, { 4, 6 }, { 8, 6 });
			const int lowerAt = segmentFrom(*model, { 4, 9 }, { 8, 9 });
			const int feedAt = segmentFrom(*model, { 2, 8 }, { 4, 8 });
			TEST_ASSERT_M(upperAt >= 0 && lowerAt >= 0 && feedAt >= 0, name);
			if (upperAt < 0 || lowerAt < 0 || feedAt < 0)
				continue;
			Simulation simulation(model);
			simulation.advance(0.002);
			TEST_ASSERT_M(flag(simulation, project, "H1.on"), name);
			const NetworkSolver::Value lamp = pinCurrent(simulation, project, "H1.X1");
			const std::shared_ptr<const Frame> frame = simulation.frame();
			const NetworkSolver::Value upper = frame->electrical->currents[std::size_t(upperAt)];
			const NetworkSolver::Value lower = frame->electrical->currents[std::size_t(lowerAt)];
			const NetworkSolver::Value feed = frame->electrical->currents[std::size_t(feedAt)];
			TEST_ASSERT_M(same(upper, lower, 1e-12), name);
			TEST_COMPARE_F(magnitude(upper), magnitude(lamp) / 2, 1e-9);
			TEST_ASSERT_M(same(feed, lamp, 1e-9), name);	// from the source towards the lamp, as the lamp's X1 current
			TEST_ASSERT_M(upper.dc * feed.dc + std::real(upper.ac * std::conj(feed.ac)) > 0, name);	// same direction
		}
	}

	// Two closed contacts in parallel (a self-hold beside its push button) are no singular loop: each carries half
	// the lamp current, and the lamp gets the full voltage.
	TEST_FUNCTION(parallelContactsSplitEvenly)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace IdealWireTestHelpers;

		// G1 L+ (2,8) -> S1 (6,8)-(6,12) and S2 (8,8)-(8,12) in parallel -> lamp X1 (12,12), X2 (12,16) -> M (2,12).
		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "supply", 2, 10, "G1" }, { "sw_no", 6, 10, "S1" }, { "sw_no", 8, 10, "S2" }, { "lamp", 12, 14, "H1" } },
			{ { 2, 8, 6, 8 }, { 6, 8, 8, 8 }, { 6, 12, 8, 12 }, { 8, 12, 12, 12 }, { 12, 16, 12, 18 }, { 12, 18, 0, 18 }, { 0, 18, 0, 12 },
			  { 0, 12, 2, 12 } });
		Simulation simulation(compiled(project));
		simulation.advance(0.002);
		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		post(simulation, project, "S2.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(0.002);
		TEST_ASSERT(flag(simulation, project, "S1.closed") && flag(simulation, project, "S2.closed") && flag(simulation, project, "H1.on"));
		TEST_ASSERT(simulation.frame()->log.empty());
		TEST_COMPARE_F(number(simulation, project, "H1.X1") - number(simulation, project, "H1.X2"), 24.0, 1e-9);
		const double lamp = pinCurrent(simulation, project, "H1.X1").dc;
		TEST_COMPARE_F(lamp, 3.0 / 24.0, 1e-9);	// 24 V lamp of 3 W
		TEST_COMPARE_F(pinCurrentAt(simulation, project, "S1.closed", 0).dc, lamp / 2, 1e-9);
		TEST_COMPARE_F(pinCurrentAt(simulation, project, "S2.closed", 0).dc, lamp / 2, 1e-9);

		// S2 opens: S1 carries all of it.
		post(simulation, project, "S2.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
		simulation.advance(0.002);
		TEST_COMPARE_F(pinCurrentAt(simulation, project, "S1.closed", 0).dc, lamp, 1e-9);
		TEST_COMPARE_F(pinCurrentAt(simulation, project, "S2.closed", 0).dc, 0.0, 1e-12);
	}

	// A wire across the source, drawn whole or as one wire per grid step: the source trips after its 10 ms with the
	// same current (source voltage / fault resistance), the error names the source and then every wire of the short,
	// and exactly the short's segments are marked. The lamp's rails carry no fault current.
	TEST_FUNCTION(shortedSourceTrips)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace IdealWireTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const Supplied& supply : supplies())
		{
			QStringList currents;
			for (const bool whole : { true, false })
			{
				const std::string name = std::string(supply.name) + (whole ? " whole" : " split");
				std::vector<WireAt> wires = supply.wires;
				const std::vector<WireAt> shorting = whole ? std::vector<WireAt>{ supply.shorting } : split(supply.shorting);
				wires.insert(wires.end(), shorting.begin(), shorting.end());
				const Project project = buildCircuit(library, { supply.source, { "lamp", 10, 10, "H1", supply.lamp } }, wires);
				const std::shared_ptr<const RuntimeModel> model = compiled(project);
				TEST_ASSERT_M(model != nullptr, name);
				if (!model)
					continue;
				Simulation simulation(model);
				simulation.advance(0.009);
				TEST_ASSERT_M(!flag(simulation, project, "G1.tripped"), name);
				TEST_ASSERT_M(simulation.frame()->log.empty(), name);	// no runtime.singular
				simulation.advance(0.001);
				TEST_ASSERT_M(flag(simulation, project, "G1.tripped"), name);

				std::set<int> expected;
				for (const WireAt& piece : shorting)
					expected.insert(segmentFrom(*model, { piece.x1, piece.y1 }, { piece.x2, piece.y2 }));
				const std::vector<int>& marked = simulation.frame()->overCurrentSegments;
				TEST_ASSERT_M(std::set<int>(marked.begin(), marked.end()) == expected && marked.size() == expected.size(), name);

				const std::shared_ptr<const Frame> frame = simulation.frame();
				TEST_COMPARE(count(*frame, LogEntry::Kind::Event, "runtime.shortCircuit"), 1);
				const auto event = std::find_if(frame->log.begin(), frame->log.end(), [](const LogEntry& e) { return e.diagnostic.code == "runtime.shortCircuit"; });
				if (event == frame->log.end())
					continue;
				const Diagnostic& d = event->diagnostic;
				TEST_ASSERT_M(d.locations.size() == 1 + shorting.size(), name);
				TEST_ASSERT_M(!d.locations.empty() && d.locations.front().element == partOf(project, "G1.tripped").back(), name);
				TEST_COMPARE_F(d.time, 0.009, 1e-12);
				currents << d.arguments.value(0);
			}
			// Source voltage / 0.1 ohm: 240 A on 24 V DC, 2300 A on 230 V AC, whatever the drawing.
			TEST_ASSERT_M(currents.size() == 2 && currents[0] == currents[1], currents.join(',').toStdString());
			TEST_COMPARE(currents.value(0), QString(std::string(supply.name) == "dc" ? "240" : "2300"));
		}
	}
};

TEST_INSTANTIATE(TST_idealWires);
