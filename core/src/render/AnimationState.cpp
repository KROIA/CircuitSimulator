// @file AnimationState.cpp
// @brief Evaluation of symbol animation rules with eased transitions on simulation time.
#include "render/AnimationState.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace CircuitSimulator
{
	namespace
	{
		// The state of one rule of one instance.
		struct Slot
		{
			bool started = false;
			int state = -1;			// state rules: index of the matched state; -1 = none (drawn value)
			SymbolValue target;
			SymbolValue from;		// value when the running transition began
			double start = 0.0;		// simulation time the running transition began
			double duration = 0.0;	// of the running transition; 0 = none running
			SymbolTransition::Easing easing = SymbolTransition::Easing::Linear;
			AnimatedValue shown;
		};

		struct Entry
		{
			bool started = false;
			double time = 0.0;	// of the last update
			std::vector<Slot> rules;	// by rule number
		};

		double toNumber(const std::optional<SignalValue>& value)
		{
			if (!value)
				return 0.0;
			if (const bool* flag = std::get_if<bool>(&*value))
				return *flag ? 1.0 : 0.0;
			if (const double* number = std::get_if<double>(&*value))
				return *number;
			return 0.0;
		}

		bool truthy(const std::optional<SignalValue>& value)
		{
			if (!value)
				return false;
			if (const QString* text = std::get_if<QString>(&*value))
				return !text->isEmpty();
			return toNumber(value) != 0.0;
		}

		bool matches(const SymbolCondition& condition, const AnimationState::Signals& signalOf)
		{
			const std::optional<SignalValue> value = signalOf ? signalOf(condition.signal) : std::nullopt;
			switch (condition.test)
			{
			case SymbolCondition::Test::On:
				return truthy(value);
			case SymbolCondition::Test::Off:
				return !truthy(value);
			case SymbolCondition::Test::Equal:
			case SymbolCondition::Test::Greater:
			case SymbolCondition::Test::Less:
				break;
			}
			if (!value)
				return false;
			const QString* text = std::get_if<QString>(&*value);
			const QString* expected = std::get_if<QString>(&condition.value);
			if (text || expected)
				return condition.test == SymbolCondition::Test::Equal && text && expected && *text == *expected;
			const double number = toNumber(value);
			const double reference = std::holds_alternative<bool>(condition.value) ? (std::get<bool>(condition.value) ? 1.0 : 0.0)
																				   : std::get<double>(condition.value);
			switch (condition.test)
			{
			case SymbolCondition::Test::Greater:
				return number > reference;
			case SymbolCondition::Test::Less:
				return number < reference;
			default:
				return number == reference;
			}
		}

		SymbolValue drawnValue(const SymbolShape& shape, SymbolRule::Target target)
		{
			const bool group = shape.type == SymbolShape::Type::Group;
			switch (target)
			{
			case SymbolRule::Target::Visible:
				return true;
			case SymbolRule::Target::Opacity:
				return 1.0;
			case SymbolRule::Target::Stroke:
				return group ? QString() : shape.stroke;
			case SymbolRule::Target::Fill:
				return group ? QString() : shape.fill;
			case SymbolRule::Target::Offset:
				return QPointF(0, 0);
			case SymbolRule::Target::Scale:
				return QPointF(1, 1);
			case SymbolRule::Target::Rotation:
			case SymbolRule::Target::DashOffset:
			case SymbolRule::Target::Glow:
				break;
			}
			return 0.0;
		}

		// a + b * s for numbers and points (a number b moves both coordinates of a point a); else a.
		SymbolValue addScaled(const SymbolValue& a, const SymbolValue& b, double s)
		{
			const double* an = std::get_if<double>(&a);
			const double* bn = std::get_if<double>(&b);
			const QPointF* ap = std::get_if<QPointF>(&a);
			const QPointF* bp = std::get_if<QPointF>(&b);
			if (an && bn)
				return *an + *bn * s;
			if (ap && bp)
				return *ap + *bp * s;
			if (ap && bn)
				return *ap + QPointF(*bn, *bn) * s;
			return a;
		}

		// Numbers and points move continuously; bools and tokens switch (their previous value is kept for blending).
		bool continuous(const SymbolValue& a, const SymbolValue& b)
		{
			return (std::holds_alternative<double>(a) && std::holds_alternative<double>(b))
				|| (std::holds_alternative<QPointF>(a) && std::holds_alternative<QPointF>(b));
		}

		double eased(double progress, SymbolTransition::Easing easing)
		{
			if (easing == SymbolTransition::Easing::EaseInOut)
				return progress * progress * (3.0 - 2.0 * progress);	// smoothstep
			return progress;
		}

		void snap(Slot& slot, const SymbolValue& target)
		{
			slot.target = target;
			slot.duration = 0.0;
			slot.shown.value = target;
			slot.shown.previous = target;
			slot.shown.mix = 1.0;
		}

		// Moves the shown value along the running transition to `time`.
		void advance(Slot& slot, double time)
		{
			if (slot.duration <= 0.0)
				return;
			const double progress = std::clamp((time - slot.start) / slot.duration, 0.0, 1.0);
			if (progress >= 1.0)
			{
				snap(slot, slot.target);
				return;
			}
			const double e = eased(progress, slot.easing);
			slot.shown.mix = e;
			if (continuous(slot.from, slot.target))
			{
				slot.shown.value = addScaled(slot.from, addScaled(slot.target, slot.from, -1.0), e);
				slot.shown.previous = slot.shown.value;
			}
			else
			{
				slot.shown.value = slot.target;
				slot.shown.previous = slot.from;
			}
		}

		void begin(Slot& slot, const SymbolValue& target, double duration, SymbolTransition::Easing easing, double time, bool paused)
		{
			if (paused || duration <= 0.0)
			{
				snap(slot, target);
				return;
			}
			// From what is on screen now: the eased value, or the nearer side of a running switch.
			slot.from = continuous(slot.shown.value, target) || slot.shown.mix >= 0.5 ? slot.shown.value : slot.shown.previous;
			slot.target = target;
			slot.start = time;
			slot.duration = duration;
			slot.easing = easing;
			advance(slot, time);
		}

		const SymbolTransition* transitionOf(const SymbolRule& rule, int state)
		{
			if (state >= 0 && rule.states[std::size_t(state)].transition)
				return &*rule.states[std::size_t(state)].transition;
			return rule.transition ? &*rule.transition : nullptr;
		}

		void evaluate(Slot& slot, const SymbolShape& shape, const SymbolRule& rule, const AnimationState::Signals& signalOf, double time,
					  double dt, bool paused)
		{
			if (rule.kind == SymbolRule::Kind::Unknown)
			{
				slot.started = false;
				return;
			}
			const SymbolValue drawn = drawnValue(shape, rule.target);
			switch (rule.kind)
			{
			case SymbolRule::Kind::State:
			{
				int match = -1;
				for (std::size_t i = 0; i < rule.states.size() && match < 0; ++i)
					if (matches(rule.states[i].when, signalOf))
						match = int(i);
				const SymbolValue target = match >= 0 ? rule.states[std::size_t(match)].value : drawn;
				if (!slot.started)
					snap(slot, target);
				else if (match != slot.state)
				{
					// Entering a state takes its duration; back to the drawn value takes the left state's leave.
					double duration = 0.0;
					SymbolTransition::Easing easing = SymbolTransition::Easing::Linear;
					if (const SymbolTransition* t = transitionOf(rule, match >= 0 ? match : slot.state))
					{
						duration = match >= 0 ? t->duration : t->leave.value_or(t->duration);
						easing = t->easing;
					}
					begin(slot, target, duration, easing, time, paused);
				}
				else if (!(target == slot.target))
					snap(slot, target);
				slot.state = match;
				break;
			}
			case SymbolRule::Kind::Proportional:
			{
				const SymbolValue target = addScaled(rule.base, rule.factor, toNumber(signalOf ? signalOf(rule.signal) : std::nullopt));
				if (!slot.started)
					snap(slot, target);
				else if (!(target == slot.target))
					begin(slot, target, rule.transition ? rule.transition->duration : 0.0,
						  rule.transition ? rule.transition->easing : SymbolTransition::Easing::Linear, time, paused);
				break;
			}
			case SymbolRule::Kind::Rate:
			{
				SymbolValue value = slot.started ? slot.shown.value : drawn;
				if (slot.started && !paused && dt > 0.0)
					value = addScaled(value, rule.factor, toNumber(signalOf ? signalOf(rule.signal) : std::nullopt) * dt);
				if (rule.target == SymbolRule::Target::Rotation)
					if (double* angle = std::get_if<double>(&value))
						*angle = std::fmod(*angle, 360.0);
				snap(slot, value);
				break;
			}
			case SymbolRule::Kind::Unknown:
				break;
			}
			slot.started = true;
			advance(slot, time);
		}

		bool hasRules(const std::vector<SymbolShape>& shapes)
		{
			return std::any_of(shapes.begin(), shapes.end(),
							   [](const SymbolShape& shape) { return !shape.rules.empty() || hasRules(shape.shapes); });
		}
	}

	struct AnimationState::Data
	{
		bool paused = false;
		std::map<std::pair<InstancePath, Id>, Entry> entries;

		void walk(Entry& entry, const std::vector<SymbolShape>& shapes, std::size_t& index, const Signals& signalOf, double time, double dt)
		{
			for (const SymbolShape& shape : shapes)
			{
				for (const SymbolRule& rule : shape.rules)
				{
					if (entry.rules.size() <= index)
						entry.rules.resize(index + 1);
					evaluate(entry.rules[index++], shape, rule, signalOf, time, dt, paused);
				}
				walk(entry, shape.shapes, index, signalOf, time, dt);
			}
		}
	};

	AnimationState::AnimationState()
		: m_data(std::make_unique<Data>())
	{}

	AnimationState::~AnimationState() = default;

	void AnimationState::update(const Project& project, const Definition& block, const InstancePath& blockPath, const Frame& frame,
								const QString& standard)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
			{
				const Definition* definition = project.definition(instance.definition);
				const Symbol* symbol = definition ? symbolOf(*definition, standard) : nullptr;
				if (!symbol || !hasRules(symbol->shapes))
					continue;
				SignalRef ref;
				ref.path = blockPath;
				ref.kind = SignalRef::Kind::Signal;
				ref.instance = instance.id();
				const Signals signalOf = [&frame, &ref](const QString& name)
				{
					ref.name = name;
					return frame.value(ref);
				};
				update(blockPath, instance.id(), *symbol, signalOf, frame.time);
			}
	}

	void AnimationState::update(const InstancePath& blockPath, Id instance, const Symbol& symbol, const Signals& signalOf, double time)
	{
		Entry& entry = m_data->entries[{ blockPath, instance }];
		if (entry.started && time < entry.time)
			entry = Entry();	// time went back: a new run
		const double dt = entry.started ? time - entry.time : 0.0;
		entry.started = true;
		entry.time = time;
		std::size_t index = 0;
		m_data->walk(entry, symbol.shapes, index, signalOf, time, dt);
	}

	void AnimationState::setPaused(bool paused)
	{
		m_data->paused = paused;
		if (!paused)
			return;
		for (auto& [key, entry] : m_data->entries)
			for (Slot& slot : entry.rules)
				if (slot.duration > 0.0)
					snap(slot, slot.target);
	}

	bool AnimationState::paused() const
	{
		return m_data->paused;
	}

	void AnimationState::clear()
	{
		m_data->entries.clear();
	}

	const AnimatedValue* AnimationState::value(const InstancePath& blockPath, Id instance, std::size_t rule) const
	{
		const auto it = m_data->entries.find({ blockPath, instance });
		if (it == m_data->entries.end() || rule >= it->second.rules.size() || !it->second.rules[rule].started)
			return nullptr;
		return &it->second.rules[rule].shown;
	}

	const Symbol* symbolOf(const Definition& definition, const QString& standard)
	{
		auto it = definition.symbols.find(standard);
		if (it == definition.symbols.end())
			it = definition.symbols.find(QStringLiteral("IEC"));
		return it == definition.symbols.end() ? nullptr : &it->second;
	}
}
