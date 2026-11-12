// @file TST_render.h
// @brief Tests of the render module (05-editor-architecture section 7): theme tokens, hit testing on the latch,
// the latch rendered into a QImage in every theme, frame colouring.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_behaviours.h"
#include <QImage>
#include <QPainter>
#include <algorithm>

namespace RenderTestHelpers
{
	using namespace CircuitSimulator;

	constexpr int kPixelsPerGrid = 20;

	// The id of the instance placed at `position` in the root sheet; 0 when there is none.
	inline Id instanceAt(const Definition& block, Id sheet, const QPoint& position)
	{
		for (const Instance& instance : block.sheet(sheet)->instances())
			if (instance.position == position)
				return instance.id();
		return 0;
	}

	// The id of the wire with exactly these two points; 0 when there is none.
	inline Id wireBetween(const Definition& block, Id sheet, const QPoint& a, const QPoint& b)
	{
		for (const Wire& wire : block.sheet(sheet)->wires())
			if (wire.points == std::vector<QPoint>{ a, b })
				return wire.id();
		return 0;
	}

	// Renders the sheet's grid rect (0, 0)-(40, 25) at 20 px per grid.
	inline QImage render(const Project& project, Theme::Kind kind, const Frame* frame = nullptr)
	{
		const Definition& block = *project.definition(project.root);
		QImage image(40 * kPixelsPerGrid, 25 * kPixelsPerGrid, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		SheetRenderer renderer(project, block, block.sheets().front().id(), Theme::get(kind));
		renderer.setFrame(frame);
		QPainter painter(&image);
		painter.scale(kPixelsPerGrid, kPixelsPerGrid);
		renderer.paint(painter, QRectF(0, 0, 40, 25));
		painter.end();
		return image;
	}

	// Colour of the pixel whose top-left corner is the grid point (x, y).
	inline QColor pixelAt(const QImage& image, double x, double y)
	{
		return image.pixelColor(int(x * kPixelsPerGrid), int(y * kPixelsPerGrid));
	}
}

class TST_render : public UnitTest::Test
{
	TEST_CLASS(TST_render)
public:
	TST_render()
		: Test("TST_render")
	{
		ADD_TEST(TST_render::themeTokens);
		ADD_TEST(TST_render::hitTestingOnLatch);
		ADD_TEST(TST_render::latchRendersInAllThemes);
		ADD_TEST(TST_render::frameColouring);
	}

private:
	// Dark and light are the web app's THEMES; print is light on white without the grid.
	TEST_FUNCTION(themeTokens)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const Theme& dark = Theme::get(Theme::Kind::Dark);
		const Theme& light = Theme::get(Theme::Kind::Light);
		const Theme& print = Theme::get(Theme::Kind::Print);
		TEST_ASSERT(dark.bg == QColor("#1b1e24") && dark.ink == QColor("#d7dae0") && dark.flow == QColor("#ffe066"));
		TEST_ASSERT(light.grid == QColor("#d3d8de") && light.on == QColor("#40c057") && light.peY == QColor("#e6b800"));
		TEST_ASSERT(dark.showGrid && light.showGrid && !print.showGrid);
		TEST_ASSERT(print.bg == QColor(Qt::white) && print.ink == light.ink);
		TEST_ASSERT(dark.potential("L1") == dark.l1 && dark.potential("PE") == dark.peG && dark.potential("DC+") == dark.plus);
		TEST_ASSERT(!dark.potential("").isValid() && !dark.potential("X").isValid());
	}

	TEST_FUNCTION(hitTestingOnLatch)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace RenderTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		const Definition* block = project.definition(project.root);
		TEST_ASSERT(block && block->sheets().size() == 1);
		const Id sheet = block->sheets().front().id();
		const Id coil = instanceAt(*block, sheet, { 8, 17 });		// K1
		const Id s2 = instanceAt(*block, sheet, { 8, 12 });
		const Id topRail = wireBetween(*block, sheet, { 2, 4 }, { 30, 4 });
		const Id coilLead = wireBetween(*block, sheet, { 8, 14 }, { 8, 15 });
		TEST_ASSERT(coil != 0 && s2 != 0 && topRail != 0 && coilLead != 0);

