// @file TST_snapshots.h
// @brief Snapshots (Q12, T-183; 03-simulation-engine): a run restored to a snapshot and run on again gives the same
// frames, bit for bit (protection, timers, a power supply); every behaviour type clones and round-trips; the runner
// and the commands refuse a snapshot or a restore while running; names, the limit of 20 and the lifetime (one run).
// No sleeps, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_pauseWhen.h"
#include "tests/TST_starDeltaDoc.h"
#include "tests/TST_supply.h"
#include "tests/TST_measurements.h"
#include "tests/TST_behaviours.h"
#include "tests/TST_pushbuttonContacts.h"
#include "simulation/Behaviour.h"	// clone(), createBehaviour, implementedBehaviours (not in the umbrella header)
#include "../../../apps/CircuitSimCli/BenchGenerators.h"	// the logic circuit (T-197)
#include <functional>
#include <map>
#include <typeinfo>

namespace SnapshotTestHelpers
{
	using namespace CircuitSimulator;
	using namespace RunnerTestHelpers;

	inline std::string text(const LiteralValue& value)
	{
		std::ostringstream out;
		out << std::setprecision(17);
		std::visit([&out](const auto& v) {
			using T = std::decay_t<decltype(v)>;
			if constexpr (std::is_same_v<T, QString>)
				out << '"' << v.toStdString() << '"';
			else
				out << v;
		}, value);
		return out.str();
	}

	inline void put(std::ostringstream& out, const Diagnostic& d)
	{
		out << d.code.toStdString() << " " << int(d.severity) << " " << int(d.source) << " " << d.time << " (" << d.arguments.join(',').toStdString() << ")";
		for (const Diagnostic::Location& location : d.locations)
		{
			out << " @" << location.definition.toString().toStdString() << "/" << location.element;
			for (Id id : location.instancePath)
				out << "." << id;
		}
		out << "\n";
	}

	// Everything a frame shows, numbers with 17 digits: equal text means equal frames.
	inline std::string fullDump(const Frame& frame)
	{
		std::ostringstream out;
		out << SimulationTestHelpers::dump(frame) << "\n" << std::setprecision(17);
		for (const std::vector<NetworkSolver::Value>& pins : frame.electrical->pinCurrents)
		{
			for (const NetworkSolver::Value& current : pins)
				out << current.dc << " " << current.ac << " ";
			out << "|";
		}
		out << "\nsolver nodes " << frame.electrical->solverNodes << "\nactive\n";
		for (const Diagnostic& d : frame.active)
			put(out, d);
		out << "log\n";
		for (const LogEntry& entry : frame.log)
		{
			out << int(entry.kind) << " ";
			put(out, entry.diagnostic);
		}
		out << "traces " << frame.traces.size() << " added " << frame.addedTraces.size() << "\n";
		for (std::size_t k = 0; k < frame.traces.size(); ++k)
		{
			out << k << ":";
			for (const TracePoint& point : frame.traces[k])
				out << " " << point.time << "=" << text(point.value);
			out << "\n";
		}
		out << "logic traces " << frame.logicTraces.size() << "\n";	// T-197
		for (std::size_t k = 0; k < frame.logicTraces.size(); ++k)
		{
			out << k << ":";
			for (const TracePoint& point : frame.logicTraces[k])
				out << " " << point.time << "=" << text(point.value);
			out << "\n";
		}
		return out.str();
	}

	inline std::string logText(const std::vector<Stimulus>& log)
	{
		std::ostringstream out;
		out << std::setprecision(17);
		for (const Stimulus& stimulus : log)
		{
			out << stimulus.time << " " << stimulus.action.toStdString() << " " << int(stimulus.kind) << " " << stimulus.value << " " << stimulus.amount;
			for (Id id : stimulus.target)
				out << "." << id;
			out << "\n";
		}
		return out.str();
	}

	// A button-like click on `target` (press at `time`, release 20 ms later).
	inline void click(std::vector<Stimulus>& stimuli, const InstancePath& target, const QString& action, double time)
	{
		for (const bool down : { true, false })
		{
			Stimulus stimulus;
			stimulus.time = down ? time : time + 0.02;
			stimulus.target = target;
			stimulus.action = action;
			stimulus.kind = Stimulus::Kind::SetInput;
			stimulus.value = down;
			stimuli.push_back(stimulus);
		}
	}

