// @file TST_busRender.h
// @brief Tests of drawing buses (T-081) on the bus fixture of TST_busCompile (a motor fed through a 3P+N+PE bus across
// a block boundary): busNets() finds the bus wires on both sides and no marker; a Port wired to a lamp pin is a
// mismatch marker; while running, the bus wire is drawn in ink (not in member 0's phase colour) with no flow dots on
// it, and the probe on it reads member 0 and names it.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_busCompile.h"
#include <QImage>
#include <QPainter>

class TST_busRender : public UnitTest::Test
{
	TEST_CLASS(TST_busRender)
public:
	TST_busRender()
		: Test("TST_busRender")
	{
		ADD_TEST(TST_busRender::busWiresAndMarkers);
		ADD_TEST(TST_busRender::runningBusDrawnInInk);
	}

private:
	TEST_FUNCTION(busWiresAndMarkers)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusCompileTestHelpers;

		Fixture f = motorThroughBus();
		const Definition* root = f.project.definition(f.project.root);
		const Definition* drive = f.project.definition(f.drive);
		TEST_ASSERT(root && drive);
		if (!root || !drive)
			return;
		const std::shared_ptr<const BusNets> outer = busNets(f.project, *root);
		TEST_ASSERT(outer->isBusWire(f.rootBusWire));
		TEST_COMPARE(int(outer->wires.size()), 1);	// the member wires are single conductors
		TEST_ASSERT(outer->markers.empty());
		const std::shared_ptr<const BusNets> inner = busNets(f.project, *drive);
		TEST_ASSERT(inner->isBusWire(f.innerBusWire));
		TEST_COMPARE(int(inner->wires.size()), 1);
		TEST_ASSERT(inner->markers.empty());
		const Definition* portPart = f.project.definition(drive->instance(f.port)->definition);
		TEST_ASSERT(portPart && inner->pins.count(PinRef{ f.port, pinsOf(f.project, *portPart).front().id() }) == 1);

		// Another bus type on the port: one mismatch marker, in the middle of the inner bus wire's first segment.
		Fixture other = motorThroughBus(kSinglePhase);
		const std::shared_ptr<const BusNets> mismatch = busNets(other.project, *other.project.definition(other.drive));
		TEST_COMPARE(int(mismatch->markers.size()), 1);
		if (mismatch->markers.size() == 1)
		{
			TEST_COMPARE(mismatch->markers.front().code, QStringLiteral("compile.busMismatch"));
			TEST_COMPARE(mismatch->markers.front().sheet, other.driveSheet);
			TEST_COMPARE(mismatch->markers.front().position, QPointF(4, 8));
		}
	}

	TEST_FUNCTION(runningBusDrawnInInk)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusCompileTestHelpers;

		const Fixture f = motorThroughBus();
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT(result.model != nullptr);
		if (!result.model)
			return;
		Simulation simulation(result.model);
		simulation.advance(0.002);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const Definition* root = f.project.definition(f.project.root);
		TEST_ASSERT(frame && root);
		if (!frame || !root)
			return;

		// The bus wire (28, 30) - (28, 50) - ...: ink at the middle of its first segment, with flow dots on.
		const Theme& theme = Theme::get(Theme::Kind::Light);
		SheetRenderer renderer(f.project, *root, f.rootSheet, theme);
		renderer.setFrame(frame.get());
		renderer.setFlowVisible(true);
		TEST_COMPARE(renderer.wireWidth(f.rootBusWire), theme.busWidth);
		constexpr double kPixels = 20;
		const QRectF area(26, 38, 4, 4);
		QImage image((area.size() * kPixels).toSize(), QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::white);
		{
			QPainter painter(&image);
			painter.scale(kPixels, kPixels);
			painter.translate(-area.topLeft());
			renderer.paint(painter, area);
		}
		for (const double y : { 39.0, 40.0, 41.0 })
		{
			const QPoint pixel = ((QPointF(28, y) - area.topLeft()) * kPixels).toPoint();
			TEST_COMPARE(image.pixelColor(pixel).rgb(), theme.ink.rgb());
		}

		// The probe reads member 0 (L1) and names it.
		const ProbeResult probed = probe(*frame, f.project, *root, f.rootSheet, {}, QPointF(28, 40));
		TEST_ASSERT(probed.kind == ProbeResult::Kind::Wire);
		TEST_COMPARE(probed.wire, f.rootBusWire);
		TEST_COMPARE(probed.member, QStringLiteral("L1"));
		TEST_COMPARE(probed.label, QStringLiteral("L1"));
	}
};

TEST_INSTANTIATE(TST_busRender);
