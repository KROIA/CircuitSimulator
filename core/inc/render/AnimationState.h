// @file AnimationState.h
// @brief Animation state of symbols (02-definition-format section 7, 04-file-format section 2b, 05 section 7): the
// values the animation rules drive, with running transitions and accumulated rate rules, on simulation time.
//
// One per view or run, next to the frames; not part of the simulation and not part of the renderer. The renderer
// draws the values it is given.
#pragma once

#include "simulation/Runtime.h"
#include <functional>
#include <memory>
#include <optional>

namespace CircuitSimulator
{
	// The value one rule drives at the moment.
	struct AnimatedValue
	{
		// Numbers and points: the eased value. Bools and tokens: the value being moved to.
		SymbolValue value;
		// Bools and tokens: the value being left while `mix` < 1 (the renderer blends colours; visible stays on
		// until the transition ends).
		SymbolValue previous;
		double mix = 1.0;	// eased progress of the running transition; 1 = done
	};

	// Rules are numbered per symbol, depth-first in drawing order: a shape's own rules, then those of the shapes in
	// it (a group). Rules of unknown kind or target keep their number and drive nothing.
	//
	// Semantics (04 section 2b):
	// - state: the first matching state's value, else the drawn value. Entering state S takes S's duration;
	//   going back to the drawn value takes the left state's `leave`; a state without its own transition uses the
	//   rule's. (Between two states, entering wins.)
	// - proportional: base + factor * signal; a rule transition eases every change of that value.
	// - rate: drawn value + the integral of factor * signal over simulation time (rotation wraps at 360).
	// - Signals read as numbers: bool 0/1, choice 0. A missing signal reads as 0 / off.
	// - The first evaluation of a rule takes its value at once; a jump back in time starts over.
	// - Paused: running transitions finish at once, new values apply at once, rate rules stand still.
	class CIRCUIT_SIMULATOR_API AnimationState
	{
	public:
		// The value of a signal of the instance being evaluated ("on", "closed", "speed"); nullopt = missing.
		using Signals = std::function<std::optional<SignalValue>(const QString& signal)>;

		AnimationState();
		~AnimationState();
		AnimationState(const AnimationState&) = delete;
		AnimationState& operator=(const AnimationState&) = delete;

		// Every instance with a symbol on every sheet of `block`, which sits at `blockPath` in the frame's model,
		// from the frame's signals at the frame's time. `standard` picks the symbol (missing: IEC).
		void update(const Project& project, const Definition& block, const InstancePath& blockPath, const Frame& frame,
					const QString& standard = QStringLiteral("IEC"));
		// One instance: the rules of `symbol` from `signalOf` at simulation time `time` (seconds).
		void update(const InstancePath& blockPath, Id instance, const Symbol& symbol, const Signals& signalOf, double time);

		void setPaused(bool paused);
		bool paused() const;
		// Forgets everything (a new run).
		void clear();

		// The value of rule `rule` of an instance (the drawn value while no state matches); nullptr when the rule
		// was never evaluated or is unknown. On a group, the drawn stroke and fill are "" (= the shapes' own).
		const AnimatedValue* value(const InstancePath& blockPath, Id instance, std::size_t rule) const;

	private:
		struct Data;
		std::unique_ptr<Data> m_data;
	};

	// The symbol of `definition` in `standard`, else its IEC symbol; nullptr when it has neither.
	CIRCUIT_SIMULATOR_API const Symbol* symbolOf(const Definition& definition, const QString& standard = QStringLiteral("IEC"));
}