	inline void click(std::vector<Stimulus>& stimuli, const Project& project, const char* part, double time)
	{
		click(stimuli, partOf(project, (std::string(part) + ".switchManual").c_str()), Keys::kSwitchManual, time);
	}

	// Posts `stimuli`, runs to `snapshotAt`, takes a snapshot, runs to `end`, restores it, runs to `end` again. Empty
	// when the restored frame equals the frame at the snapshot and the second run equals the first (frames, recording,
	// runtime log, stimulus log); otherwise what differs. `last` gets the last frame.
	inline std::string repeatAfterRestore(const std::shared_ptr<const RuntimeModel>& model, const std::vector<Stimulus>& stimuli, double snapshotAt,
										  double end, std::shared_ptr<const Frame>* last = nullptr)
	{
		Simulation simulation(model);
		for (const Stimulus& stimulus : stimuli)
			simulation.post(stimulus);
		simulation.advance(snapshotAt);
		const std::shared_ptr<const Frame> atSnapshot = simulation.frame();
		const std::string before = fullDump(*atSnapshot);
		const std::size_t logBefore = simulation.stimulusLog().size();
		const std::shared_ptr<const SimulationSnapshot> saved = simulation.snapshot();
		if (!saved)
			return "no snapshot";
		simulation.advance(end - snapshotAt);
		const std::shared_ptr<const Frame> firstEnd = simulation.frame();
		const std::string first = fullDump(*firstEnd);
		const std::string firstLog = logText(simulation.stimulusLog());

		simulation.restore(*saved);
		if (fullDump(*simulation.frame()) != before)
			return "restored frame differs from the snapshot frame";
		if (simulation.stimulusLog().size() != logBefore)
			return "stimulus log not cut: " + std::to_string(simulation.stimulusLog().size()) + " vs " + std::to_string(logBefore);
		simulation.advance(end - snapshotAt);
		const std::string second = fullDump(*simulation.frame());
		if (fullDump(*atSnapshot) != before)
			return "a published frame changed";
		if (fullDump(*firstEnd) != first)
			return "the first run's last frame changed";
		if (second != first)
		{
			std::size_t at = 0;
			while (at < first.size() && at < second.size() && first[at] == second[at])
				++at;
			return "second run differs at " + std::to_string(at) + ": " + first.substr(at > 80 ? at - 80 : 0, 160) + " <> "
				+ second.substr(at > 80 ? at - 80 : 0, 160);
		}
		if (logText(simulation.stimulusLog()) != firstLog)
			return "stimulus log differs";
		if (last)
			*last = simulation.frame();
		return {};
	}

	// Every boolean action of every part clicked once, one part after another 50 ms apart from 0.05 s, analog actions
	// adjusted by 20 steps; returns the end time of the last click.
	inline double clickEverything(const RuntimeModel& model, std::vector<Stimulus>& stimuli)
	{
		double time = 0.05;
		for (const RuntimeModel::Component& component : model.components)
			for (const auto& [action, binding] : component.actions)
			{
				if (component.analog.count(action))
				{
					Stimulus stimulus;
					stimulus.time = time;
					stimulus.target = component.path;
					stimulus.action = action;
					stimulus.kind = Stimulus::Kind::Adjust;
					stimulus.amount = 20;
					stimuli.push_back(stimulus);
				}
				else
					click(stimuli, component.path, action, time);
				time += 0.05;
			}
		return time;
	}

