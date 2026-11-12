// @file TST_overlays.h
// @brief Tests of the simulation overlays (T-049): phase colour and brightness at known times, the flow offset for DC
// and AC, PE drawn green and yellow, flow dots, the warning sign at a motor missing a phase, the legend.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_behaviours.h"
#include "tests/TST_render.h"
#include <QImage>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <complex>

namespace OverlayTestHelpers
{
	using namespace CircuitSimulator;
	using namespace RenderTestHelpers;

	constexpr double kPi = 3.14159265358979323846;

	inline NetworkSolver::Value value(double dc, double acMagnitude = 0, double acAngle = 0)
	{
		NetworkSolver::Value v;
		v.dc = dc;
		v.ac = std::polar(acMagnitude, acAngle);
		return v;
	}

	// Renders the grid rect `area` of the root sheet at 20 px per grid.
	inline QImage renderArea(const Project& project, const Frame* frame, const QRectF& area, bool flow = false,
							 Theme::Kind kind = Theme::Kind::Dark)
	{
		const Definition& block = *project.definition(project.root);
		QImage image(int(area.width() * kPixelsPerGrid), int(area.height() * kPixelsPerGrid), QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		SheetRenderer renderer(project, block, block.sheets().front().id(), Theme::get(kind));
		renderer.setFrame(frame);
		renderer.setFlowVisible(flow);
		QPainter painter(&image);
		painter.scale(kPixelsPerGrid, kPixelsPerGrid);
		painter.translate(-area.topLeft());
		renderer.paint(painter, area);
		painter.end();
		return image;
	}

	inline int countPixels(const QImage& image, const QColor& colour, const QRect& region = QRect())
	{
		const QRect area = region.isNull() ? image.rect() : region.intersected(image.rect());
		int count = 0;
		for (int y = area.top(); y <= area.bottom(); ++y)
			for (int x = area.left(); x <= area.right(); ++x)
				if (image.pixelColor(x, y) == colour)
					++count;
		return count;
	}
}

class TST_overlays : public UnitTest::Test
{
	TEST_CLASS(TST_overlays)
public:
	TST_overlays()
		: Test("TST_overlays")
	{
		ADD_TEST(TST_overlays::phaseColourAndBrightness);
		ADD_TEST(TST_overlays::netStyleByLabelAndPotential);
		ADD_TEST(TST_overlays::flowOffsetDc);
		ADD_TEST(TST_overlays::flowOffsetAc);
		ADD_TEST(TST_overlays::peDrawsGreenAndYellow);
		ADD_TEST(TST_overlays::phaseWireBrightnessFollowsTime);
		ADD_TEST(TST_overlays::flowDotsOnlyWhenSwitchedOn);
		ADD_TEST(TST_overlays::warningSignAtMotorMissingAPhase);
		ADD_TEST(TST_overlays::legendInCorner);
	}

private:
	// Nearest phase: L1 at 0, L2 at -120, L3 at +120 degrees, any multiple of 360 away. Brightness
	// 0.3 + 0.35 * (1 + sin(pi t + angle)) on simulation time (display frequency 0.5 Hz, D-039 Q8).
	TEST_FUNCTION(phaseColourAndBrightness)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace OverlayTestHelpers;

		TEST_COMPARE(nearestPhase(0.0), 0);
		TEST_COMPARE(nearestPhase(0.5), 0);
		TEST_COMPARE(nearestPhase(-2 * kPi / 3), 1);
		TEST_COMPARE(nearestPhase(-2 * kPi / 3 + 0.9), 1);
		TEST_COMPARE(nearestPhase(2 * kPi / 3), 2);
		TEST_COMPARE(nearestPhase(4 * kPi / 3), 1);		// = -120 degrees
		TEST_COMPARE(nearestPhase(4 * kPi + 0.1), 0);
		TEST_COMPARE(nearestPhase(-4 * kPi + 2 * kPi / 3), 2);

		TEST_COMPARE_F(displayAngle(1.0), kPi, 1e-12);
		TEST_COMPARE_F(phaseBrightness(0.0, 0.0), 0.65, 1e-12);
		TEST_COMPARE_F(phaseBrightness(0.0, 0.5), 1.0, 1e-12);
		TEST_COMPARE_F(phaseBrightness(0.0, 1.0), 0.65, 1e-12);
		TEST_COMPARE_F(phaseBrightness(0.0, 1.5), 0.3, 1e-12);
		TEST_COMPARE_F(phaseBrightness(0.0, 2.5), 1.0, 1e-12);	// period 2 s
		TEST_COMPARE_F(phaseBrightness(-2 * kPi / 3, 7.0 / 6.0), 1.0, 1e-12);	// L2 peaks 2/3 s after L1
		TEST_COMPARE_F(phaseBrightness(2 * kPi / 3, 0.5), 0.3 + 0.35 * (1 + std::sin(kPi / 2 + 2 * kPi / 3)), 1e-12);
	}

