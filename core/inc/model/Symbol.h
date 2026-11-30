// @file Symbol.h
// @brief Symbols of definitions: shapes, groups, text fields and animation rules (02-definition-format section 7).
//
// Coordinates are grid units (decimals allowed) around the symbol origin, y down; angles are degrees clockwise on
// the sheet. Colours are theme tokens ("ink", "fill", "on", "lamp", "warn", ...), never literal colours; "tint" and
// "tintLit" name the part's own colour parameter (T-163, render/SymbolPainter.h).
// A shape or rule of a type this app does not know is kept as its raw JSON and written back unchanged (04 section 5).
#pragma once

#include "CircuitSimulator_base.h"
#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <map>
#include <optional>
#include <tuple>
#include <variant>
#include <vector>

namespace CircuitSimulator
{
	// Which point of a text's box sits at its position.
	enum class TextAnchor
	{
		Center,
		Left,
		Right,
		Top,
		Bottom,
		TopLeft,
		TopRight,
		BottomLeft,
		BottomRight
	};

	// A text placed with the symbol that stays upright when the part rotates. The template names signals or
	// parameters in braces: "{tag}", "{volt} V". An instance can move or hide it by its key (InstanceText).
	struct SymbolText
	{
		QString key;			// stable name; the same in every standard of the part
		QString text;			// template
		QPointF position;
		TextAnchor anchor = TextAnchor::Center;
		double size = 0.0;		// text height in grid units; 0 = the theme's label size
		QJsonObject extra;		// unknown keys (T-022)
	};

	// "signal", "!signal", "signal == value", "signal > value", "signal < value". No formula language.
	struct SymbolCondition
	{
		enum class Test
		{
			On,			// signal is true or non-zero
			Off,		// signal is false or zero
			Equal,
			Greater,
			Less
		};

		QString signal;
		Test test = Test::On;
		std::variant<bool, double, QString> value = false;	// Equal, Greater and Less only
		QJsonObject extra;	// unknown keys (T-061)
	};

	// Value of a driven property: bool (visible), number (opacity, rotation, dash offset),
	// theme token (stroke, fill) or point (offset, scale).
	using SymbolValue = std::variant<bool, double, QString, QPointF>;

	// How a property moves to a new target value, in seconds of simulation time.
	struct SymbolTransition
	{
		enum class Easing
		{
			Linear,
			EaseInOut
		};

		double duration = 0.0;			// entering (moving to this target)
		std::optional<double> leave;	// leaving a state; nullopt = duration
		Easing easing = Easing::Linear;
		QJsonObject extra;	// unknown keys (T-061)
	};

	// One "when condition -> value" entry of a state rule.
	struct SymbolState
	{
		SymbolCondition when;
		SymbolValue value;
		std::optional<SymbolTransition> transition;	// nullopt = the rule's transition
		QJsonObject extra;	// unknown keys (T-061)
	};

	// Sets one property of a shape or group from the signals of the component.
	struct SymbolRule
	{
		enum class Kind
		{
			State,			// first matching state wins, otherwise the drawn value
			Proportional,	// base + factor * signal
			Rate,			// changes by factor * signal per second
			Unknown			// kind or target this app does not know: `raw` is kept
		};
		enum class Target
		{
			Visible,
			Opacity,
			Stroke,
			Fill,
			Offset,		// around the drawn position
			Rotation,	// around the group's pivot
			Scale,		// around the group's pivot
			DashOffset,
			Glow,		// 0..1: a soft halo around a circle in the part colour (T-163); older readers keep the rule raw
			// The text of a text shape (T-178): a proportional rule formats base + factor * signal into `format`
			// (AnimationState.h, valueRuleText()); "—" while there is no value. Older readers keep the rule raw.
			Text
		};

		Kind kind = Kind::State;
		Target target = Target::Visible;
		std::vector<SymbolState> states;	// State
		QString signal;						// Proportional and Rate
		SymbolValue base = 0.0;				// Proportional
		SymbolValue factor = 0.0;			// Proportional and Rate (per second)
		QString format;						// Text: the template, "{value}" or "{value:N}" with N significant digits
		std::optional<SymbolTransition> transition;
		QJsonObject raw;					// Unknown only
		QJsonObject extra;					// known kind: unknown keys (T-022)
	};

	// A drawn element or a group of them. The fields a type does not use stay at their defaults.
	struct SymbolShape
	{
		enum class Type
		{
			Line,		// points: 2
			Polyline,	// points: 2 or more; closed
			Rect,		// points: 2 opposite corners; radius = corner radius
			Circle,		// position = centre; radius
			Arc,		// position = centre; radius; start and sweep angle
			Text,		// position, text, anchor, size, bold, angle (static rotation); drawn in the stroke colour
			Group,		// shapes, pivot
			Image,		// points: 2 opposite corners; resource = id of a resource of the definition (T-099); no style
			Unknown		// type this app does not know: `raw` is kept
		};