	// The electrical and the logic library in one project, for circuits with bridges (T-200).
	inline Project bothLibraries()
	{
		Project library = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath);
		const Project logic = LibraryTestHelpers::loadOrEmpty(QStringLiteral(":/library/logic-basics.csim"));
		for (const auto& [id, definition] : logic.definitions())
			library.addDefinition(definition);
		return library;
	}

	// The round-trip circuit of the bridges (T-200), see roundTripCircuits(); TST_bridges runs it too.
	inline Project bridgeCircuit()
	{
		using LibraryTestHelpers::buildCircuit;
		return buildCircuit(bothLibraries(),
			{ { "supply", 0, 10, "G1" }, { "pb_no", 6, 10, "S1" }, { "logic_di", 6, 16, "K1" }, { "logic_not", 14, 16, "K2" }, { "logic_do", 22, 16, "K3" },
			  { "lamp", 21, 22, "H1" }, { "logic_switch", 30, 16, "S2" }, { "logic_relay", 38, 16, "K4" }, { "lamp", 39, 22, "H2" }, { "no", 46, 16, "K4" },
			  { "lamp", 46, 22, "H3" }, { "logic_const_real", 2, 34, "", { { Keys::kValue, 4.0 } } }, { "logic_ao", 10, 34, "K5" }, { "logic_ai", 18, 34, "K6" },
			  { "logic_display_real", 26, 34, "P1" } },
			{ // L+ and M rails
			  { 0, 8, 6, 8 }, { 6, 8, 21, 8 }, { 21, 8, 21, 13 }, { 21, 8, 39, 8 }, { 39, 8, 39, 13 }, { 39, 8, 46, 8 }, { 46, 8, 46, 14 },
			  { 0, 12, 0, 24 }, { 0, 24, 6, 24 }, { 6, 24, 21, 24 }, { 21, 24, 23, 24 }, { 23, 24, 39, 24 }, { 39, 24, 46, 24 },
			  // the chain: S1 -> K1 (I, M), K1.OUT -> K2 -> K3.IN, K3 (Q, M) -> H1
			  { 6, 12, 6, 13 }, { 6, 19, 6, 24 }, { 9, 16, 11, 16 }, { 17, 16, 19, 16 }, { 21, 19, 21, 20 }, { 23, 19, 23, 24 },
			  // S2 -> K4.IN; K4 14 -> H2; the aux contact -> H3
			  { 33, 16, 35, 16 }, { 39, 19, 39, 20 }, { 46, 18, 46, 20 },
			  // the constant -> K5.IN; K5 (U, M) -> K6 (U, M); K6.OUT -> P1
			  { 5, 34, 7, 34 }, { 10, 31, 18, 31 }, { 10, 37, 18, 37 }, { 21, 34, 23, 34 } });
	}

	// The circuits of the round-trip table: name -> project.
	inline std::map<std::string, std::function<Project()>> roundTripCircuits()
	{
		using namespace LibraryTestHelpers;
		const auto transformer = [](bool earth) {
			std::vector<WireAt> wires = BehaviourTestHelpers::transformerFeed();
			wires.insert(wires.end(), { { 10, 13, 10, 15 }, { 10, 19, 12, 19 }, { 12, 19, 12, 13 } });
			std::vector<PartAt> parts = { { "grid1", 0, 10, "X1" }, { "tr1", 11, 10, "T1" }, { "lamp", 10, 17, "H1" } };
			if (earth)
				parts.push_back({ "earth", 40, 40, "PE1" });
			return buildCircuit(loadOrEmpty(kLibraryPath), parts, wires);
		};
		return {
			{ "stardelta-doc", [] { return loadOrEmpty(PauseWhenTestHelpers::kStarDeltaDocPath); } },
			{ "power", [] { return loadOrEmpty(MeasurementTestHelpers::powerGoldenPath()); } },
			{ "supply", [] { return loadOrEmpty(SupplyTestHelpers::supplyGoldenPath()); } },
			{ "transformer", [transformer] { return transformer(true); } },
			{ "selector", [] { return PushbuttonContactsTestHelpers::twoLamps(loadOrEmpty(kLibraryPath), "selector"); } },
			{ "terminal", [] {
				 return buildCircuit(loadOrEmpty(kLibraryPath),
					 { { "supply", 2, 10, "G1" }, { "terminal", 5, 8, "X1" }, { "lamp", 8, 10, "H1" } }, { { 2, 8, 5, 8 }, { 5, 8, 8, 8 }, { 2, 12, 8, 12 } });
			 } },
			{ "multimeter", [] {
				 return buildCircuit(loadOrEmpty(kLibraryPath),
					 { { "resistor", 4, 10, "R1", { { Keys::kResistance, 470.0 } } }, { "multimeter", 10, 10, "P1", { { Keys::kMode, 3.0 } } } },
					 { { 4, 8, 10, 8 }, { 4, 12, 10, 12 } });
			 } },
			// Two gate chains (every gate kind) on a 10 ms clock (T-197): the logic nets toggle all through the run.
			{ "logic", [] {
				 Project project;
				 Bench::generateLogic(2, 0.01, project);
				 return project;
			 } },
			// The logic library's operating and display parts (T-198): a switch and a button into an AND that lights an
			// indicator, an integer constant on a numeric display, a 20 ms clock on a second indicator.
			{ "logicLibrary", [] {
				 return buildCircuit(loadOrEmpty(QStringLiteral(":/library/logic-basics.csim")),
					 { { "logic_switch", 0, 9, "S1" }, { "logic_button", 0, 14, "S2" }, { "logic_and2", 10, 10, "K1" }, { "logic_indicator", 18, 10, "P1" },
					   { "logic_const_int", 0, 20, "", { { Keys::kValue, 7.0 } } }, { "logic_display_int", 10, 20, "P2" },
					   { "logic_clock", 0, 26, "G1", { { Keys::kPeriod, 0.02 } } }, { "logic_indicator", 8, 26, "P3" } },
					 { { 3, 9, 7, 9 }, { 3, 14, 5, 14 }, { 5, 14, 5, 11 }, { 5, 11, 7, 11 }, { 13, 10, 16, 10 }, { 3, 20, 7, 20 }, { 3, 26, 6, 26 } });
			 } },
			// The bridges (T-200): button S1 -> digital input K1 -> NOT K2 -> digital output K3 -> lamp H1; logic switch S2 on the
			// relay output K4, whose contact 11-14 lights H2 and whose bound aux contact lights H3; a real constant on the analog
			// output K5, read back by the analog input K6 into a display.
			{ "bridges", [] { return bridgeCircuit(); } },
			// The IEC function blocks (T-199): switch S1 -> TON K1 (PT 0.3 s) -> BOOL_TO_INT K7; a 20 ms clock counted by CTU
			// K2, its CV compared with 3 by GT K5; switch S2 -> SR K3; switch S3 -> R_TRIG K4; DIV K6 of 7 by an open input
			// (a division by zero).
			{ "logicBlocks", [] {
				 return buildCircuit(loadOrEmpty(QStringLiteral(":/library/logic-basics.csim")),
					 { { "logic_switch", 0, 0, "S1" }, { "logic_ton", 10, 1, "K1", { { Keys::kPreset, 0.3 } } }, { "logic_clock", 0, 8, "G1", { { Keys::kPeriod, 0.02 } } },
					   { "logic_ctu", 10, 9, "K2" }, { "logic_switch", 0, 16, "S2" }, { "logic_sr", 10, 17, "K3" }, { "logic_switch", 0, 24, "S3" },
					   { "logic_r_trig", 10, 24, "K4" }, { "logic_gt_int", 26, 9, "K5" }, { "logic_const_int", 18, 12, "C1", { { Keys::kValue, 3.0 } } },
					   { "logic_div_int", 26, 17, "K6" }, { "logic_const_int", 18, 16, "C2", { { Keys::kValue, 7.0 } } }, { "logic_bool_to_int", 26, 1, "K7" } },
					 { { 3, 0, 7, 0 }, { 3, 8, 7, 8 }, { 3, 16, 7, 16 }, { 3, 24, 7, 24 }, { 13, 10, 16, 10 }, { 16, 10, 16, 8 }, { 16, 8, 23, 8 },
					   { 21, 12, 21, 10 }, { 21, 10, 23, 10 }, { 21, 16, 23, 16 }, { 13, 0, 18, 0 }, { 18, 0, 18, 1 }, { 18, 1, 23, 1 } });
			 } },
		};
	}

	// Behaviour key -> the circuit of the table that has it.
	inline std::map<QString, std::string> roundTripCases()
	{
		return { { Keys::kSource, "stardelta-doc" }, { Keys::kCoil, "stardelta-doc" },	   { Keys::kContact, "stardelta-doc" },
				 { Keys::kLoad, "stardelta-doc" },	 { Keys::kMotor3, "stardelta-doc" },   { Keys::kProtection, "stardelta-doc" },
				 { Keys::kPassive, "power" },		 { Keys::kPowerSupply, "supply" },	   { Keys::kTransformer, "transformer" },
				 { Keys::kEarth, "transformer" },	 { Keys::kSelector, "selector" },	   { Keys::kTerminal, "terminal" },
				 { Keys::kInstrument, "multimeter" }, { Keys::kGate, "logic" },		   { Keys::kClock, "logic" },
				 { Keys::kConstant, "logicLibrary" }, { Keys::kLogicSwitch, "logicLibrary" }, { Keys::kIndicator, "logicLibrary" },
				 { Keys::kDisplay, "logicLibrary" }, { Keys::kBridge, "bridges" },		{ Keys::kTimer, "logicBlocks" },
				 { Keys::kCounter, "logicBlocks" },	 { Keys::kFlipFlop, "logicBlocks" }, { Keys::kEdge, "logicBlocks" },
				 { Keys::kCompare, "logicBlocks" },	 { Keys::kArithmetic, "logicBlocks" }, { Keys::kConvert, "logicBlocks" } };
	}

	inline QString firstCode(const CommandResult& result)
	{
		return result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
	}
}

