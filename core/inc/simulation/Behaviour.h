// @file Behaviour.h
// @brief Behaviour interfaces (03-simulation-engine, section 3): the step context, the electrical network a part
// stamps into, and the factory. Internal to the core: the Simulation drives the behaviours, nothing else does.
#pragma once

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

	private:
		SimulationState& m_state;
		int m_component;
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
		// Simulation then logs sim.notTunable). A taken value marks the electrical engine dirty, so the step re-solves.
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

	// The behaviour of a component; nullptr when its behaviour has no implementation yet (the component is inert).
	std::unique_ptr<Behaviour> createBehaviour(const RuntimeModel::Component& component);
	// The behaviour keys that have an implementation (createBehaviour gives an object), sorted; for the snapshot tests.
	CIRCUIT_SIMULATOR_API QStringList implementedBehaviours();
}
