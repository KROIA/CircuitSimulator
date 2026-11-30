// @file Behaviour.h
// @brief Behaviour interfaces (03-simulation-engine, section 3): the step context, the electrical network a part
// stamps into, the logic part interface and its context (T-197), and the factory. Internal to the core: the Simulation
// drives the behaviours, nothing else does.
#pragma once

#include "simulation/LogicValue.h"
#include "simulation/Runtime.h"
#include <cmath>
#include <memory>
#include <type_traits>

namespace CircuitSimulator
{
	// What over-current and the short-circuit limit compare: |DC| + |AC phasor|, as the web app.
	inline double currentMagnitude(const NetworkSolver::Value& value)
	{
		return std::abs(value.dc) + std::abs(value.ac);
	}

	// RMS of a DC value plus an AC phasor (the phasors are RMS), as the web app's hypot(dc, re, im).
	inline double effective(const NetworkSolver::Value& value)
	{
		return std::hypot(value.dc, std::abs(value.ac));
	}

	// Where an electrical part adds its elements, rebuilt on every solve. A terminal is a pin of the part
	// (index in declared order), `ground` (the reference) or a node from internalNode(). The add functions
	// return the element number, valid until the next rebuild.
	class ElectricalNetwork
	{
	public:
		static constexpr int ground = -1;
		// Floor of a resistance from a rating (rated voltage^2 / power), so a power of 0 stays finite. Wires and
		// closed contacts are ideal (D-053); this is no longer the web app's R_WIRE.
		static constexpr double minimumResistance = 1e-2;
		static constexpr double anchorResistance = 1e7;	// web app R_ANCHOR: keeps a floating secondary near the reference
		// In series with a voltage source or a transformer secondary while ideal connections and sources loop it
		// (a short, or ideal sources in parallel), which has no finite solution otherwise: a short draws
		// voltage / faultResistance, whatever the drawing (D-053).
		static constexpr double faultResistance = 0.1;

		ElectricalNetwork(SimulationState& state, int component)
			: m_state(state)
			, m_component(component)
		{}

		int resistance(int a, int b, double ohm);
		// An impedance (T-175): `dcOhm` in the DC pass (std::numeric_limits<double>::infinity(): open, a capacitor),
		// `acOhm` in the AC pass, e.g. R + j omega L with omega = 2 pi frequency().
		int impedance(int a, int b, double dcOhm, NetworkSolver::Complex acOhm);
		// A closed contact pole between two pins: an ideal connection like a wire (its pins become one solver node);
		// it carries the potential labels, its current is derived after the solve and checked for over-current.
		int connection(int a, int b);
		int voltageSource(int plus, int minus, double dc, NetworkSolver::Complex ac = {});
		int transformer(int a, int b, int secondaryA, int secondaryB, double ratio);
		int tie(int terminal);
		int internalNode();
		// Names the potential of a terminal (L1...L3, N, PE, M); it spreads through wires and connections.
		void label(int terminal, const QString& name);
		// Hz of the AC pass: the `frequency` of the model's AC sources (one for the whole model, compile refuses mixed
		// frequencies with compile.mixedFrequencies; a transformer passes it through). 50 without an AC source.
		double frequency() const;

	private:
		SimulationState& m_state;
		int m_component;
	};

	// What a behaviour sees of the simulation while it runs: its own actions, its part of the solution,
	// its signals and its diagnostics. Created by the Simulation for one component at a time.
	class StepContext
	{
	public:
		StepContext(SimulationState& state, int component)
			: m_state(state)
			, m_component(component)
		{}

