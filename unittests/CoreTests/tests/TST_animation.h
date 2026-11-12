// @file TST_animation.h
// @brief Tests of render/AnimationState (T-037): rule evaluation and transitions on simulation time, numerically.
// State rules with enter and leave transitions, proportional with easing, rate, conditions (string ==, missing
// signals), pause, a jump back in time, unknown rules, and the frame-level update on the latch.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QJsonArray>	// TST_symbols.h uses it
#include "tests/TST_behaviours.h"
#include "tests/TST_render.h"
#include "tests/TST_symbols.h"
#include <cmath>

namespace AnimationTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SymbolTestHelpers;

	// Signals by name; a name not in the map is missing.
	struct TestSignals
	{
		std::map<QString, SignalValue> values;

		AnimationState::Signals lookup() const
		{
			return [this](const QString& name) -> std::optional<SignalValue>
			{
				const auto it = values.find(name);
				return it == values.end() ? std::nullopt : std::optional<SignalValue>(it->second);
			};
		}
	};

	// Rule numbers of animatedSymbol(), depth-first in drawing order.
	enum Rule : std::size_t
	{
		kBlade,		// group: rotation 30 when closed; enters in 0.04 s, leaves in 0.08 s (state transition)
		kLevel,		// line in the group: opacity 0.5 * level, eased in 0.2 s (rule transition)
		kFill,		// rect: fill "on" when on, eased in 0.1 s (rule transition, no leave = same)
		kProgress,	// rect: scale (progress, 1)
		kRotor,		// circle: rotation +2 deg/s per unit of speed
		kUnknown,	// circle: unknown kind
		kStar,		// text: hidden when mode == "delta", visible when "star", hidden when off, else drawn
		kOpen		// text: stroke "warn" when closed == false
	};

	inline Symbol animatedSymbol()
	{
		using Target = SymbolRule::Target;
		using Kind = SymbolRule::Kind;
		using Test = SymbolCondition::Test;
		Symbol symbol;
		symbol.bounds = QRectF(-2, -2, 4, 4);

		SymbolShape blade;
		blade.type = SymbolShape::Type::Group;
		blade.pivot = QPointF(0, 1);
		blade.rules.push_back(stateRule(Target::Rotation, { { when("closed"), 30.0, transition(0.04, 0.08) } }));
		SymbolShape bladeLine = line({ 0, 1 }, { 0, -1 });
		SymbolRule level = signalRule(Kind::Proportional, Target::Opacity, "level", 0.0, 0.5);
		level.transition = transition(0.2, std::nullopt, SymbolTransition::Easing::EaseInOut);
		bladeLine.rules.push_back(level);
		blade.shapes.push_back(bladeLine);
		symbol.shapes.push_back(blade);

		SymbolShape coil;
		coil.type = SymbolShape::Type::Rect;
		coil.points = { { -1, -1 }, { 1, 1 } };
		coil.fill = "fill";
		SymbolRule fill = stateRule(Target::Fill, { { when("on"), QString("on"), std::nullopt } });
		fill.transition = transition(0.1, std::nullopt, SymbolTransition::Easing::EaseInOut);
		coil.rules.push_back(fill);
		coil.rules.push_back(signalRule(Kind::Proportional, Target::Scale, "progress", QPointF(0, 1), QPointF(1, 0)));
		symbol.shapes.push_back(coil);

		SymbolShape rotor;
		rotor.type = SymbolShape::Type::Circle;
		rotor.radius = 1;
		rotor.rules.push_back(signalRule(Kind::Rate, Target::Rotation, "speed", 0.0, 2.0));
		SymbolRule unknown;
		unknown.kind = Kind::Unknown;
		unknown.raw = json(R"({"kind":"wobble","target":"rotation"})");
		rotor.rules.push_back(unknown);
		symbol.shapes.push_back(rotor);

		SymbolShape mode;
		mode.type = SymbolShape::Type::Text;
		mode.text = "Y";
		mode.rules.push_back(stateRule(Target::Visible, { { when("mode", Test::Equal, QString("delta")), false, std::nullopt },
														  { when("mode", Test::Equal, QString("star")), true, std::nullopt },
														  { when("mode", Test::Off), false, std::nullopt } }));	// else drawn: visible
		mode.rules.push_back(stateRule(Target::Stroke, { { when("closed", Test::Equal, false), QString("warn"), std::nullopt } }));
		symbol.shapes.push_back(mode);
		return symbol;
	}

	inline double number(const AnimationState& state, std::size_t rule, Id instance = 1)
	{
		const AnimatedValue* value = state.value({}, instance, rule);
		const double* number = value ? std::get_if<double>(&value->value) : nullptr;
		return number ? *number : std::nan("");
	}

	inline QPointF point(const AnimationState& state, std::size_t rule, Id instance = 1)
	{
		const AnimatedValue* value = state.value({}, instance, rule);
		const QPointF* p = value ? std::get_if<QPointF>(&value->value) : nullptr;
		return p ? *p : QPointF(-999, -999);
	}

	inline QString token(const AnimationState& state, std::size_t rule, Id instance = 1)
	{
		const AnimatedValue* value = state.value({}, instance, rule);
		const QString* text = value ? std::get_if<QString>(&value->value) : nullptr;
		return text ? *text : QStringLiteral("<none>");
	}

	inline bool approx(double a, double b)
	{
		return std::abs(a - b) < 1e-9;
	}
}

