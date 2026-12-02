// @file Runtime.h
// @brief The running simulation (03-simulation-engine, sections 4-7 and 9): stimuli, the fixed step, the electrical
// engine, runtime diagnostics and the frames it publishes.
#pragma once

#include "simulation/Compile.h"
#include "simulation/LogicValue.h"
#include "simulation/NetworkSolver.h"
#include "simulation/Recorder.h"
#include <memory>
#include <optional>

namespace CircuitSimulator
{
	struct SimulationState;
	struct SimulationSnapshot;

	// A signal value: boolean, number or choice (03 section 6).
	using SignalValue = LiteralValue;

	// A timed input (03 section 5). Scripts and tests set the action by name: the input level is OR-ed into the
	// action whatever its binding holds. An analog action (T-180) holds a number within its range: SetAnalog sets it,
	// Adjust moves it by whole steps (a wheel notch or a key press each), both clamped to the range. SetParameter changes
	// a tunable parameter (D8): applied only when the definition declares it tunable and the behaviour takes it, else
	// the event sim.notTunable is logged and the stimulus is not.
	struct Stimulus
	{
		enum class Kind
		{
			SetInput,		// press or release (`value`); boolean actions
			ToggleInput,	// flip; boolean actions
			SetAnalog,		// analog action to `amount`
			Adjust,			// analog action by `amount` steps (negative: down)
			SetParameter	// tunable parameter `action` to `amount`
		};

		double time = 0.0;		// applied by the first step that starts at or after it
		InstancePath target;	// the part
		QString action;			// the action key; SetParameter: the parameter key
		Kind kind = Kind::SetInput;
		bool value = false;		// SetInput only
		double amount = 0.0;	// SetAnalog, Adjust, SetParameter

		bool operator==(const Stimulus& other) const
		{
			return time == other.time && target == other.target && action == other.action && kind == other.kind && value == other.value
				&& amount == other.amount;
		}
	};

	// One entry of the runtime log: an event, or a condition that was raised or cleared.
	struct LogEntry
	{
		enum class Kind
		{
			Event,
			Raised,
			Cleared
		};

		Kind kind = Kind::Event;
		Diagnostic diagnostic;
	};

	// The runtime log as one frame sees it: the first size() entries of an append-only store that the simulation
	// shares with all its frames, so publishing a frame does not copy the log. The simulation only appends behind
	// the entries a frame sees, so a frame reads its entries from any thread.
	class RuntimeLog
	{
	public:
		RuntimeLog() = default;
		// The first `size` entries of `entries` (which must hold that many).
		RuntimeLog(std::shared_ptr<const std::vector<LogEntry>> entries, std::size_t size)
			: m_entries(std::move(entries))
			, m_data(m_entries ? m_entries->data() : nullptr)
			, m_size(size)
		{}

		const LogEntry* begin() const { return m_data; }
		const LogEntry* end() const { return m_data + m_size; }
		std::size_t size() const { return m_size; }
		bool empty() const { return m_size == 0; }
		const LogEntry& operator[](std::size_t index) const { return m_data[index]; }
		const LogEntry& back() const { return m_data[m_size - 1]; }

	private:
		std::shared_ptr<const std::vector<LogEntry>> m_entries;	// keeps the store alive
		const LogEntry* m_data = nullptr;
		std::size_t m_size = 0;
	};

	// One solution of the electrical engine. Immutable once published; frames share it until the next solve.
	struct ElectricalSolution
	{
		std::vector<NetworkSolver::Value> nodes;	// potential per node (RuntimeModel::nodes, then internal nodes)
		std::vector<QString> labels;				// potential label per node (L1...L3, N, PE, M); empty when none
		// Current per element, entering at its first node. The first elements are the wire segments in
		// RuntimeModel::segments order, so currents[segment] flows from segment.a to segment.b. Wires and closed
		// contacts are ideal (D-053): their currents are derived from the pin currents of each net after the solve,
		// split over parallel paths as by equal conductances per drawn wire segment and contact.
		std::vector<NetworkSolver::Value> currents;
		std::vector<std::vector<NetworkSolver::Value>> pinCurrents;	// per component: current into each pin
		int solverNodes = 0;	// unknown potentials of the solve: one per wire net, internal and fault nodes (not per point)
		// The ideal net (D-053) of each RuntimeModel node, as solved: points with the same number are joined by wires,
		// labels, ports and the closed contacts of this solve (I-045, the Phasors panel's net). Numbers are not stable
		// across solves.
		std::vector<int> nets;
	};

