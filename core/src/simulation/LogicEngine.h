// @file LogicEngine.h
// @brief The logic engine (T-197, D-065 Q1-Q3; 03-simulation-engine sections 3 and 4): net values, the event queue,
// delta cycles and the conflict and oscillation findings. Internal to the core (not installed): the Simulation owns one
// and drives it in phase 3b of the step; the behaviours see it through LogicContext and StepContext::logic().
#pragma once

#include "simulation/Compile.h"
#include "simulation/LogicValue.h"
#include <functional>
#include <memory>

namespace CircuitSimulator
{
	// Event-driven settle of the logic nets inside one step. A part is evaluated when it is scheduled: at the first step
	// (every logic part), when a net it reads changed, when it asked to be woken at the next step (a timer), when its
	// behaviour woke it (an action, a tunable parameter) or, for a part that reads the electrical solution, in every step
	// in which the electrical engine solved. A delta cycle evaluates every scheduled part against the net values at its
	// start; the outputs they write re-resolve their nets afterwards, and every net that changed schedules its readers
	// for the next delta cycle. So the order of the parts never matters. The step's settle ends when nothing is scheduled,
	// or after `deltaLimit` cycles: the nets keep their last values, the parts still scheduled stay so for the next step,
	// and the drivers of the nets that changed in the second half of the cycles are reported as oscillating.
	// Copyable by value (snapshots): the topology is shared and immutable, the rest is plain state.
	class LogicEngine
	{
	public:
		static constexpr int deltaLimit = 64;	// delta cycles per step (D-065 Q1)

		// What a settle changed in the findings, for the Simulation to raise and clear (sorted by component).
		struct Findings
		{
			std::vector<std::pair<int, QStringList>> conflictsRaised;	// component, the first two clashing values in text order
			std::vector<int> conflictsCleared;
			std::vector<int> oscillationRaised;
			std::vector<int> oscillationCleared;
		};

		LogicEngine() = default;
		// `logicParts`: per component, 1 when its behaviour is a LogicPart; `electricalReaders`: 1 when it reads the
		// electrical solution in evaluate (a bridge input). Every logic part is scheduled for the first step.
		LogicEngine(const RuntimeModel& model, const std::vector<char>& logicParts, const std::vector<char>& electricalReaders);

		// No logic net and no logic part: the step skips phase 3b.
		bool empty() const { return !m_topology || (m_state.nets.empty() && m_topology->logicParts.empty()); }
		std::size_t netCount() const { return m_state.nets.size(); }
		const std::vector<LogicValue>& netValues() const { return m_state.nets; }

		// The net of a pin of a component; -1 for a pin of another domain.
		int netOf(int component, int pin) const;
		// The pin is an output of its net (compile: behaviourLogicOutputs()).
		bool isOutput(int component, int pin) const;
		// The value of the net at a pin as it is (Z: no driver), and as an input reads it (Z as 0 of the net's type).
		// A pin of another domain reads Z and bit 0.
		LogicValue value(int component, int pin) const;
		LogicValue read(int component, int pin) const;
		// An output pin's driver value; ignored for a pin that is not an output of its net (compile: behaviourLogicOutputs()).
		void write(int component, int pin, const LogicValue& value);

		// Evaluate `component` at the next settle (this step's, when it has not run yet).
		void schedule(int component);
		// Evaluate `component` at the next step's settle (a timer that counts on).
		void wakeNextStep(int component);
		// Schedules the parts that read the electrical solution (the engine solved in this step).
		void scheduleElectricalReaders();
		bool idle() const { return m_state.pending.empty(); }

		// Phase 3b: delta cycles until nothing is scheduled or the limit; `evaluate(component)` runs a part's
		// LogicPart::evaluate, which writes its outputs through write(). Returns the changes of the findings.
		Findings settle(const std::function<void(int)>& evaluate);
		// The parts evaluated since the last call, ascending (their commit is due), and forgets them.
		std::vector<int> takeEvaluated();
		// After the commits: the parts woken for the next step (wakeNextStep()) are scheduled.
		void endStep();

		// Nets whose value changed since the last call (for the recording), in the order they changed; forgets them.
		std::vector<int> takeChanged();

	private:
		struct Topology
		{
			std::vector<int> pinBase;		// per component: first index into pinNet and pinSlot; one more entry at the end
			std::vector<int> pinNet;		// per component pin: its logic net, -1 for another domain
			std::vector<int> pinSlot;		// per component pin: its driver slot when it is an output, else -1
			std::vector<int> slotFirst;		// per net: its driver slots slotFirst[n] .. slotFirst[n + 1] - 1 (net by net)
			std::vector<int> slotComponent;	// per driver slot: the component
			std::vector<int> readerFirst;	// per net: readers[readerFirst[n] .. readerFirst[n + 1] - 1]
			std::vector<int> readers;		// logic parts with an input on the net, ascending, once each
			std::vector<LogicValue> zero;	// per net: what an input reads on Z (0 of its type)
			std::vector<int> logicParts;	// ascending
			std::vector<int> electricalReaders;	// ascending
		};

		struct State
		{
			std::vector<LogicValue> nets;		// per net: the settled value
			std::vector<LogicValue> drivers;	// per driver slot: what the output writes (Z until its first evaluate)
			std::vector<char> scheduled;		// per component: in `pending`
			std::vector<int> pending;			// the queue: parts to evaluate at the next delta cycle
			std::vector<char> woken;			// per component: in `nextStep`
			std::vector<int> nextStep;			// parts to schedule after this step's commit
			std::vector<char> conflict;			// per net: two known drivers clash
			std::vector<int> conflicts;			// per component: its nets in conflict (runtime.logicConflict while > 0)
			std::vector<char> oscillating;		// per component: runtime.logicOscillation active
			// Within one step (empty between steps):
			std::vector<char> evaluated;		// per component: in `evaluatedList`
			std::vector<int> evaluatedList;
			std::vector<char> touched;			// per net: a driver was written in this settle
			std::vector<int> touchedList;
			std::vector<char> dirty;			// per net: a driver was written in this delta cycle
			std::vector<int> dirtyList;
			std::vector<char> changed;			// per net: in `changedList`
			std::vector<int> changedList;
		};

		QStringList clash(int net) const;

		std::shared_ptr<const Topology> m_topology;
		State m_state;
	};
}