class TST_snapshots : public UnitTest::Test
{
	TEST_CLASS(TST_snapshots)
public:
	TST_snapshots()
		: Test("TST_snapshots")
	{
		ADD_TEST(TST_snapshots::restoredRunRepeats);
		ADD_TEST(TST_snapshots::everyBehaviourRoundTrips);
		ADD_TEST(TST_snapshots::restoreWhileRunningRefused);
		ADD_TEST(TST_snapshots::commands);
	}

private:
	// stardelta-short: F1 and Q0 on, S1 starts the motor (star, the timer K1, delta), snapshot at 1.5 s, S9 shorts the
	// control circuit at 3.6 s (F1 trips), run to 4 s; back to 1.5 s and on to 4 s again: the same frames, recording
	// and logs, bit for bit. The supply fixture likewise: F1 on, the output shorted by S1 from 0.3 to 0.6 s
	// (snapshot inside at 0.45 s), the input shorted by S2 at 0.9 s.
	TEST_FUNCTION(restoredRunRepeats)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SnapshotTestHelpers;

		const Project starDelta = loadOrEmpty(StarDeltaDocTestHelpers::kShortPath);
		const std::shared_ptr<const RuntimeModel> starDeltaModel = compiled(starDelta);
		TEST_ASSERT(starDeltaModel != nullptr);
		if (starDeltaModel)
		{
			std::vector<Stimulus> stimuli;
			click(stimuli, starDelta, "F1", 0.0);
			click(stimuli, starDelta, "Q0", 0.0);
			stimuli.push_back(timed(starDelta, "S1.switchManual", true, 0.1));
			stimuli.push_back(timed(starDelta, "S1.switchManual", false, 0.2));
			stimuli.push_back(timed(starDelta, "S9.switchManual", true, 3.6));
			stimuli.push_back(timed(starDelta, "S9.switchManual", false, 3.7));
			std::shared_ptr<const Frame> last;
			const std::string failure = repeatAfterRestore(starDeltaModel, stimuli, 1.5, 4.0, &last);
			TEST_ASSERT_M(failure.empty(), failure);
			if (last)
			{
				const std::vector<LogEntry> log(last->log.begin(), last->log.end());
				std::string codes;
				for (const LogEntry& entry : log)
					codes += entry.diagnostic.code.toStdString() + "@" + std::to_string(entry.diagnostic.time) + " ";
				TEST_ASSERT_M(std::any_of(log.begin(), log.end(), [](const LogEntry& entry) {
								  return entry.diagnostic.code == "runtime.protectionTripped" && entry.diagnostic.time > 1.5;
							  }), codes);
				TEST_ASSERT(flagOf(*last, starDelta, "F1.tripped"));
				// The timer ran out after the snapshot: delta (Q3) came on after 1.5 s.
				const Trace* q3 = last->trace(refOf(starDelta, "Q3.output"));
				TEST_ASSERT(q3 && std::any_of(q3->begin(), q3->end(), [](const TracePoint& point) {
								return point.time > 1.5 && std::get_if<bool>(&point.value) && std::get<bool>(point.value);
							}));
			}
		}

