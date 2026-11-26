// @file TST_motorAnimation.h
// @brief Tests of the sheet view's symbol animation while simulating (I-005): the running motor's arc turns with the
// simulated time, in the direction of the phase sequence, twice as fast in delta as in star (the rate rules of the
// motor's symbol), and stands still while paused or stopped. sim.advance drives the time; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <cmath>

namespace MotorAnimationTestHelpers
{
	using namespace CircuitSimulator;

	// The rule numbers (AnimationState's depth-first numbering) of the rate rules on `signal` in `shapes`.
	inline void rateRules(const std::vector<SymbolShape>& shapes, const QString& signal, std::size_t& index, std::vector<std::size_t>& found)
	{
		for (const SymbolShape& shape : shapes)
		{
			for (const SymbolRule& rule : shape.rules)
			{
				if (rule.kind == SymbolRule::Kind::Rate && rule.signal == signal)
					found.push_back(index);
				++index;
			}
			rateRules(shape.shapes, signal, index, found);
		}
	}

	struct Motor
	{
		Id instance = 0;
		std::vector<std::size_t> rules;	// rate rules on "speed": star arc (220 deg/s), delta arc (440 deg/s)
	};

	// The instance of M1 on the shown sheet and its rate rules.
	inline Motor motor(const SheetView& view)
	{
		Motor result;
		const Definition* block = view.project()->definition(view.block());
		const Sheet* sheet = block ? block->sheet(view.sheet()) : nullptr;
		if (!sheet)
			return result;
		result.instance = view.elementAt(*view.viewportPosition(QStringLiteral("M1")));
		for (const Instance& instance : sheet->instances())
			if (instance.id() == result.instance)
			{
				const Symbol* symbol = symbolOf(*view.project()->definition(instance.definition));
				std::size_t index = 0;
				if (symbol)
					rateRules(symbol->shapes, QStringLiteral("speed"), index, result.rules);
			}
		return result;
	}

	// The angle (degrees) rule `rule` of the motor turns its arc to; NaN when the view has no value.
	inline double angle(const SheetView& view, const Motor& motor, std::size_t rule)
	{
		const AnimatedValue* value = view.animation().value({}, motor.instance, motor.rules.at(rule));
		const double* number = value ? std::get_if<double>(&value->value) : nullptr;
		return number ? *number : std::nan("");
	}

	// The turn from `from` to `to` in (-180, 180].
	inline double turn(double from, double to)
	{
		double delta = std::fmod(to - from, 360.0);
		if (delta > 180)
			delta -= 360;
		if (delta <= -180)
			delta += 360;
		return delta;
	}

	// The view's pixels around the motor.
	inline QImage motorImage(SheetView& view)
	{
		const QPointF centre = *view.viewportPosition(QStringLiteral("M1"));
		const double half = 2.5 * view.pixelsPerGrid();
		const QImage image = view.grab().toImage();
		const qreal ratio = image.devicePixelRatio();
		const QRectF box(centre - QPointF(half, half), centre + QPointF(half, half));
		return image.copy(QRectF(box.topLeft() * ratio, box.bottomRight() * ratio).toRect());
	}

	inline bool advance(ProjectSession& session, double seconds)
	{
		const bool ok = session.run(QStringLiteral("sim.advance"), { { "seconds", seconds } }).ok;
		QCoreApplication::processEvents();	// delivers the queued frame to the view
		return ok;
	}

	// Opens the star-delta circuit in `view` and starts it with S1 pressed; the motor runs in star at 0.5 s. The web-app
	// layout (fixture stardelta-webapp.csim, no Q0): the wire ids and points below are those of that layout.
	inline bool startStarDelta(ProjectSession& session, SheetView& view, bool swapPhases)
	{
		session.setThreaded(false);
		view.resize(900, 700);
		view.setSession(&session);
		if (!ForeignInputGuardTestHelpers::showExposed(view))
			return false;
		if (!session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(CS_FIXTURES_DIR "/stardelta-webapp.csim") } }).ok)
			return false;
		if (swapPhases)
		{
			// The leads from K1 to U1 (wire 36, x 8) and W1 (wire 38, x 12) swapped; they cross the V1 lead (x 10)
			// and each other without a common point.
			const auto points = [](std::initializer_list<QPoint> list)
			{
				QVariantList result;
				for (const QPoint& p : list)
					result.push_back(QVariantList{ p.x(), p.y() });
				return result;
			};
			if (!session.run(QStringLiteral("edit.delete"), { { "element", 36 } }).ok
				|| !session.run(QStringLiteral("edit.delete"), { { "element", 38 } }).ok
				|| !session.run(QStringLiteral("edit.addWire"),
								{ { "points", points({ { 8, 22 }, { 8, 25 }, { 11, 25 }, { 11, 31 }, { 12, 31 }, { 12, 32 } }) } })
						.ok
				|| !session.run(QStringLiteral("edit.addWire"),
								{ { "points", points({ { 12, 22 }, { 12, 24 }, { 9, 24 }, { 9, 31 }, { 8, 31 }, { 8, 32 } }) } })
						.ok)
				return false;
		}
		view.fit();
		view.setFocusPolicy(Qt::NoFocus);	// no keyboard cursor in the motor's pixels (I-025)
		view.clearFocus();
		QCoreApplication::processEvents();
		return session.run(QStringLiteral("sim.start")).ok
			&& session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "kind", "set" }, { "value", true }, { "time", 0.1 } }).ok
			&& session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "kind", "set" }, { "value", false }, { "time", 0.2 } }).ok
			&& advance(session, 0.5);
	}

	inline double speed(ProjectSession& session)
	{
		return session.run(QStringLiteral("query.signal"), { { "signal", "M1.speed" } }).data.toDouble();
	}
}

