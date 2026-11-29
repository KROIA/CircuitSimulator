// @file TST_simulation.h
// @brief Tests of the Simulation (03-simulation-engine, sections 3-7): switched lamps on DC and AC, the one-step rule,
// the dirty flag, stimulus replay, short circuit and reset, overvoltage. Fixed step, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"
#include <QVariant>
#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>

namespace SimulationTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	// One loop: source + at (2,8) -> contact (6,8)-(6,12) -> lamp H1 X2 (10,12), X1 (10,8) -> (10,4) -> (0,4)
	// -> (0, returnY) -> source pin at (2, returnY). Parts in the order source, contact, lamp, extra.
	inline Project loop(const Project& library, const PartAt& source, const char* contact, const QString& contactTag,
						std::map<QString, ParameterValue> lamp, int returnY, const std::vector<PartAt>& extra = {})
	{
		std::vector<PartAt> parts = { source, { contact, 6, 10, contactTag }, { "lamp", 10, 10, "H1", std::move(lamp) } };
		parts.insert(parts.end(), extra.begin(), extra.end());
		return buildCircuit(library, parts,
			{ { 2, 8, 6, 8 }, { 6, 12, 10, 12 }, { 10, 8, 10, 4 }, { 10, 4, 0, 4 }, { 0, 4, 0, returnY }, { 0, returnY, 2, returnY } });
	}

	inline std::shared_ptr<const RuntimeModel> compiled(const Project& project)
	{
		return compile(project, project.root).model;
	}

	inline SignalRef refOf(const Project& project, const char* notation)
	{
		return signalFromText(project, project.root, QString::fromLatin1(notation)).ref;
	}

	// The part a notation names (its instance path).
	inline InstancePath partOf(const Project& project, const char* notation)
	{
		const SignalRef ref = refOf(project, notation);
		InstancePath path = ref.path;
		path.push_back(ref.instance);
		return path;
	}

	inline bool flag(const Simulation& simulation, const Project& project, const char* notation)
	{
		const std::optional<SignalValue> value = simulation.frame()->value(project, project.root, QString::fromLatin1(notation));
		const bool* on = value ? std::get_if<bool>(&*value) : nullptr;
		return on && *on;
	}

	inline double number(const Simulation& simulation, const Project& project, const char* notation)
	{
		const std::optional<SignalValue> value = simulation.frame()->value(project, project.root, QString::fromLatin1(notation));
		const double* reading = value ? std::get_if<double>(&*value) : nullptr;
		return reading ? *reading : std::nan("");
	}

	// Potential label of the node at a pin.
	inline QString label(const Simulation& simulation, const Project& project, const char* notation)
	{
		const SignalRef ref = refOf(project, notation);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		InstancePath path = ref.path;
		path.push_back(ref.instance);
		const int node = frame->model->node(path, ref.pin);
		return node >= 0 ? frame->electrical->labels[std::size_t(node)] : QStringLiteral("<no node>");
	}

	inline void post(Simulation& simulation, const Project& project, const char* part, const QString& action, Stimulus::Kind kind,
					 bool value = false, double time = -1)
	{
		Stimulus stimulus;
		stimulus.time = time < 0 ? simulation.time() : time;
		stimulus.target = partOf(project, part);
		stimulus.action = action;
		stimulus.kind = kind;
		stimulus.value = value;
		simulation.post(stimulus);
	}

	inline int segmentFrom(const RuntimeModel& model, QPoint from, QPoint to)
	{
		for (std::size_t k = 0; k < model.segments.size(); ++k)
			if (model.segments[k].from == from && model.segments[k].to == to)
				return int(k);
		return -1;
	}

	inline int count(const Frame& frame, LogEntry::Kind kind, const char* code)
	{
		return int(std::count_if(frame.log.begin(), frame.log.end(),
								 [&](const LogEntry& entry) { return entry.kind == kind && entry.diagnostic.code == code; }));
	}

	// Every value of a frame as text: equal text means equal frames.
	inline std::string dump(const Frame& frame)
	{
		std::ostringstream out;
		out << std::setprecision(17) << "t " << frame.time << "\n";
		for (const SignalValue& value : frame.signalValues)
			std::visit([&out](const auto& v) { out << QVariant::fromValue(v).toString().toStdString() << " "; }, value);
		out << "\n";
		for (const NetworkSolver::Value& node : frame.electrical->nodes)
			out << node.dc << " " << node.ac << " ";
		out << "\n";
		for (const NetworkSolver::Value& current : frame.electrical->currents)
			out << current.dc << " " << current.ac << " ";
		out << "\n";
		for (const QString& name : frame.electrical->labels)
			out << name.toStdString() << " ";
		for (const LogicValue& value : frame.logicValues)	// T-197
			out << int(value.kind) << ":" << value.integer << ":" << value.real << " ";
		for (int segment : frame.overCurrentSegments)
			out << segment << " ";
		for (const Diagnostic& d : frame.active)
			out << d.code.toStdString() << " " << d.time << " ";
		for (const LogEntry& entry : frame.log)
			out << int(entry.kind) << " " << entry.diagnostic.code.toStdString() << " " << entry.diagnostic.time << " ";
		return out.str();
	}
}

