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
			// Value texts (T-178): the format the names were taken from, the other placeholders' signal names and the
			// signal values the text was made from (the rule's signal first), so an unchanged frame formats nothing.
			QString format;
			std::vector<QString> names;
			std::vector<std::optional<SignalValue>> inputs;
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
			case SymbolRule::Target::Text:
				return shape.text;
			case SymbolRule::Target::Rotation:
			case SymbolRule::Target::DashOffset:
			case SymbolRule::Target::Glow:
				break;
			}
			return 0.0;
		}

		void snap(Slot& slot, const SymbolValue& target);

		const QString kValuePlaceholder = QStringLiteral("value");

		// "{value}" or "{value:N}": the significant digits (3 by default, 1 to 9); 0 for any other placeholder.
		int valueDigits(QStringView name)
		{
			if (name == kValuePlaceholder)
				return 3;
			if (!name.startsWith(kValuePlaceholder + QLatin1Char(':')))
				return 0;
			bool ok = false;
			const int digits = name.mid(kValuePlaceholder.size() + 1).toInt(&ok);
			return ok && digits >= 1 && digits <= 9 ? digits : 3;
		}

		// The names of the placeholders of `format` other than the value's.
		std::vector<QString> otherPlaceholders(const QString& format)
		{
			std::vector<QString> names;
			qsizetype i = 0;
			while (true)
			{
				const qsizetype open = format.indexOf(QLatin1Char('{'), i);
				const qsizetype close = open < 0 ? -1 : format.indexOf(QLatin1Char('}'), open + 1);
				if (close < 0)
					break;
				const QString name = format.mid(open + 1, close - open - 1);
				if (valueDigits(name) == 0 && std::find(names.begin(), names.end(), name) == names.end())
					names.push_back(name);
				i = close + 1;
			}
			return names;
		}

		QString signalText(const std::optional<SignalValue>& value)
		{
			if (!value)
				return QString();
			if (const bool* flag = std::get_if<bool>(&*value))
				return *flag ? QStringLiteral("true") : QStringLiteral("false");
			if (const double* number = std::get_if<double>(&*value))
				return QString::number(*number, 'g', 6);
			return std::get<QString>(*value);
		}

		// `value` with `digits` significant digits (zeros kept) and its SI prefix in `prefix`: 24 -> "24.0", 0.0123 ->
		// "12.3" and "m", 999.96 -> "1.00" and "k".
		QString significantText(double value, int digits, QString& prefix)
		{
			static const char16_t* const prefixes[] = { u"n", u"\u00b5", u"m", u"", u"k", u"M", u"G" };	// 1e-9 ... 1e9
			const double magnitude = std::abs(value);
			if (magnitude < 1e-9)
				return QString::number(0.0, 'f', digits - 1);
			int exponent = std::clamp(int(std::floor(std::log10(magnitude) / 3)) * 3, -9, 9);
			QString text;
			for (int pass = 0; pass < 2; ++pass)
			{
				const double mantissa = value / std::pow(10.0, exponent);
				const int whole = std::max(1, int(std::floor(std::log10(std::abs(mantissa)))) + 1);
				const int decimals = std::max(0, digits - whole);
				text = QString::number(mantissa, 'f', decimals);
				const double rounded = std::abs(text.toDouble());
				if (rounded >= 1000 && exponent < 9 && pass == 0)
				{
					exponent += 3;	// rounded up to the next prefix
					continue;
				}
				if (decimals > 0 && rounded >= std::pow(10.0, whole))	// 9.996 -> "10.0", not "10.00"
					text = QString::number(mantissa, 'f', decimals - 1);
				break;
			}
			prefix = QString::fromUtf16(prefixes[(exponent + 9) / 3]);
			return text;
		}

		// A value-text rule (T-178): formatted again only when a signal it reads changed.
		void evaluateText(Slot& slot, const SymbolRule& rule, const AnimationState::Signals& signalOf)
		{
			bool changed = !slot.started;
			if (changed || slot.format != rule.format)
			{
				slot.format = rule.format;
				slot.names = otherPlaceholders(rule.format);
				slot.inputs.assign(slot.names.size() + 1, std::nullopt);
				changed = true;
			}
			const auto read = [&](std::size_t index, const QString& name)
			{
				std::optional<SignalValue> value = signalOf ? signalOf(name) : std::nullopt;
				if (!(value == slot.inputs[index]))
				{
					slot.inputs[index] = std::move(value);
					changed = true;
				}
			};
			read(0, rule.signal);
			for (std::size_t k = 0; k < slot.names.size(); ++k)
				read(k + 1, slot.names[k]);
			if (!changed)
				return;
			std::optional<SignalValue> value = slot.inputs[0];
			if (value && !std::holds_alternative<QString>(*value))
			{
				const double* base = std::get_if<double>(&rule.base);
				const double* factor = std::get_if<double>(&rule.factor);
				value = (base ? *base : 0.0) + (factor ? *factor : 1.0) * toNumber(value);
			}
			const AnimationState::Signals other = [&slot](const QString& name) -> std::optional<SignalValue>
			{
				const auto found = std::find(slot.names.begin(), slot.names.end(), name);
				return found == slot.names.end() ? std::nullopt : slot.inputs[std::size_t(found - slot.names.begin()) + 1];
			};
			snap(slot, valueRuleText(rule.format, value, other));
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
				if (rule.target == SymbolRule::Target::Text)
				{
					evaluateText(slot, rule, signalOf);
					break;
				}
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

	QString noValueText()
	{
		return QString(QChar(0x2014));
	}

	QString valueRuleText(const QString& format, const std::optional<SignalValue>& value, const AnimationState::Signals& other)
	{
		std::optional<double> number;
		if (value)
		{
			if (const QString* text = std::get_if<QString>(&*value))
			{
				if (!text->isEmpty())
					return *text;
			}
			else if (const double* d = std::get_if<double>(&*value))
			{
				if (std::isfinite(*d))
					number = *d;
			}
			else
				number = std::get<bool>(*value) ? 1.0 : 0.0;
		}
		if (!number)
			return noValueText();

		// The other placeholders first, so a unit from a signal follows the value as a written one does.
		QString filled;
		qsizetype i = 0;
		while (i < format.size())
		{
			const qsizetype open = format.indexOf(QLatin1Char('{'), i);
			const qsizetype close = open < 0 ? -1 : format.indexOf(QLatin1Char('}'), open + 1);
			if (close < 0)
			{
				filled += QStringView(format).mid(i);
				break;
			}
			const QStringView name = QStringView(format).mid(open + 1, close - open - 1);
			filled += QStringView(format).mid(i, open - i);
			if (valueDigits(name) > 0)
				filled += QStringView(format).mid(open, close - open + 1);
			else if (other)
				filled += signalText(other(name.toString()));
			i = close + 1;
		}

		// The value; its SI prefix joins a unit after one space, else follows the number.
		QString out;
		i = 0;
		while (i < filled.size())
		{
			const qsizetype open = filled.indexOf(QLatin1Char('{'), i);
			const qsizetype close = open < 0 ? -1 : filled.indexOf(QLatin1Char('}'), open + 1);
			if (close < 0)
			{
				out += QStringView(filled).mid(i);
				break;
			}
			out += QStringView(filled).mid(i, open - i);
			const int digits = valueDigits(QStringView(filled).mid(open + 1, close - open - 1));
			i = close + 1;
			if (digits == 0)
			{
				out += QStringView(filled).mid(open, close - open + 1);	// a brace a signal brought in
				continue;
			}
			QString prefix;
			out += significantText(*number, digits, prefix);
			if (prefix.isEmpty())
				continue;
			const bool unit = i + 1 < filled.size() && filled[i] == QLatin1Char(' ') && !filled[i + 1].isSpace();
			if (unit)
			{
				out += QLatin1Char(' ');
				++i;
			}
			out += prefix;
		}
		return out;
	}

	QString shownText(const SymbolShape& shape, const AnimatedValue* value)
	{
		const bool ruled = std::any_of(shape.rules.begin(), shape.rules.end(), [](const SymbolRule& rule)
									   { return rule.kind == SymbolRule::Kind::Proportional && rule.target == SymbolRule::Target::Text; });
		if (!ruled)
			return shape.text;
		if (const QString* text = value ? std::get_if<QString>(&value->value) : nullptr)
			return *text;
		return noValueText();
	}

	const Symbol* symbolOf(const Definition& definition, const QString& standard)
	{
		auto it = definition.symbols.find(standard);
		if (it == definition.symbols.end())
			it = definition.symbols.find(QStringLiteral("IEC"));
		return it == definition.symbols.end() ? nullptr : &it->second;
	}
}