		// Every part is found at the centre of its box.
		for (const Instance& instance : block->sheet(sheet)->instances())
			TEST_COMPARE(elementAt(project, *block, sheet, standInBox(project, instance).center()), instance.id());

		// Element at a point: part, wire within the tolerance, nothing.
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(8, 17)), coil);
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(15, 4.2)), topRail);
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(15, 5)), Id(0));
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(15, 5), 1.0), topRail);

		// Elements in a rectangle: wholly inside only.
		const std::vector<Id> inside = elementsIn(project, *block, sheet, QRectF(QPointF(7, 13.5), QPointF(9, 20.5)));
		auto has = [&inside](Id id) { return std::find(inside.begin(), inside.end(), id) != inside.end(); };
		TEST_ASSERT(has(coil) && has(coilLead));
		TEST_ASSERT(!has(s2) && !has(topRail));

		// Nearest pin: the coil's upper pin at (8, 15), nothing far away.
		const std::optional<PinHit> pin = nearestPin(project, *block, sheet, QPointF(8.2, 15.3));
		TEST_ASSERT(pin.has_value());
		TEST_COMPARE(pin->pin.instance, coil);
		TEST_ASSERT(pin->position == QPoint(8, 15));
		TEST_ASSERT(!nearestPin(project, *block, sheet, QPointF(36, 12)).has_value());

		// Nearest wire point: snapped to the grid along the wire.
		const std::optional<WirePointHit> wirePoint = nearestWirePoint(*block, sheet, QPointF(15.3, 4.4));
		TEST_ASSERT(wirePoint.has_value());
		TEST_COMPARE(wirePoint->wire, topRail);
		TEST_ASSERT(wirePoint->position == QPoint(15, 4));
		TEST_ASSERT(!nearestWirePoint(*block, sheet, QPointF(15, 6)).has_value());
	}

	TEST_FUNCTION(latchRendersInAllThemes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace RenderTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		TEST_ASSERT(project.definition(project.root) != nullptr);
		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
		{
			const Theme& theme = Theme::get(kind);
			const QImage image = render(project, kind);
			TEST_ASSERT(!image.isNull());
			TEST_ASSERT(pixelAt(image, 36.5, 1.5) == theme.bg);			// paper
			TEST_ASSERT(pixelAt(image, 35, 5) == (theme.showGrid ? theme.grid : theme.bg));	// a major grid dot
			TEST_ASSERT(pixelAt(image, 15, 4) == theme.ink);				// top rail
			TEST_ASSERT(pixelAt(image, 8, 17) == theme.fill);				// inside K1's box
			TEST_ASSERT(pixelAt(image, 8, 4) == theme.ink);				// junction dot of the T at (8, 4)
		}
	}

	// Simulating: wires take their potential colour (DC + red, M blue), K1's box fills with `on` once S2 latched it.
	TEST_FUNCTION(frameColouring)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;
		using namespace RenderTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		Simulation simulation(compiled(project));
		simulation.advance(0.050);
		const Theme& theme = Theme::get(Theme::Kind::Dark);

		QImage image = render(project, Theme::Kind::Dark, simulation.frame().get());
		TEST_ASSERT(pixelAt(image, 15, 4) == theme.plus);
		TEST_ASSERT(pixelAt(image, 15, 20) == theme.m);
		TEST_ASSERT(pixelAt(image, 8, 17) == theme.fill);

		press(simulation, project, "S2.closed", 0.050);
		simulation.advance(0.100);
		TEST_ASSERT(flag(simulation, project, "K1.on"));
		image = render(project, Theme::Kind::Dark, simulation.frame().get());
		TEST_ASSERT(pixelAt(image, 8, 17) == theme.on);
	}
};

TEST_INSTANTIATE(TST_render);