class TST_simulation : public UnitTest::Test
{
	TEST_CLASS(TST_simulation)
public:
	TST_simulation()
		: Test("TST_simulation")
	{
		ADD_TEST(TST_simulation::dcSwitchedLamp);
		ADD_TEST(TST_simulation::acSwitchedLamp);
		ADD_TEST(TST_simulation::oneStepRule);
		ADD_TEST(TST_simulation::stepWithoutChangeDoesNotSolve);
		ADD_TEST(TST_simulation::stimulusLogReplays);
		ADD_TEST(TST_simulation::shortCircuitTripsAffectedSource);
		ADD_TEST(TST_simulation::overvoltageWarning);
		ADD_TEST(TST_simulation::examplesRun);
	}

private:
	TEST_FUNCTION(dcSwitchedLamp)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimulationTestHelpers;

		const Project project = loop(loadOrEmpty(kLibraryPath), { "supply", 2, 10, "G1" }, "sw_no", "S1", {}, 12);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		simulation.advance(0.005);
		TEST_COMPARE_F(simulation.time(), 0.005, 1e-12);
		TEST_ASSERT(!flag(simulation, project, "S1.closed"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		TEST_COMPARE_F(number(simulation, project, "H1.X2"), 0.0, 1e-3);

		// The switch closes at the start of the next step and the lamp lights in that step.
		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "S1.closed"));
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_ASSERT(!flag(simulation, project, "H1.warning"));
		TEST_COMPARE_F(number(simulation, project, "H1.X2"), 24.0, 0.01);		// 24 V lamp of 3 W: 192 ohm
		TEST_COMPARE_F(number(simulation, project, "H1.X1"), 0.0, 0.01);
		TEST_COMPARE_F(number(simulation, project, "H1.X2.i"), 0.125, 1e-4);	// current into the pin
		TEST_COMPARE_F(number(simulation, project, "H1.X1.i"), -0.125, 1e-4);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const int feed = segmentFrom(*model, { 2, 8 }, { 6, 8 });
		TEST_ASSERT(feed >= 0);
		if (feed >= 0)
		{
			TEST_COMPARE_F(frame->electrical->currents[std::size_t(feed)].dc, 0.125, 1e-4);	// a -> b along the wire
		}
		TEST_COMPARE(label(simulation, project, "H1.X1"), QString("M"));
		TEST_COMPARE(label(simulation, project, "H1.X2"), QString());