	// Everything at one time (03 section 6). The only thing views read.
	struct CIRCUIT_SIMULATOR_API Frame
	{
		double time = 0.0;
		std::shared_ptr<const RuntimeModel> model;
		std::shared_ptr<const ElectricalSolution> electrical;
		std::vector<SignalValue> signalValues;	// per RuntimeModel::signalTable: behaviour signals, action values, device commands
		std::vector<int> overCurrentSegments;	// wire segments marked by a short circuit, sorted
		std::vector<Diagnostic> active;			// raised runtime conditions
		RuntimeLog log;							// everything raised, cleared or reported so far
		// The recording (03 section 6, D-060 Q5; T-172), shared with the simulation without copying: one trace per
		// RuntimeModel::signalTable entry from the start of the run, then one per added trace (Simulation::addTrace).
		// A point at time t holds the value the frame at t shows.
		std::vector<Trace> traces;
		std::vector<SignalRef> addedTraces;		// the potentials, pin currents and measurements of the added traces, in order
		// Logic (T-197): the value of every logic net (RuntimeModel::logicNets), and its trace, recorded from the start of
		// the run, one point per change (D-065 Q7). Values in the trace as Logic::toSignal() gives them.
		std::vector<LogicValue> logicValues;
		std::vector<Trace> logicTraces;

		// The trace of `ref`: its signal-table entry, the trace of the logic net at a logic pin (`K3.Q`, T-197) or of a
		// logic net lane (`@SIG`, T-232), or an added potential, pin current or measurement; nullptr when not recorded.
		const Trace* trace(const SignalRef& ref) const;
		// The logic net of a pin reference (kind Potential on a logic pin) or of a net (kind Net, T-232); -1 for anything else.
		int logicNet(const SignalRef& ref) const;

		// Value of a signal; a potential or a pin current reads as a number (volt, ampere): the signed DC value
		// without an AC part, otherwise the RMS of both. A logic pin (T-197) reads its net's value: bool for a bit, a
		// number for int and real, "X" or "Z" (Logic::toSignal()); a pin current there is nullopt. A measurement (`M1.p`,
		// T-176) reads as Measurements.h computes it from the solution. A net (`@SIG`, T-232) reads as a logic pin on a logic
		// net, else as the potential of its node. nullopt when the reference names nothing in the model.
		std::optional<SignalValue> value(const SignalRef& ref) const;
		// The same by notation (03 section 6), e.g. "H1.on", "Q1.13.i".
		std::optional<SignalValue> value(const Project& project, const QUuid& root, const QString& notation) const;
	};

