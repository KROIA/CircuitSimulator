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
	// - proportional: base + factor * signal; a rule transition eases every change of that value. On target text
	//   (T-178) the value is that number formatted into the rule's `format` (valueRuleText()), a QString; it never
	//   eases and is formatted again only when one of the signals it reads changed.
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

	// The no-value text of a value-text rule: an em dash.
	CIRCUIT_SIMULATOR_API QString noValueText();

	// The text of a value-text rule (target text, T-178). `value` is base + factor * the rule's signal.
	// - "{value}" is the number with 3 significant digits, "{value:N}" with N (1 to 9), zeros kept: 24 -> "24.0". From
	//   1000 up and below 1 the number takes an SI prefix (n µ m k M G, mantissa 1 to below 1000; below 1e-9 it reads 0).
	//   When the placeholder is followed by one space and a unit, the prefix joins the unit ("{value} V" -> "12.3 mV"),
	//   else it follows the number (as the symbol texts of T-181). The decimal separator is a point.
	// - Any other "{name}" is the signal `name` as text (`other`: nullptr or a missing signal -> empty), filled in first,
	//   so "{value} {unit}" with unit "Ω" reads "470 Ω".
	// - Without a number the whole text is noValueText(); a text value that is not empty (an instrument's "OL") is shown
	//   as it is. A bool reads 0 or 1.
	CIRCUIT_SIMULATOR_API QString valueRuleText(const QString& format, const std::optional<SignalValue>& value,
												const AnimationState::Signals& other = {});

	// The text a text shape shows: the value of its text rule (`value`, from AnimationState::value(); its last one when
	// it has several), noValueText() when it has a text rule without a value (not simulating), else its own text.
	CIRCUIT_SIMULATOR_API QString shownText(const SymbolShape& shape, const AnimatedValue* value);

	// The symbol of `definition` in `standard`, else its IEC symbol; nullptr when it has neither.
	CIRCUIT_SIMULATOR_API const Symbol* symbolOf(const Definition& definition, const QString& standard = QStringLiteral("IEC"));
}