		Type type = Type::Line;
		std::vector<QPointF> points;
		bool closed = false;
		QPointF position;
		double radius = 0.0;
		double startAngle = 0.0;
		double sweepAngle = 0.0;
		QString text;
		TextAnchor anchor = TextAnchor::Center;
		double size = 0.0;			// text height in grid units; 0 = the theme's text size
		bool bold = false;
		double angle = 0.0;
		QString stroke = QStringLiteral("ink");	// theme token; empty = no stroke
		QString fill;							// theme token; empty = no fill
		double width = 0.0;						// line width in grid units; 0 = the theme's line width
		std::vector<double> dash;				// dash pattern in grid units; empty = solid
		QPointF pivot;							// Group
		std::vector<SymbolShape> shapes;		// Group
		std::vector<SymbolRule> rules;
		QString resource;						// Image: id of a resource of the definition (Definition::resources)
		QJsonObject raw;						// Unknown only
		QJsonObject extra;						// known type: unknown keys (T-022)
	};

	// Where a driver's contact mirror goes and whether it shows by default (T-220, Review 3 item 10): the symbol's
	// optional file key `mirror {at?, shown}`. Without the key (or without `at`) the mirror sits centred 0.4 below what
	// the symbol draws, as before. An instance moves it further by its text "xref" (InstanceText) and can hide it, or
	// show it when `shown` is false.
	struct SymbolMirror
	{
		std::optional<QPointF> at;	// top centre of the mirror, symbol units in the part's frame; nullopt: the default place
		bool shown = true;			// drawn unless an instance hides it
		QJsonObject extra;			// unknown keys (T-022)
	};

	// One symbol of a part or block, in one standard.
	struct Symbol
	{
		QRectF bounds;	// hit testing and selection highlight
		std::vector<SymbolShape> shapes;	// drawing order
		std::vector<SymbolText> texts;
		std::optional<SymbolMirror> mirror;	// T-220; absent in older files (and written only when set)
		QJsonObject extra;	// unknown keys (T-022)
		QJsonObject boundsExtra;	// unknown keys of `bounds` (T-061)
	};

	// Standard ("IEC", "ANSI") -> symbol. A missing standard falls back to IEC.
	using Symbols = std::map<QString, Symbol>;

	// Per-instance placement of a symbol text field, the tag or the cross-reference text "xref" (B4; T-134, D-055).
	struct InstanceText
	{
		QPointF offset;	// grid units in the part's own frame (before its mirror and rotation), added to the default place
		bool hidden = false;
		// T-220: the contact mirror ("xref" of a driver) is shown although its symbol hides it by default
		// (SymbolMirror::shown false). File key "shown", written only when true. `hidden` wins.
		bool shown = false;
		QJsonObject extra;	// unknown keys (T-022)
	};

	inline bool operator==(const SymbolText& a, const SymbolText& b)
	{
		return std::tie(a.key, a.text, a.position, a.anchor, a.size, a.extra) == std::tie(b.key, b.text, b.position, b.anchor, b.size, b.extra);
	}
	inline bool operator==(const SymbolCondition& a, const SymbolCondition& b)
	{
		return std::tie(a.signal, a.test, a.value, a.extra) == std::tie(b.signal, b.test, b.value, b.extra);
	}
	inline bool operator==(const SymbolTransition& a, const SymbolTransition& b)
	{
		return std::tie(a.duration, a.leave, a.easing, a.extra) == std::tie(b.duration, b.leave, b.easing, b.extra);
	}
	inline bool operator==(const SymbolState& a, const SymbolState& b)
	{
		return std::tie(a.when, a.value, a.transition, a.extra) == std::tie(b.when, b.value, b.transition, b.extra);
	}
	inline bool operator==(const SymbolRule& a, const SymbolRule& b)
	{
		return std::tie(a.kind, a.target, a.states, a.signal, a.base, a.factor, a.format, a.transition, a.raw, a.extra)
			== std::tie(b.kind, b.target, b.states, b.signal, b.base, b.factor, b.format, b.transition, b.raw, b.extra);
	}
	inline bool operator==(const SymbolShape& a, const SymbolShape& b)
	{
		return std::tie(a.type, a.points, a.closed, a.position, a.radius, a.startAngle, a.sweepAngle, a.text, a.anchor, a.size, a.bold,
						a.angle, a.stroke, a.fill, a.width, a.dash, a.pivot, a.shapes, a.rules, a.resource, a.raw, a.extra)
			== std::tie(b.type, b.points, b.closed, b.position, b.radius, b.startAngle, b.sweepAngle, b.text, b.anchor, b.size, b.bold,
						b.angle, b.stroke, b.fill, b.width, b.dash, b.pivot, b.shapes, b.rules, b.resource, b.raw, b.extra);
	}
	inline bool operator==(const SymbolMirror& a, const SymbolMirror& b)
	{
		return std::tie(a.at, a.shown, a.extra) == std::tie(b.at, b.shown, b.extra);
	}
	inline bool operator==(const Symbol& a, const Symbol& b)
	{
		return std::tie(a.bounds, a.shapes, a.texts, a.mirror, a.extra, a.boundsExtra) == std::tie(b.bounds, b.shapes, b.texts, b.mirror, b.extra, b.boundsExtra);
	}
	inline bool operator==(const InstanceText& a, const InstanceText& b)
	{
		return std::tie(a.offset, a.hidden, a.shown, a.extra) == std::tie(b.offset, b.hidden, b.shown, b.extra);
	}
}