	TEST_FUNCTION(netStyleByLabelAndPotential)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace OverlayTestHelpers;

		const Theme& theme = Theme::get(Theme::Kind::Dark);
		const NetStyle pe = netStyle(theme, "PE", value(0), 0.3);
		TEST_ASSERT(pe.pe && pe.colour == theme.peG && pe.alpha == 1.0);
		TEST_ASSERT(netStyle(theme, "N", value(0, 0.5), 0).colour == theme.n);
		TEST_ASSERT(netStyle(theme, "M", value(0), 0).colour == theme.m);
		TEST_ASSERT(!netStyle(theme, "N", value(0), 0).pe);

		// The phase from the angle, not the label; the brightness from the node's own angle.
		const NetStyle l2 = netStyle(theme, "L1", value(0, 325, -2 * kPi / 3 + 0.2), 0.25);
		TEST_ASSERT(l2.colour == theme.l2 && !l2.pe);
		TEST_COMPARE_F(l2.alpha, phaseBrightness(-2 * kPi / 3 + 0.2, 0.25), 1e-12);
		TEST_ASSERT(netStyle(theme, "", value(0, 325, 0), 0).colour == theme.l1);
		TEST_ASSERT(netStyle(theme, "", value(0, 325, 2 * kPi / 3), 0).colour == theme.l3);