class TST_animation : public UnitTest::Test
{
	TEST_CLASS(TST_animation)
public:
	TST_animation()
		: Test("TST_animation")
	{
		ADD_TEST(TST_animation::stateEnterAndLeave);
		ADD_TEST(TST_animation::proportionalWithEasing);
		ADD_TEST(TST_animation::tokenTransitionBlends);
		ADD_TEST(TST_animation::rateIntegratesSimulationTime);
		ADD_TEST(TST_animation::conditions);
		ADD_TEST(TST_animation::pauseFinishesAndFreezes);
		ADD_TEST(TST_animation::jumpBackStartsOver);
		ADD_TEST(TST_animation::frameUpdateOnLatch);
	}

private:
	// Entering "closed" takes 0.04 s, leaving it 0.08 s; the first evaluation takes its value at once.
	TEST_FUNCTION(stateEnterAndLeave)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AnimationTestHelpers;

		const Symbol symbol = animatedSymbol();
		AnimationState state;
		TestSignals in;
		TEST_ASSERT(state.value({}, 1, kBlade) == nullptr);
		state.update({}, 1, symbol, in.lookup(), 0.0);
		TEST_ASSERT(approx(number(state, kBlade), 0.0));

		in.values["closed"] = true;
		state.update({}, 1, symbol, in.lookup(), 0.01);
		TEST_ASSERT(approx(number(state, kBlade), 0.0));
		state.update({}, 1, symbol, in.lookup(), 0.02);
		TEST_ASSERT(approx(number(state, kBlade), 7.5));
		state.update({}, 1, symbol, in.lookup(), 0.03);
		TEST_ASSERT(approx(number(state, kBlade), 15.0));
		state.update({}, 1, symbol, in.lookup(), 0.05);
		TEST_ASSERT(approx(number(state, kBlade), 30.0));
		TEST_ASSERT(state.value({}, 1, kBlade)->mix == 1.0);

		in.values["closed"] = false;
		state.update({}, 1, symbol, in.lookup(), 0.10);
		state.update({}, 1, symbol, in.lookup(), 0.12);
		TEST_ASSERT(approx(number(state, kBlade), 22.5));
		state.update({}, 1, symbol, in.lookup(), 0.18);
		TEST_ASSERT(approx(number(state, kBlade), 0.0));