		double dt() const;
		double time() const;					// start of the step
		bool action(const QString& key) const;	// value of the action this step; false when the part has no such action
		// Value of an analog action this step (T-180), within its range; 0 when the part has no such analog action.
		double analog(const QString& key) const;
		NetworkSolver::Value potential(int pin) const;
		NetworkSolver::Value current(int element) const;	// of an element from stamp(); zero for -1
		void setSignal(const QString& name, const SignalValue& value);
		// The elements of this part changed: the electrical engine rebuilds and solves at its next turn
		// (this step when called from applyActions()).
		void markDirty();
		// Runtime condition of this part: raised once, logged, active until cleared (03 section 7).
		void raise(const QString& code, const QStringList& arguments, Diagnostic::Severity severity = Diagnostic::Severity::Warning);
		void clear(const QString& code);
		// New arguments for an active condition of this part (a value that moves while it lasts, I-046); the log keeps
		// the arguments it was raised with. Nothing happens when the condition is not active.
		void setArguments(const QString& code, const QStringList& arguments);
		// Runtime event of this part: logged once, never active (e.g. a protective device's trip).
		void report(const QString& code, const QStringList& arguments, Diagnostic::Severity severity = Diagnostic::Severity::Warning);
		// Short-circuit event (D3): an error naming this part plus the wires and contacts that carry more than
		// `limit`; those wire segments stay marked in the frames until clearShortCircuit().
		void reportShortCircuit(double current, double limit);
		void clearShortCircuit();
		// Logic (T-197). The value of the logic net at a pin as an input reads it (Z as 0 of the net's type; X stays X),
		// as the last settle (phase 3b) left it: a bridge output reads it in applyActions(), one step after the logic set
		// it (one-step rule). A pin of another domain reads bit 0.
		LogicValue logic(int pin) const;
		// Evaluates this part's LogicPart at the next settle: in this step when called from applyActions() (an action or
		// a setting changed what it outputs), else in the next step.
		void wakeLogic();

	private:
		SimulationState& m_state;
		int m_component;
	};

	// What a logic part sees while the logic engine evaluates or commits it (T-197, D-065 Q1): the values of its logic
	// pins, its output writes, the time, its actions and (bridge inputs) the electrical solution of this step. Its
	// committed state is its own members: evaluate() reads them (it is const), commit() changes them.
	class LogicContext
	{
	public:
		LogicContext(SimulationState& state, int component, bool committing)
			: m_state(state)
			, m_component(component)
			, m_committing(committing)
		{}

		double dt() const;
		double time() const;	// start of the step
		bool committing() const { return m_committing; }
		// The part's pins (indices 0 .. pinCount() - 1, in declared order): logic or another domain, output or input. The
		// outputs are the pins named by behaviourLogicOutputs(); every other logic pin is an input.
		int pinCount() const;
		bool isLogic(int pin) const;
		bool isOutput(int pin) const;
		// The net value at a pin as an input reads it: Z (no driver) as 0 of the net's type, X as X. An unconnected input
		// reads 0 (its net has no driver). A pin of another domain reads bit 0.
		LogicValue input(int pin) const;
		// The net value at a pin as it is (Z: no driver).
		LogicValue value(int pin) const;
		// Drives an output pin (one of behaviourLogicOutputs()); ignored on other pins and in commit().
		void output(int pin, const LogicValue& value);
		// Evaluate this part again at the next step's settle (a timer or a clock that counts on).
		void wakeNextStep();
		bool action(const QString& key) const;			// as StepContext::action
		NetworkSolver::Value potential(int pin) const;	// this step's electrical solution (a bridge input, readsElectrical())
		// Runtime conditions and events of this part, as StepContext. Report an event from commit(): evaluate() may run
		// several times per step.
		void raise(const QString& code, const QStringList& arguments, Diagnostic::Severity severity = Diagnostic::Severity::Warning);
		void clear(const QString& code);
		void report(const QString& code, const QStringList& arguments, Diagnostic::Severity severity = Diagnostic::Severity::Warning);

	private:
		SimulationState& m_state;
		int m_component;
		bool m_committing;
	};

	template <typename Derived>
	class BehaviourOf;