class TST_motorAnimation : public UnitTest::Test
{
	TEST_CLASS(TST_motorAnimation)
public:
	TST_motorAnimation()
		: Test("TST_motorAnimation")
	{
		ADD_TEST(TST_motorAnimation::arcTurnsWhileRunning);
		ADD_TEST(TST_motorAnimation::arcReversesWithPhaseSequence);
		ADD_TEST(TST_motorAnimation::arcStandsStillPausedAndStopped);
	}

private:
	TEST_FUNCTION(arcTurnsWhileRunning)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace MotorAnimationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		SheetView view(11);
		TEST_ASSERT(startStarDelta(session, view, false));
		TEST_COMPARE(speed(session), 1.0);
		TEST_COMPARE(session.run(QStringLiteral("query.signal"), { { "signal", "M1.mode" } }).data.toString(), QString("star"));
		const Motor m = motor(view);
		TEST_ASSERT(m.instance != 0);
		TEST_COMPARE(int(m.rules.size()), 2);

		// Star: 0.1 s turns the star arc by 22 degrees (220 deg/s), clockwise (positive) with L1 L2 L3 in order.
		const double star0 = angle(view, m, 0);
		const double delta0 = angle(view, m, 1);
		TEST_ASSERT(!std::isnan(star0) && !std::isnan(delta0));
		const QImage before = motorImage(view);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(std::abs(turn(star0, angle(view, m, 0)) - 22.0) < 1.0);
		TEST_ASSERT(std::abs(turn(delta0, angle(view, m, 1)) - 44.0) < 1.0);
		TEST_ASSERT(motorImage(view) != before);	// the arc moved on the sheet

		// Delta (after the timer, 3.3 s): the same rates; the delta arc is the one drawn in ink now.
		TEST_ASSERT(advance(session, 3.0));
		TEST_COMPARE(session.run(QStringLiteral("query.signal"), { { "signal", "M1.mode" } }).data.toString(), QString("delta"));
		const double star1 = angle(view, m, 0);
		const double delta1 = angle(view, m, 1);
		const QImage running = motorImage(view);
		TEST_ASSERT(advance(session, 0.05));
		TEST_ASSERT(std::abs(turn(star1, angle(view, m, 0)) - 11.0) < 1.0);
		TEST_ASSERT(std::abs(turn(delta1, angle(view, m, 1)) - 22.0) < 1.0);
		TEST_ASSERT(motorImage(view) != running);
	}

	TEST_FUNCTION(arcReversesWithPhaseSequence)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace MotorAnimationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		SheetView view(12);
		TEST_ASSERT(startStarDelta(session, view, true));
		TEST_ASSERT(session.run(QStringLiteral("query.signal"), { { "signal", "M1.on" } }).data.toBool());
		TEST_COMPARE(speed(session), -1.0);
		const Motor m = motor(view);
		TEST_COMPARE(int(m.rules.size()), 2);

		const double star0 = angle(view, m, 0);
		const QImage before = motorImage(view);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(std::abs(turn(star0, angle(view, m, 0)) + 22.0) < 1.0);	// the other way round
		TEST_ASSERT(motorImage(view) != before);
	}

	TEST_FUNCTION(arcStandsStillPausedAndStopped)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace MotorAnimationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		SheetView view(13);
		TEST_ASSERT(startStarDelta(session, view, false));
		const Motor m = motor(view);
		TEST_COMPARE(int(m.rules.size()), 2);

		// Paused (between advances the unthreaded runner is paused): repaints draw the same arc.
		TEST_ASSERT(session.run(QStringLiteral("sim.pause"), { { "paused", true } }).ok);
		QCoreApplication::processEvents();
		const double paused = angle(view, m, 0);
		const QImage still = motorImage(view);
		view.repaint();
		QCoreApplication::processEvents();
		TEST_COMPARE(angle(view, m, 0), paused);
		TEST_ASSERT(motorImage(view) == still);

		// A single step moves it by the time of one step only (a few milliseconds: about a degree).
		TEST_ASSERT(session.run(QStringLiteral("sim.step")).ok);
		QCoreApplication::processEvents();
		TEST_ASSERT(std::abs(turn(paused, angle(view, m, 0))) < 5.0);

		// Stopped: no frame, no animation values, the drawn state; repaints draw the same.
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QCoreApplication::processEvents();
		TEST_ASSERT(view.frame() == nullptr);
		TEST_ASSERT(view.animation().value({}, m.instance, m.rules[0]) == nullptr);
		const QImage stopped = motorImage(view);
		view.repaint();
		QCoreApplication::processEvents();
		TEST_ASSERT(motorImage(view) == stopped);
	}
};

TEST_INSTANTIATE(TST_motorAnimation);