		// DC + above 1 V without an AC phase; dead otherwise (also a small AC part).
		const NetStyle plus = netStyle(theme, "", value(24, 2), 0);
		TEST_ASSERT(plus.colour == theme.plus && plus.alpha == 1.0);
		TEST_ASSERT(netStyle(theme, "", value(0.5), 0).colour == theme.dead);
		TEST_ASSERT(netStyle(theme, "", value(0, 4.9), 0).colour == theme.dead);
		TEST_ASSERT(netStyle(Theme::get(Theme::Kind::Light), "", value(-3), 0).colour == Theme::get(Theme::Kind::Light).dead);
	}

	// DC: 2 grid/s in the direction of the current, wrapped to the 0.8 grid gap.
	TEST_FUNCTION(flowOffsetDc)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace OverlayTestHelpers;

		TEST_COMPARE_F(flowOffset(value(0.5), 0.0), 0.0, 1e-12);
		TEST_COMPARE_F(flowOffset(value(0.5), 0.1), 0.2, 1e-12);
		TEST_COMPARE_F(flowOffset(value(0.5), 0.5), 0.2, 1e-9);		// 1.0 - 0.8
		TEST_COMPARE_F(flowOffset(value(2.0), 0.1), 0.2, 1e-12);	// the speed does not depend on the current
		TEST_COMPARE_F(flowOffset(value(-0.5), 0.1), 0.6, 1e-12);	// against the piece's direction
		TEST_COMPARE_F(flowOffset(value(0.0005), 0.1), 0.0, 1e-12);	// below 1 mA: no flow
		for (const double t : { 0.0, 0.37, 1.0, 12.3 })
		{
			const double offset = flowOffset(value(0.1, 0.05), t);	// DC dominates
			TEST_ASSERT(offset >= 0.0 && offset < Overlay::kFlowGap);
		}
	}

	// AC: the integral of 4 grid/s * sin(pi t + phi): -4/pi cos(pi t + phi), wrapped; it turns at the zero crossings
	// of the current and repeats every 2 s.
	TEST_FUNCTION(flowOffsetAc)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace OverlayTestHelpers;

		const double swing = Overlay::kFlowSpeedAc / kPi;
		const auto wrapped = [](double offset)
		{
			const double r = std::fmod(offset, Overlay::kFlowGap);
			return r < 0 ? r + Overlay::kFlowGap : r;
		};
		// Offsets on the circle of one gap (0 and just below the gap are the same place).
		const auto same = [&wrapped](double a, double b)
		{
			const double d = wrapped(a - b);
			return std::min(d, Overlay::kFlowGap - d) < 1e-9;
		};
		const NetworkSolver::Value ac = value(0, 2.0, 0.0);
		TEST_ASSERT(same(flowOffset(ac, 0.0), -swing));
		TEST_ASSERT(same(flowOffset(ac, 0.5), 0.0));
		TEST_ASSERT(same(flowOffset(ac, 1.0), swing));
		TEST_ASSERT(same(flowOffset(value(0.3, 2.0, kPi / 2), 0.0), 0.0));	// the current's phase shifts it
		for (const double t : { 0.1, 0.33, 0.8 })
		{
			TEST_ASSERT(same(flowOffset(ac, 1.0 + t), flowOffset(ac, 1.0 - t)));	// back the same way after the turn
			TEST_ASSERT(same(flowOffset(ac, t + 2.0), flowOffset(ac, t)));
			TEST_ASSERT(flowOffset(ac, t) >= 0.0 && flowOffset(ac, t) < Overlay::kFlowGap);
		}
		// Between the turns the dots move one way: forward in the first half period, back in the second.
		TEST_ASSERT(wrapped(flowOffset(ac, 0.51) - flowOffset(ac, 0.5)) < 0.1);
		TEST_ASSERT(wrapped(flowOffset(ac, 1.5) - flowOffset(ac, 1.51)) < 0.1);
		TEST_COMPARE_F(flowOffset(value(0, 0.0005), 0.3), 0.0, 1e-12);
	}

	// The star-delta example's PE wires: solid green with yellow dashes on top.
	TEST_FUNCTION(peDrawsGreenAndYellow)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;
		using namespace OverlayTestHelpers;

		const Project project = loadOrEmpty(kStarDeltaPath);
		Simulation simulation(compiled(project));
		simulation.advance(0.050);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		TEST_ASSERT(frame && frame->electrical);

		// A straight root-sheet segment of at least one grid between two PE nodes.
		const RuntimeModel& model = *frame->model;
		const RuntimeModel::WireSegment* pe = nullptr;
		for (const RuntimeModel::WireSegment& segment : model.segments)
		{
			const QPoint d = segment.to - segment.from;
			if (segment.block.empty() && frame->electrical->labels[std::size_t(segment.a)] == QLatin1String("PE")
				&& (d.x() == 0 || d.y() == 0) && std::abs(d.x()) + std::abs(d.y()) >= 2)
			{
				pe = &segment;
				break;
			}
		}
		TEST_ASSERT_M(pe != nullptr, "the example has a PE wire");

		const Theme& theme = Theme::get(Theme::Kind::Dark);
		const QRectF area = QRectF(QPointF(pe->from), QPointF(pe->to)).normalized().adjusted(-1, -1, 1, 1);
		const QImage image = renderArea(project, frame.get(), area);
		int green = 0;
		int yellow = 0;
		const QPointF step = QPointF(pe->to - pe->from) / (20.0 * (std::abs(pe->to.x() - pe->from.x()) + std::abs(pe->to.y() - pe->from.y())));
		for (QPointF p = QPointF(pe->from) + step * 10; ; p += step)	// half a grid in from each end (junction dots)
		{
			const QPointF fromEnd = QPointF(pe->to) - p;
			if (std::abs(fromEnd.x()) + std::abs(fromEnd.y()) < 0.5)
				break;
			const QColor colour = image.pixelColor(int((p.x() - area.left()) * kPixelsPerGrid), int((p.y() - area.top()) * kPixelsPerGrid));
			green += colour == theme.peG;
			yellow += colour == theme.peY;
		}
		TEST_ASSERT_M(green >= 3 && yellow >= 3, QString("green %1, yellow %2").arg(green).arg(yellow).toStdString());
	}

	// Mains 3~ to a motor: the L1 wire's opacity follows sin(pi t) at the frame's time.
	TEST_FUNCTION(phaseWireBrightnessFollowsTime)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;
		using namespace OverlayTestHelpers;

		const Project project = motorCircuit(loadOrEmpty(kLibraryPath), "motor3", { 0, 1, 2 });
		Simulation simulation(compiled(project));
		const Theme& theme = Theme::get(Theme::Kind::Dark);
		const QRectF area(0, 0, 20, 25);
		const QPointF onL1(6.5, 6);	// the L1 wire (2,6)-(10,6), between two grid dots
		double angle = 0;			// of the L1 node at (2,6), near 0 (the source's impedance shifts it a little)
		const auto alphaAt = [&](double time)
		{
			simulation.advance(time - simulation.time());
			const Frame& frame = *simulation.frame();
			for (std::size_t n = 0; n < frame.model->nodes.size(); ++n)
				if (frame.model->nodes[n].block.empty() && frame.model->nodes[n].point == QPoint(2, 6))
					angle = std::arg(frame.electrical->nodes[n].ac);
			const QImage image = renderArea(project, &frame, area);
			const QColor drawn = image.pixelColor(int(onL1.x() * kPixelsPerGrid), int(onL1.y() * kPixelsPerGrid));
			// bg * (1 - a) + l1 * a, per channel; red has the widest spread.
			return (drawn.redF() - theme.bg.redF()) / (theme.l1.redF() - theme.bg.redF());
		};
		const double atPeak = alphaAt(0.5);
		TEST_ASSERT(nearestPhase(angle) == 0);
		TEST_COMPARE_F(atPeak, phaseBrightness(angle, 0.5), 0.02);
		const double atZero = alphaAt(1.0);
		TEST_ASSERT_M(std::abs(atZero - phaseBrightness(angle, 1.0)) < 0.02, std::to_string(atZero) + " vs " + std::to_string(phaseBrightness(angle, 1.0)) + " t " + std::to_string(simulation.time()));
		const double atTrough = alphaAt(1.5);
		TEST_COMPARE_F(atTrough, phaseBrightness(angle, 1.5), 0.02);
		TEST_ASSERT_M(atPeak > 0.95 && atTrough < 0.35, std::to_string(atPeak) + " " + std::to_string(atTrough) + " angle " + std::to_string(angle));
	}

	// The latch with K1 latched: flow-coloured dots on the wires only with the flow switched on.
	TEST_FUNCTION(flowDotsOnlyWhenSwitchedOn)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;
		using namespace OverlayTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		Simulation simulation(compiled(project));
		simulation.advance(0.050);
		press(simulation, project, "S2.closed", 0.050);
		simulation.advance(0.100);
		TEST_ASSERT(flag(simulation, project, "K1.on"));
		const Theme& theme = Theme::get(Theme::Kind::Dark);
		const QRectF area(0, 0, 40, 25);
		TEST_COMPARE(countPixels(renderArea(project, simulation.frame().get(), area, false), theme.flow), 0);
		const int dots = countPixels(renderArea(project, simulation.frame().get(), area, true), theme.flow);
		TEST_ASSERT_M(dots > 50, QString("%1 flow pixels").arg(dots).toStdString());
		TEST_COMPARE(countPixels(renderArea(project, nullptr, area, true), theme.flow), 0);	// edit mode: none
	}

	// Phase L3 not wired: the motor raises runtime.phaseMissing and gets a warning sign at its top-right corner.
	TEST_FUNCTION(warningSignAtMotorMissingAPhase)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;
		using namespace OverlayTestHelpers;

		const Theme& theme = Theme::get(Theme::Kind::Dark);
		const QRectF area(0, 0, 25, 30);
		for (const bool missing : { false, true })
		{
			const Project project = motorCircuit(loadOrEmpty(kLibraryPath), "motor3", { 0, 1, missing ? -1 : 2 });
			Simulation simulation(compiled(project));
			simulation.advance(0.100);
			const bool raised = std::any_of(simulation.frame()->active.begin(), simulation.frame()->active.end(),
											[](const Diagnostic& d) { return d.code == QLatin1String("runtime.phaseMissing"); });
			TEST_COMPARE(raised, missing);

			const Definition& block = *project.definition(project.root);
			const Instance* motor = block.instance(RenderTestHelpers::instanceAt(block, block.sheets().front().id(), { 12, 20 }));
			TEST_ASSERT(motor != nullptr);
			const QRectF box = instanceBounds(project, *motor);
			const QRect corner(int((box.right() - 0.6) * kPixelsPerGrid), int((box.top() - 0.3) * kPixelsPerGrid), int(0.9 * kPixelsPerGrid),
							   int(0.9 * kPixelsPerGrid));
			const int warn = countPixels(renderArea(project, simulation.frame().get(), area), theme.warn, corner);
			TEST_ASSERT_M(missing ? warn > 5 : warn == 0, QString("%1 warn pixels").arg(warn).toStdString());
		}
	}

	TEST_FUNCTION(legendInCorner)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace OverlayTestHelpers;

		const QRectF viewport(0, 0, 800, 500);
		const QRectF box = legendRect(viewport);
		TEST_ASSERT(viewport.contains(box) && box.width() > 150 && box.height() > 15);
		TEST_COMPARE_F(viewport.right() - box.right(), 10.0, 1e-9);
		TEST_COMPARE_F(viewport.bottom() - box.bottom(), 10.0, 1e-9);

		const Theme& theme = Theme::get(Theme::Kind::Light);
		QImage image(800, 500, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::black);
		QPainter painter(&image);
		drawLegend(painter, viewport, theme);
		painter.end();
		const QRect inner = box.toRect().adjusted(2, 2, -2, -2);
		TEST_ASSERT(countPixels(image, theme.panel, inner) > 100);
		for (const QColor& colour : { theme.l1, theme.n, theme.peG, theme.peY, theme.plus, theme.m })
			TEST_ASSERT(countPixels(image, colour, inner) >= 10);
		TEST_COMPARE(countPixels(image, theme.panel, QRect(0, 0, 200, 400)), 0);
	}
};

TEST_INSTANTIATE(TST_overlays);