	// Every behaviour (02 section 1). One per component; all its state lives in the object, by value: a snapshot (T-183)
	// is a clone() of each behaviour. Only BehaviourOf derives from it (its constructor is private), so every behaviour
	// gets clone() from there and a new one cannot forget it.
	class Behaviour
	{
	public:
		virtual ~Behaviour() = default;
		// A copy with the same state (Simulation::snapshot, Q12). BehaviourOf implements it; a behaviour holds no pointer
		// or reference into the network or other behaviours (element numbers of its last stamp are plain values that
		// belong to the solution the snapshot copies along).
		virtual std::unique_ptr<Behaviour> clone() const = 0;
		// Step 2, right after the actions are set and before the engines solve: react to the actions
		// (a contact switches here, so it conducts in the same step).
		virtual void applyActions(StepContext&) {}
		// Step 4: read the solution and the actions, advance the own state by dt, set the signals.
		virtual void update(StepContext& ctx) = 0;
		// Step 1, a SetParameter stimulus for a parameter the definition declares tunable (D8, T-180): takes the new
		// value and returns true, or returns false when this behaviour cannot change `key` while running (the
		// Simulation then logs sim.notTunable). A taken value marks the electrical engine dirty, so the step re-solves, and
		// schedules the part's LogicPart (if any) for this step's logic settle.
		virtual bool setParameter(const QString& key, const LiteralValue& value)
		{
			CS_UNUSED(key);
			CS_UNUSED(value);
			return false;
		}

	private:
		template <typename Derived>
		friend class BehaviourOf;

		Behaviour() = default;
		Behaviour(const Behaviour&) = default;
		Behaviour& operator=(const Behaviour&) = default;
	};

	// The base of every behaviour: `class Coil : public BehaviourOf<Coil>, public ElectricalPart`. Its clone() copies
	// the whole object, so a member added later is in the snapshot without further code.
	template <typename Derived>
	class BehaviourOf : public Behaviour
	{
	public:
		std::unique_ptr<Behaviour> clone() const final
		{
			static_assert(std::is_base_of_v<BehaviourOf<Derived>, Derived>, "BehaviourOf<T>: T must derive from BehaviourOf<T>");
			static_assert(std::is_copy_constructible_v<Derived>, "a behaviour must be copyable (snapshots)");
			return std::make_unique<Derived>(static_cast<const Derived&>(*this));
		}
	};

	// Behaviours with electrical pins.
	class ElectricalPart
	{
	public:
		virtual ~ElectricalPart() = default;
		// Adds the elements for the current state.
		virtual void stamp(ElectricalNetwork& net) = 0;
		// Step 3, after a solve and before any update (I-046): a part whose element values depend on the solution in the
		// same step (the current limit of a power supply) reads the solution, re-sets its values and calls markDirty();
		// the engine then solves again, at most Simulation::settlePasses times per step. It must not advance time.
		virtual void settle(StepContext& ctx)
		{
			CS_UNUSED(ctx);
		}
	};

	// Behaviours with logic pins (T-197, D-065 Q1). The engine evaluates a part in phase 3b when it is scheduled (first
	// step, an input net changed, wakeNextStep(), StepContext::wakeLogic(), a taken tunable parameter, or every solve for
	// readsElectrical()), possibly several times per step (delta cycles), and commits each evaluated part once in step 5.
	class LogicPart
	{
	public:
		virtual ~LogicPart() = default;
		// A pure function of (inputs now, committed state, time): writes every output with LogicContext::output(). Same
		// inputs, same outputs, so re-evaluation inside the delta cycles is idempotent and the part order never matters.
		virtual void evaluate(LogicContext& ctx) const = 0;
		// Step 5, once per step for a part evaluated in it: takes the state for the next step (a timer's elapsed time, an
		// edge detector's last input) from the settled inputs. Outputs cannot be written here; a changed state that changes
		// an output needs ctx.wakeNextStep().
		virtual void commit(LogicContext& ctx)
		{
			CS_UNUSED(ctx);
		}
		// evaluate() reads the electrical solution (a bridge input): evaluated in every step in which the electrical engine
		// solved.
		virtual bool readsElectrical() const { return false; }
	};

	// The behaviour of a component; nullptr when its behaviour has no implementation yet (the component is inert).
	std::unique_ptr<Behaviour> createBehaviour(const RuntimeModel::Component& component);
	// The behaviour keys that have an implementation (createBehaviour gives an object), sorted; for the snapshot tests.
	CIRCUIT_SIMULATOR_API QStringList implementedBehaviours();
}