	// Mutable runtime state of one compiled model (03 section 9). Single-threaded and deterministic: the same
	// model and stimuli give the same frames. The SimulationRunner (T-018) owns it and adds the threading.
	// Runtime diagnostics (source Runtime, located at the part, wire or element; time = start of the step):
	//   conditions (raised and cleared):
	//     runtime.overvoltage     volts, rated volts         warning, at the load or coil
	//     runtime.phaseMissing    live windings              warning, at the three-phase motor
	//     runtime.motorOverload   amperes, rated amperes     warning, at the three-phase motor (above 1.05 x rated current)
	//     runtime.logicConflict   value, value               error, at every driving part of a logic net whose drivers set
	//                                                        two different known values (the net is X) at the end of the
	//                                                        step's settle; the first two values in text order (T-197, D-065 Q3)
	//     runtime.logicOscillation delta cycles              error, at the drivers of the nets still changing after
	//                                                        LogicEngine::deltaLimit (64) delta cycles; the nets keep their
	//                                                        last values and the run goes on (T-197, D-065 Q1)
	//   events (stay in the log):
	//     runtime.shortCircuit    amperes, limit amperes     error, at the source or transformer, then the over-current wires and contacts
	//                                                        (a source looped by ideal connections draws voltage / faultResistance)
	//     runtime.protectionTripped cause, amperes, setting  warning, at the MCB or motor protection switch (cause thermal
	//                                                        or magnetic; amperes = largest pole current of the trip step)
	//     runtime.logicDivisionByZero dividend             warning, at an IEC DIV block (T-199): its divisor became 0 (int or
	//                                                        real); the output is X while it stays 0 (reported once per occurrence)
	//     sim.notTunable          parameter key             warning, at the part: a SetParameter stimulus for a parameter
	//                                                        that is not tunable (not declared so, or the behaviour does not take it)
	//     runtime.singular        -                          error, at the elements of the failing equation
	//     runtime.noConvergence   -                          error, at the element that moved most
	//     sim.traceTruncated      limit points               info, no location: the recording reached its limit and
	//                                                        drops its oldest points from now on (once per simulation)
	// Recording (T-172, D-060 Q5): every signal-table entry (behaviour signals, action values, device commands) is
	// recorded from the start, one point per change (exact), appended at the end of each step and stamped with the
	// time after it; added potentials and pin currents are sampled every step and stored on a relative change above
	// 1e-9. At most TraceRecorder::defaultLimit points over all traces (TraceRecorder::enforceLimit()).
	// Logic (T-197, D-065 Q1): phase 3b of the step, after the electrical solve and its settle passes and before
	// `update`, settles the logic nets event-driven (LogicEngine: delta cycles, at most 64); the logic parts evaluated in
	// the step commit their state in step 5, next to the device commands. Logic reads this step's electrical solution;
	// electrical parts read logic values (StepContext::logic) at the next step's applyActions (one-step rule). Every logic
	// net is recorded from the start, change-encoded (Frame::logicTraces).
	class CIRCUIT_SIMULATOR_API Simulation
	{
	public:
		static constexpr double defaultStep = 1e-3;	// s; becomes a project simulation setting
		// Extra solves per step for parts that settle on the solution (ElectricalPart::settle, I-046); a part still
		// moving after them is solved at the next step.
		static constexpr int settlePasses = 3;

		// `model` is a compile result without errors (not null).
		explicit Simulation(std::shared_ptr<const RuntimeModel> model, double step = defaultStep);
		~Simulation();
		Simulation(const Simulation&) = delete;
		Simulation& operator=(const Simulation&) = delete;

		// Queues a stimulus; same-time stimuli apply in posting order.
		void post(const Stimulus& stimulus);
		// Exactly one fixed step.
		void step();
		// Whole steps for `seconds`, then publishes a frame.
		void advance(double seconds);
		double time() const;
		std::shared_ptr<const Frame> frame() const;

		// Every applied stimulus with the time it was applied at; posting them to a new simulation replays it.
		const std::vector<Stimulus>& stimulusLog() const;
		// Solves of the electrical engine so far.
		int solveCount() const;

		// Records a potential, a pin current or a measurement (SignalRef::sampled()) from now on, starting with its value
		// now; publishes a frame that has it. A signal-table entry and a logic pin (its net, T-197) are recorded anyway:
		// true and nothing changes. A net (T-232): true for a logic net (recorded anyway), false for an electrical one (not
		// recorded). False when `ref` names nothing in the model.
		bool addTrace(const SignalRef& ref);
		// Stops an added trace and publishes a frame without it; false when `ref` is not an added trace.
		bool removeTrace(const SignalRef& ref);
		std::vector<SignalRef> addedTraces() const;
		// The cap on the recorded points (default TraceRecorder::defaultLimit); for tests.
		void setTraceLimit(std::size_t points);

		// Snapshots (Q12, T-183). snapshot(): a copy of the state at the current time: a clone of every behaviour, the
		// inputs and analog values, the signal values and device commands, the queued stimuli, the last solution with its
		// elements, the active conditions and short-circuit marks, and the solver's pattern (not its factorisation). The
		// recording, the stimulus log and the runtime log are not copied: they only grow, so the snapshot keeps their
		// length at its time.
		std::shared_ptr<const SimulationSnapshot> snapshot() const;
		// Back to the time of `saved` (taken from this simulation): its state, the stimulus log and runtime log cut to
		// their length then and every trace cut to its time (so a saved recording replays the restored history). The
		// electrical engine is marked dirty, so the first step after it solves again, and a frame is published. The added
		// traces stay as they are now; one left without a point starts again with its value at that time.
		void restore(const SimulationSnapshot& saved);

	private:
		void publish();

		std::unique_ptr<SimulationState> m_state;
	};
}