		// Turning back half-way starts from the value on screen.
		in.values["closed"] = true;
		state.update({}, 1, symbol, in.lookup(), 0.20);
		state.update({}, 1, symbol, in.lookup(), 0.22);
		TEST_ASSERT(approx(number(state, kBlade), 15.0));
		in.values["closed"] = false;
		state.update({}, 1, symbol, in.lookup(), 0.22);
		state.update({}, 1, symbol, in.lookup(), 0.26);
		TEST_ASSERT(approx(number(state, kBlade), 7.5));

		// Another instance that starts closed is closed at once.
		in.values["closed"] = true;
		state.update({}, 2, symbol, in.lookup(), 0.26);
		TEST_ASSERT(approx(number(state, kBlade, 2), 30.0));
	}

	// Opacity 0.5 * level eases in 0.2 s (smoothstep); scale follows progress at once.
	TEST_FUNCTION(proportionalWithEasing)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AnimationTestHelpers;

		const Symbol symbol = animatedSymbol();
		AnimationState state;
		TestSignals in;
		state.update({}, 1, symbol, in.lookup(), 1.0);
		TEST_ASSERT(approx(number(state, kLevel), 0.0));
		TEST_ASSERT(point(state, kProgress) == QPointF(0, 1));

		in.values["level"] = 2.0;
		in.values["progress"] = 0.25;
		state.update({}, 1, symbol, in.lookup(), 1.0);
		TEST_ASSERT(approx(number(state, kLevel), 0.0));
		TEST_ASSERT(point(state, kProgress) == QPointF(0.25, 1));
		state.update({}, 1, symbol, in.lookup(), 1.05);
		TEST_ASSERT(approx(number(state, kLevel), 0.15625));	// smoothstep(0.25)
		state.update({}, 1, symbol, in.lookup(), 1.10);
		TEST_ASSERT(approx(number(state, kLevel), 0.5));
		state.update({}, 1, symbol, in.lookup(), 1.15);
		TEST_ASSERT(approx(number(state, kLevel), 0.84375));
		state.update({}, 1, symbol, in.lookup(), 1.30);
		TEST_ASSERT(approx(number(state, kLevel), 1.0));

		in.values["level"] = true;	// bools read as 0 / 1
		state.update({}, 1, symbol, in.lookup(), 1.30);
		state.update({}, 1, symbol, in.lookup(), 1.40);
		TEST_ASSERT(approx(number(state, kLevel), 0.75));
	}

	// Fill "fill" -> "on": the token switches at once and `mix` eases from the previous one; leaving uses the
	// rule's duration (no leave given).
	TEST_FUNCTION(tokenTransitionBlends)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AnimationTestHelpers;

		const Symbol symbol = animatedSymbol();
		AnimationState state;
		TestSignals in;
		state.update({}, 1, symbol, in.lookup(), 0.0);
		TEST_COMPARE(token(state, kFill), QString("fill"));

		in.values["on"] = true;
		state.update({}, 1, symbol, in.lookup(), 0.5);
		state.update({}, 1, symbol, in.lookup(), 0.525);
		const AnimatedValue* fill = state.value({}, 1, kFill);
		TEST_ASSERT(fill != nullptr);
		TEST_ASSERT(std::get<QString>(fill->value) == "on" && std::get<QString>(fill->previous) == "fill");
		TEST_ASSERT(approx(fill->mix, 0.15625));
		state.update({}, 1, symbol, in.lookup(), 0.6);
		TEST_ASSERT(state.value({}, 1, kFill)->mix == 1.0);

		in.values["on"] = false;
		state.update({}, 1, symbol, in.lookup(), 1.0);
		state.update({}, 1, symbol, in.lookup(), 1.05);
		TEST_COMPARE(token(state, kFill), QString("fill"));
		TEST_ASSERT(approx(state.value({}, 1, kFill)->mix, 0.5));
	}

	// Rotation grows by 2 deg/s per unit of speed over simulation time, signed, wrapping at 360.
	TEST_FUNCTION(rateIntegratesSimulationTime)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AnimationTestHelpers;

		const Symbol symbol = animatedSymbol();
		AnimationState state;
		TestSignals in;
		in.values["speed"] = 90.0;
		state.update({}, 1, symbol, in.lookup(), 0.0);
		TEST_ASSERT(approx(number(state, kRotor), 0.0));
		state.update({}, 1, symbol, in.lookup(), 0.5);
		TEST_ASSERT(approx(number(state, kRotor), 90.0));
		state.update({}, 1, symbol, in.lookup(), 1.0);
		TEST_ASSERT(approx(number(state, kRotor), 180.0));
		in.values["speed"] = -45.0;
		state.update({}, 1, symbol, in.lookup(), 1.5);
		TEST_ASSERT(approx(number(state, kRotor), 135.0));
		in.values["speed"] = 90.0;
		state.update({}, 1, symbol, in.lookup(), 4.0);
		TEST_ASSERT(approx(number(state, kRotor), 225.0));	// 135 + 450 - 360
		in.values.erase("speed");	// missing reads as 0
		state.update({}, 1, symbol, in.lookup(), 5.0);
		TEST_ASSERT(approx(number(state, kRotor), 225.0));

		TEST_ASSERT(state.value({}, 1, kUnknown) == nullptr);
	}

	// String ==, first match wins, a missing signal never matches == (an NC contact without a frame stays drawn).
	TEST_FUNCTION(conditions)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AnimationTestHelpers;

		const Symbol symbol = animatedSymbol();
		auto visibleWith = [&symbol](const TestSignals& in)
		{
			AnimationState state;
			state.update({}, 1, symbol, in.lookup(), 0.0);
			const AnimatedValue* value = state.value({}, 1, kStar);
			return value && std::get<bool>(value->value);
		};
		auto strokeWith = [&symbol](const TestSignals& in)
		{
			AnimationState state;
			state.update({}, 1, symbol, in.lookup(), 0.0);
			return token(state, kOpen);
		};

		TestSignals in;
		TEST_ASSERT(!visibleWith(in));	// missing mode: "!mode" matches
		in.values["mode"] = QString("star");
		TEST_ASSERT(visibleWith(in));
		in.values["mode"] = QString("delta");
		TEST_ASSERT(!visibleWith(in));
		in.values["mode"] = QString("other");
		TEST_ASSERT(visibleWith(in));	// no state matches: drawn value
		in.values["mode"] = QString("");
		TEST_ASSERT(!visibleWith(in));

		TEST_COMPARE(strokeWith(TestSignals()), QString("ink"));	// missing: == false does not match
		TestSignals open;
		open.values["closed"] = false;
		TEST_COMPARE(strokeWith(open), QString("warn"));
		open.values["closed"] = 0.0;	// a number compares with a bool as 0 / 1
		TEST_COMPARE(strokeWith(open), QString("warn"));
		open.values["closed"] = true;
		TEST_COMPARE(strokeWith(open), QString("ink"));

		// > and <, numbers only.
		SymbolRule rule = SymbolTestHelpers::stateRule(SymbolRule::Target::Opacity,
													   { { SymbolTestHelpers::when("u", SymbolCondition::Test::Greater, 10.0), 0.25, std::nullopt },
														 { SymbolTestHelpers::when("u", SymbolCondition::Test::Less, 0.0), 0.5, std::nullopt } });
		Symbol threshold;
		threshold.shapes.push_back(SymbolTestHelpers::line({ 0, 0 }, { 1, 0 }));
		threshold.shapes.back().rules.push_back(rule);
		auto opacityAt = [&threshold](const SignalValue& u)
		{
			TestSignals in;
			in.values["u"] = u;
			AnimationState state;
			state.update({}, 1, threshold, in.lookup(), 0.0);
			return number(state, 0);
		};
		TEST_ASSERT(approx(opacityAt(10.5), 0.25));
		TEST_ASSERT(approx(opacityAt(10.0), 1.0));	// drawn opacity
		TEST_ASSERT(approx(opacityAt(true), 1.0));
		TEST_ASSERT(approx(opacityAt(-1.0), 0.5));
		TEST_ASSERT(approx(opacityAt(5.0), 1.0));	// drawn opacity
		TEST_ASSERT(approx(opacityAt(QString("11")), 1.0));	// a string is no number: drawn
	}

	// Pause finishes running transitions at once, applies new values at once and freezes rate rules.
	TEST_FUNCTION(pauseFinishesAndFreezes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AnimationTestHelpers;

		const Symbol symbol = animatedSymbol();
		AnimationState state;
		TestSignals in;
		in.values["speed"] = 90.0;
		state.update({}, 1, symbol, in.lookup(), 0.0);
		in.values["closed"] = true;
		state.update({}, 1, symbol, in.lookup(), 0.5);
		state.update({}, 1, symbol, in.lookup(), 0.51);
		TEST_ASSERT(approx(number(state, kBlade), 7.5));
		TEST_ASSERT(approx(number(state, kRotor), 91.8));

		state.setPaused(true);
		TEST_ASSERT(state.paused());
		TEST_ASSERT(approx(number(state, kBlade), 30.0));
		state.update({}, 1, symbol, in.lookup(), 0.51);
		TEST_ASSERT(approx(number(state, kRotor), 91.8));
		state.update({}, 1, symbol, in.lookup(), 0.61);	// a single step while paused
		TEST_ASSERT(approx(number(state, kRotor), 91.8));
		in.values["closed"] = false;
		state.update({}, 1, symbol, in.lookup(), 0.61);
		TEST_ASSERT(approx(number(state, kBlade), 0.0));

		state.setPaused(false);
		state.update({}, 1, symbol, in.lookup(), 0.71);
		TEST_ASSERT(approx(number(state, kRotor), 109.8));
		in.values["closed"] = true;
		state.update({}, 1, symbol, in.lookup(), 0.72);
		TEST_ASSERT(approx(number(state, kBlade), 0.0));	// transitions run again
	}

	// Time going back (a new run) starts over; clear() forgets everything.
	TEST_FUNCTION(jumpBackStartsOver)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AnimationTestHelpers;

		const Symbol symbol = animatedSymbol();
		AnimationState state;
		TestSignals in;
		in.values["speed"] = 90.0;
		state.update({}, 1, symbol, in.lookup(), 0.0);
		state.update({}, 1, symbol, in.lookup(), 1.0);
		TEST_ASSERT(approx(number(state, kRotor), 180.0));
		in.values["closed"] = true;
		state.update({}, 1, symbol, in.lookup(), 0.0);
		TEST_ASSERT(approx(number(state, kRotor), 0.0));
		TEST_ASSERT(approx(number(state, kBlade), 30.0));
		state.clear();
		TEST_ASSERT(state.value({}, 1, kBlade) == nullptr);
	}

	// The frame-level update reads each instance's signals: K1's fill rule follows K1.on in the latch.
	TEST_FUNCTION(frameUpdateOnLatch)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;
		using namespace RenderTestHelpers;
		using namespace AnimationTestHelpers;

		Project project = loadOrEmpty(kLatchPath);
		const Definition* block = project.definition(project.root);
		TEST_ASSERT(block != nullptr);
		const Id sheet = block->sheets().front().id();
		const Id coil = instanceAt(*block, sheet, { 8, 17 });
		TEST_ASSERT(coil != 0);
		project.definition(block->instance(coil)->definition)->symbols["IEC"] = animatedSymbol();

		Simulation simulation(compiled(project));
		simulation.advance(0.050);
		AnimationState state;
		state.update(project, *block, {}, *simulation.frame());
		TEST_COMPARE(token(state, kFill, coil), QString("fill"));

		press(simulation, project, "S2.closed", 0.050);
		simulation.advance(0.100);
		TEST_ASSERT(flag(simulation, project, "K1.on"));
		state.update(project, *block, {}, *simulation.frame());
		TEST_COMPARE(token(state, kFill, coil), QString("on"));
		TEST_ASSERT(state.value({}, coil, kFill)->mix < 1.0);	// this update saw the change: the fade starts now
	}
};

TEST_INSTANTIATE(TST_animation);