		// Opening takes effect in the same step too (web-app parity).
		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "S1.closed"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
	}

	TEST_FUNCTION(acSwitchedLamp)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimulationTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const std::map<QString, ParameterValue> rated230 = { { Keys::kRatedVoltage, 230.0 } };

		// Mains 1~ at (0,10): L (2,8), N (2,10), PE (2,12).
		const Project single = loop(library, { "grid1", 0, 10, "X1" }, "sw_no", "S1", rated230, 10);
		Simulation simulation(compiled(single));
		simulation.advance(0.002);
		TEST_ASSERT(!flag(simulation, single, "H1.on"));
		TEST_COMPARE(label(simulation, single, "H1.X1"), QString("N"));
		TEST_COMPARE(label(simulation, single, "H1.X2"), QString());
		post(simulation, single, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, single, "H1.on"));
		TEST_COMPARE_F(number(simulation, single, "H1.X2"), 230.0, 0.01);			// RMS
		TEST_COMPARE_F(number(simulation, single, "H1.X2.i"), 3.0 / 230.0, 1e-5);
		TEST_COMPARE(label(simulation, single, "H1.X2"), QString("L1"));			// through the closed contact
		TEST_COMPARE(label(simulation, single, "X1.PE"), QString("PE"));
		const std::shared_ptr<const Frame> frame = simulation.frame();
		TEST_COMPARE_F(frame->electrical->nodes[std::size_t(frame->model->node(partOf(single, "H1.X2"), refOf(single, "H1.X2").pin))].dc, 0.0, 1e-9);

		// Mains 3~ at (0,10): L1 (2,6), L2 (2,8), L3 (2,10), N (2,12), PE (2,14). `voltage` 400 is line to line,
		// so L2-N is 400 / sqrt(3) at -120 degrees.
		const Project three = loop(library, { "grid3", 0, 10, "X1" }, "sw_no", "S1", rated230, 12);
		Simulation threePhase(compiled(three));
		post(threePhase, three, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		threePhase.advance(0.001);
		TEST_ASSERT(flag(threePhase, three, "H1.on"));
		TEST_COMPARE_F(number(threePhase, three, "H1.X2"), 400.0 / std::sqrt(3.0), 0.01);
		const std::shared_ptr<const Frame> threeFrame = threePhase.frame();
		const NetworkSolver::Complex l2 = threeFrame->electrical->nodes[std::size_t(threeFrame->model->node(partOf(three, "X1.L2"), refOf(three, "X1.L2").pin))].ac;
		TEST_COMPARE_F(std::arg(l2) * 180 / std::acos(-1.0), -120.0, 1e-6);
		TEST_COMPARE(label(threePhase, three, "H1.X2"), QString("L2"));
		TEST_COMPARE(label(threePhase, three, "H1.X1"), QString("N"));
	}

	// A follower sees a device command one step after its driver set it (03 section 4).
	TEST_FUNCTION(oneStepRule)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimulationTestHelpers;

		// The aux contact S1 (terminals 1-2) follows the pushbutton S1 (3-4), which is not wired. A device operated only by
		// hand numbers its poles in order (T-216).
		const Project project = loop(loadOrEmpty(kLibraryPath), { "supply", 2, 10, "G1" }, "no", "S1", {}, 12, { { "pb_no", 20, 10, "S1" } });
		Simulation simulation(compiled(project));
		simulation.advance(0.002);
		TEST_ASSERT(!flag(simulation, project, "S1.actuated"));

		post(simulation, project, "S1.3.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "S1.3.closed"));		// the driver operates at once
		TEST_ASSERT(flag(simulation, project, "S1.actuated"));		// and commits the command at the end of the step
		TEST_ASSERT(!flag(simulation, project, "S1.1.closed"));	// the follower still sees the old command
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "S1.1.closed"));
		TEST_ASSERT(flag(simulation, project, "H1.on"));

		post(simulation, project, "S1.3.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "S1.3.closed"));	// the driver releases at once
		TEST_ASSERT(!flag(simulation, project, "S1.actuated"));
		TEST_ASSERT(flag(simulation, project, "S1.1.closed"));
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "S1.1.closed"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
	}

	TEST_FUNCTION(stepWithoutChangeDoesNotSolve)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimulationTestHelpers;

		const Project project = loop(loadOrEmpty(kLibraryPath), { "supply", 2, 10, "G1" }, "sw_no", "S1", {}, 12);
		Simulation simulation(compiled(project));
		TEST_COMPARE(simulation.solveCount(), 0);
		simulation.advance(0.001);
		TEST_COMPARE(simulation.solveCount(), 1);
		const std::shared_ptr<const Frame> before = simulation.frame();
		simulation.advance(0.100);
		TEST_COMPARE(simulation.solveCount(), 1);
		TEST_ASSERT(simulation.frame()->electrical == before->electrical);	// the frames share the one solution
		TEST_ASSERT(simulation.frame() != before);

		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.050);
		TEST_COMPARE(simulation.solveCount(), 2);
		// A stimulus that changes nothing electrical (the same level again) does not solve either.
		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(0.010);
		TEST_COMPARE(simulation.solveCount(), 2);
	}

	TEST_FUNCTION(stimulusLogReplays)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimulationTestHelpers;

		const Project project = loop(loadOrEmpty(kLibraryPath), { "supply", 2, 10, "G1" }, "no", "S1", {}, 12, { { "pb_no", 20, 10, "S1" } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		const std::vector<double> chunks = { 0.003, 0.004, 0.010, 0.0105, 0.002 };

		Simulation recorded(model);
		std::vector<std::string> frames;
		for (std::size_t k = 0; k < chunks.size(); ++k)
		{
			if (k == 1)
				post(recorded, project, "S1.3.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
			if (k == 2)
			{
				post(recorded, project, "S1.3.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
				post(recorded, project, "S1.3.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput, false, 0.021);
				post(recorded, project, "S1.3.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput, false, 0.0255);
				post(recorded, project, "S1.3.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput, false, 0.0255);	// same time: in posting order
			}
			recorded.advance(chunks[k]);
			frames.push_back(dump(*recorded.frame()));
		}
		TEST_COMPARE(recorded.stimulusLog().size(), std::size_t(5));

		Simulation replayed(model);
		for (const Stimulus& stimulus : recorded.stimulusLog())
			replayed.post(stimulus);
		for (std::size_t k = 0; k < chunks.size(); ++k)
		{
			replayed.advance(chunks[k]);
			TEST_ASSERT_M(dump(*replayed.frame()) == frames[k], "frame " + std::to_string(k) + " differs");
		}
		TEST_ASSERT(replayed.stimulusLog() == recorded.stimulusLog());
	}

	// G1 is shorted by S1; G2 feeds H2 on its own. Only G1 trips, after its 10 ms delay, and only G1's feed wires
	// are marked. Reset with the short still present trips again.
	TEST_FUNCTION(shortCircuitTripsAffectedSource)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimulationTestHelpers;

		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "supply", 2, 10, "G1" }, { "sw_no", 6, 10, "S1" }, { "lamp", 10, 10, "H1" }, { "supply", 2, 30, "G2" }, { "lamp", 10, 30, "H2" } },
			{ { 2, 8, 6, 8 }, { 2, 12, 6, 12 }, { 6, 8, 10, 8 }, { 6, 12, 10, 12 }, { 2, 28, 10, 28 }, { 2, 32, 10, 32 } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		simulation.advance(0.002);
		TEST_ASSERT(flag(simulation, project, "H1.on") && flag(simulation, project, "H2.on"));

		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.009);
		TEST_ASSERT(!flag(simulation, project, "G1.tripped"));	// 9 ms over the limit
		TEST_ASSERT(simulation.frame()->overCurrentSegments.empty());
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "G1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "G2.tripped"));
		TEST_ASSERT(flag(simulation, project, "H2.on"));

		std::set<std::tuple<int, int, int, int>> marked;
		for (int segment : simulation.frame()->overCurrentSegments)
		{
			const RuntimeModel::WireSegment& piece = model->segments[std::size_t(segment)];
			marked.insert({ piece.from.x(), piece.from.y(), piece.to.x(), piece.to.y() });
		}
		TEST_COMPARE(marked.size(), std::size_t(2));
		TEST_ASSERT(marked.count({ 2, 8, 6, 8 }) && marked.count({ 2, 12, 6, 12 }));

		const std::shared_ptr<const Frame> tripped = simulation.frame();
		TEST_COMPARE(count(*tripped, LogEntry::Kind::Event, "runtime.shortCircuit"), 1);
		const auto event = std::find_if(tripped->log.begin(), tripped->log.end(), [](const LogEntry& e) { return e.diagnostic.code == "runtime.shortCircuit"; });
		if (event != tripped->log.end())
		{
			const Diagnostic& d = event->diagnostic;
			TEST_ASSERT(d.severity == Diagnostic::Severity::Error && d.source == Diagnostic::Source::Runtime);
			TEST_COMPARE_F(d.time, 0.011, 1e-12);
			TEST_ASSERT(d.locations.size() == 4);	// G1, its two feed wires, S1
			TEST_ASSERT(!d.locations.empty() && d.locations.front().element == partOf(project, "G1.tripped").back()
						&& d.locations.front().definition == project.root);
			TEST_ASSERT(d.locations.size() == 4 && d.locations.back().element == partOf(project, "S1.closed").back());
		}

		// Tripped stays tripped; the lamp behind it is off.
		simulation.advance(0.005);
		TEST_ASSERT(flag(simulation, project, "G1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		TEST_COMPARE(simulation.frame()->overCurrentSegments.size(), std::size_t(2));

		// Reset: on again with the short still there, so it trips again after the delay.
		post(simulation, project, "G1.tripped", Keys::kReset, Stimulus::Kind::SetInput, true);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "G1.tripped"));
		TEST_ASSERT(simulation.frame()->overCurrentSegments.empty());
		post(simulation, project, "G1.tripped", Keys::kReset, Stimulus::Kind::SetInput, false);
		simulation.advance(0.008);
		TEST_ASSERT(!flag(simulation, project, "G1.tripped"));
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "G1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "G2.tripped"));
		TEST_COMPARE(count(*simulation.frame(), LogEntry::Kind::Event, "runtime.shortCircuit"), 2);
	}

	TEST_FUNCTION(overvoltageWarning)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimulationTestHelpers;

		// A 12 V lamp on 24 V.
		const Project project = loop(loadOrEmpty(kLibraryPath), { "supply", 2, 10, "G1" }, "sw_no", "S1", { { Keys::kRatedVoltage, 12.0 } }, 12);
		Simulation simulation(compiled(project));
		simulation.advance(0.002);
		TEST_ASSERT(simulation.frame()->active.empty());

		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.003);
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_ASSERT(flag(simulation, project, "H1.warning"));
		const std::shared_ptr<const Frame> raised = simulation.frame();
		TEST_COMPARE(raised->active.size(), std::size_t(1));
		if (raised->active.size() == 1)
		{
			const Diagnostic& d = raised->active.front();
			TEST_COMPARE(d.code, QString("runtime.overvoltage"));
			TEST_ASSERT(d.severity == Diagnostic::Severity::Warning);
			TEST_COMPARE(d.arguments, QStringList({ "24", "12" }));
			TEST_COMPARE_F(d.time, 0.002, 1e-12);
			TEST_ASSERT(!d.locations.empty() && d.locations.front().element == partOf(project, "H1.on").back());
		}
		TEST_COMPARE(count(*raised, LogEntry::Kind::Raised, "runtime.overvoltage"), 1);	// raised once, not every step

		post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "H1.warning"));
		TEST_ASSERT(simulation.frame()->active.empty());
		TEST_COMPARE(count(*simulation.frame(), LogEntry::Kind::Cleared, "runtime.overvoltage"), 1);
	}

	// Both examples run headless and stay idle without input: one solve, nothing logged.
	TEST_FUNCTION(examplesRun)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SimulationTestHelpers;

		for (const QString& path : { kLatchPath, kStarDeltaPath })
		{
			const Project project = loadOrEmpty(path);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT(model != nullptr);
			if (!model)
				continue;
			Simulation simulation(model);
			simulation.advance(0.020);
			const std::shared_ptr<const Frame> frame = simulation.frame();
			TEST_COMPARE(simulation.solveCount(), 1);
			TEST_ASSERT_M(frame->log.empty(), path.toStdString());
			TEST_ASSERT(frame->electrical->currents.size() >= model->segments.size());
			TEST_ASSERT(!flag(simulation, project, "G1.tripped"));
		}
	}
};

TEST_INSTANTIATE(TST_simulation);