		const Project supply = loadOrEmpty(SupplyTestHelpers::supplyGoldenPath());
		const std::shared_ptr<const RuntimeModel> supplyModel = compiled(supply);
		TEST_ASSERT(supplyModel != nullptr);
		if (supplyModel)
		{
			std::vector<Stimulus> stimuli;
			click(stimuli, supply, "F1", 0.0);
			stimuli.push_back(timed(supply, "S1.switchManual", true, 0.3));
			stimuli.push_back(timed(supply, "S1.switchManual", false, 0.6));
			stimuli.push_back(timed(supply, "S2.switchManual", true, 0.9));
			stimuli.push_back(timed(supply, "S2.switchManual", false, 0.95));
			std::shared_ptr<const Frame> last;
			const std::string failure = repeatAfterRestore(supplyModel, stimuli, 0.45, 1.2, &last);
			TEST_ASSERT_M(failure.empty(), failure);
			if (last)
				TEST_ASSERT(flagOf(*last, supply, "F1.tripped"));
		}
	}

	// Table-driven over every behaviour type with an implementation: each has a circuit, the circuit has it, a clone has
	// the same type, and the circuit with every action clicked repeats after a restore at the middle.
	TEST_FUNCTION(everyBehaviourRoundTrips)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SnapshotTestHelpers;

		const std::map<std::string, std::function<Project()>> circuits = roundTripCircuits();
		const std::map<QString, std::string> cases = roundTripCases();
		std::map<std::string, std::string> outcomes;	// circuit -> failure (empty: repeats)
		const QStringList behaviours = implementedBehaviours();
		TEST_COMPARE(behaviours.size(), qsizetype(27));	// T-197: Gate and Clock; T-198: Constant, LogicSwitch, Indicator, Display; T-200: Bridge;
														// T-199: Timer, Counter, FlipFlop, Edge, Compare, Arithmetic, Convert
		for (const QString& behaviour : behaviours)
		{
			const std::string name = behaviour.toStdString();
			const auto entry = cases.find(behaviour);
			TEST_ASSERT_M(entry != cases.end(), "no round-trip case for " + name);
			if (entry == cases.end())
				continue;
			const Project project = circuits.at(entry->second)();
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, entry->second);
			if (!model)
				continue;

			// The circuit has the behaviour, and its clone is of the same type.
			bool found = false;
			for (const RuntimeModel::Component& component : model->components)
				if (component.behaviour == behaviour && !found)
				{
					found = true;
					const std::unique_ptr<Behaviour> original = createBehaviour(component);
					TEST_ASSERT_M(original != nullptr, name);
					if (!original)
						continue;
					const std::unique_ptr<Behaviour> copy = original->clone();
					TEST_ASSERT_M(copy && copy.get() != original.get() && typeid(*copy) == typeid(*original), name);
				}
			TEST_ASSERT_M(found, name + " not in " + entry->second);

			auto result = outcomes.find(entry->second);
			if (result == outcomes.end())
			{
				std::vector<Stimulus> stimuli;
				const double end = clickEverything(*model, stimuli) + 0.5;
				result = outcomes.emplace(entry->second, repeatAfterRestore(model, stimuli, end / 2, end)).first;
			}
			TEST_ASSERT_M(result->second.empty(), name + " in " + entry->second + ": " + result->second);
		}
	}

	// A threaded runner refuses a snapshot and a restore while it runs and allows both when paused; so do the commands.
	TEST_FUNCTION(restoreWhileRunningRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SnapshotTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		SimulationRunner runner(model, true);
		runner.runUntil(0.1);
		TEST_ASSERT(runner.wait(kTimeout));
		TEST_ASSERT(runner.takeSnapshot(QStringLiteral("a")));
		runner.setSpeed(1.0);	// real time: runs until paused
		runner.start();
		TEST_ASSERT(runner.running());
		TEST_ASSERT(!runner.takeSnapshot(QStringLiteral("b")));
		TEST_ASSERT(!runner.restoreSnapshot(QStringLiteral("a")));
		runner.pause();
		TEST_ASSERT(runner.wait(kTimeout));
		TEST_ASSERT(!runner.running());
		TEST_ASSERT(runner.restoreSnapshot(QStringLiteral("a")));
		TEST_COMPARE_F(runner.frame()->time, 0.1, 1e-9);
		TEST_COMPARE(runner.snapshots().size(), std::size_t(1));

		// The commands, on a threaded run.
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context, { { "threaded", true }, { "speed", 1.0 } }).ok);
		TEST_ASSERT(context.runner && context.runner->running());
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.snapshot"), context)), QString("sim.running"));
		TEST_ASSERT(registry.run(QStringLiteral("sim.pause"), context).ok);
		const CommandResult taken = registry.run(QStringLiteral("sim.snapshot"), context, { { "name", "paused" } });
		TEST_ASSERT(taken.ok && taken.data.toString() == "paused");
		TEST_ASSERT(registry.run(QStringLiteral("sim.pause"), context, { { "paused", false } }).ok);
		TEST_ASSERT(context.runner->running());
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.restore"), context, { { "name", "paused" } })), QString("sim.running"));
		TEST_ASSERT(registry.run(QStringLiteral("sim.pause"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.restore"), context, { { "name", "paused" } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
	}

	// sim.snapshot names by time by default and replaces a name; at most 20, the oldest goes; query.snapshots lists
	// them; sim.restore goes back (time, signals, stimulus log), names an unknown snapshot; a new run has none.
	TEST_FUNCTION(commands)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SnapshotTestHelpers;
		using StarDeltaDocTestHelpers::flag;
		using StarDeltaDocTestHelpers::press;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", StarDeltaDocTestHelpers::kShortPath } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("query.snapshots")).data.toList().isEmpty());
		TEST_ASSERT(!session.isEnabled(QStringLiteral("sim.restore")));
		TEST_ASSERT(!session.run(QStringLiteral("sim.snapshot")).ok);	// editing
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(!session.isEnabled(QStringLiteral("sim.restore")));
		TEST_ASSERT(StarDeltaDocTestHelpers::switchOnProtection(session));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.18 } }).ok);	// 0.2 s

		const CommandResult taken = session.run(QStringLiteral("sim.snapshot"));
		TEST_ASSERT(taken.ok);
		TEST_COMPARE(taken.data.toString(), QString("t = 0.200 s"));
		TEST_ASSERT(session.isEnabled(QStringLiteral("sim.restore")));
		const std::string atSnapshot = fullDump(*session.context().runner->frame());
		const std::size_t logAtSnapshot = session.context().runner->stimulusLog().size();

		// Start the motor, then go back: off again, the press gone from the stimulus log.
		TEST_ASSERT(press(session, "S1", true));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(press(session, "S1", false));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.4 } }).ok);
		TEST_ASSERT(flag(session, "Q1.output"));
		const CommandResult restored = session.run(QStringLiteral("sim.restore"), { { "name", "t = 0.200 s" } });
		TEST_ASSERT(restored.ok);
		TEST_COMPARE_F(restored.data.toDouble(), 0.2, 1e-9);
		TEST_ASSERT(!flag(session, "Q1.output"));
		TEST_ASSERT(fullDump(*session.context().runner->frame()) == atSnapshot);
		TEST_COMPARE(session.context().runner->stimulusLog().size(), logAtSnapshot);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sim.restore"), { { "name", "nope" } })), QString("sim.unknownSnapshot"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sim.restore"))), QString("command.missingArgument"));

		// The same name replaces; the 21st drops the oldest.
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.snapshot"), { { "name", "t = 0.200 s" } }).ok);
		QVariantList listed = session.run(QStringLiteral("query.snapshots")).data.toList();
		TEST_COMPARE(listed.size(), qsizetype(1));
		if (listed.size() == 1)
		{
			TEST_COMPARE(listed[0].toMap().value("name").toString(), QString("t = 0.200 s"));
			TEST_COMPARE_F(listed[0].toMap().value("time").toDouble(), 0.3, 1e-9);
		}
		for (int k = 0; k < SimulationRunner::maxSnapshots; ++k)
			TEST_ASSERT(session.run(QStringLiteral("sim.snapshot"), { { "name", QStringLiteral("s%1").arg(k) } }).ok);
		listed = session.run(QStringLiteral("query.snapshots")).data.toList();
		TEST_COMPARE(listed.size(), qsizetype(SimulationRunner::maxSnapshots));
		if (!listed.isEmpty())
		{
			TEST_COMPARE(listed.front().toMap().value("name").toString(), QString("s0"));
			TEST_COMPARE(listed.back().toMap().value("name").toString(), QString("s19"));
		}
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sim.restore"), { { "name", "t = 0.200 s" } })), QString("sim.unknownSnapshot"));

		// A new run starts without.
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(session.run(QStringLiteral("query.snapshots")).data.toList().isEmpty());
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("query.snapshots")).data.toList().isEmpty());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_snapshots);
