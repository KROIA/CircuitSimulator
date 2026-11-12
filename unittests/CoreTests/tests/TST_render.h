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

	inline QColor pixelAt(const QImage& image, const QPointF& p)
	{
		return pixelAt(image, p.x(), p.y());
	}

	// The body of an unturned, unmirrored part on the sheet: the first top-level rect of its IEC symbol filled with
	// the theme's `fill` (a coil's box). An empty rect when there is none.
	inline QRectF filledBody(const Project& project, const Instance& instance)
	{
		const Definition* definition = project.definition(instance.definition);
		const Symbol* symbol = definition ? symbolOf(*definition) : nullptr;
		if (!symbol || instance.rotation != 0 || instance.mirrored)
			return {};
		for (const SymbolShape& shape : symbol->shapes)
			if (shape.type == SymbolShape::Type::Rect && shape.fill == QLatin1String("fill") && shape.points.size() == 2)
				return QRectF(shape.points[0], shape.points[1]).normalized().translated(QPointF(instance.position));
		return {};
	}

	// A point inside the body, 3 px in from its top-left corner: past the 2 px outline and its antialiasing, clear of
	// a text centred in the body (the coil's voltage).
	inline QPointF insideBody(const QRectF& body)
	{
		return body.topLeft() + QPointF(3.0 / kPixelsPerGrid, 3.0 / kPixelsPerGrid);
	}

	// The middle of the lead from the instance's topmost pin to its body: a stroke of the symbol, not a wire.
	inline QPointF upperLeadMiddle(const Project& project, const Instance& instance, const QRectF& body)
	{
		QPoint pin = instance.position;
		for (const PinDecl& decl : project.definition(instance.definition)->pins())
			if (instance.pinPosition(decl).y() < pin.y())
				pin = instance.pinPosition(decl);
		return QPointF(pin.x(), (pin.y() + body.top()) / 2);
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

		// Every part has its symbol's bounds (not the stand-in box) and is found at their centre and just inside
		// their corners.
		for (const Instance& instance : block->sheet(sheet)->instances())
		{
			const QRectF bounds = instanceBounds(project, instance);
			const Symbol* symbol = symbolOf(*project.definition(instance.definition));
			TEST_ASSERT(symbol != nullptr);
			TEST_ASSERT(bounds == symbol->bounds.translated(QPointF(instance.position)));
			TEST_COMPARE(elementAt(project, *block, sheet, bounds.center()), instance.id());
			TEST_COMPARE(elementAt(project, *block, sheet, bounds.topLeft() + QPointF(0.05, 0.05)), instance.id());
			TEST_COMPARE(elementAt(project, *block, sheet, bounds.bottomRight() - QPointF(0.05, 0.05)), instance.id());
		}

		// Element at a point: part (its pin origin and the symbol beside the box), wire within the tolerance, nothing.
		const QRectF coilBounds = instanceBounds(project, *block->instance(coil));
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(8, 17)), coil);
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(coilBounds.left() + 0.05, 17)), coil);
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(coilBounds.left() - 0.05, 17)), Id(0));
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(15, 4.2)), topRail);
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(8, 14.5)), coilLead);	// between S2's and K1's bounds
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(15, 5)), Id(0));
		TEST_COMPARE(elementAt(project, *block, sheet, QPointF(15, 5), 1.0), topRail);

		// Elements in a rectangle: wholly inside only. The coil's bounds grown to its lead's upper end (8, 14) take
		// the coil and the lead, but neither S2 above nor the rail.
		const QRectF around = coilBounds.united(QRectF(QPointF(8, 14), QSizeF(0.001, 0.001))).adjusted(-0.1, -0.1, 0.1, 0.1);
		const std::vector<Id> inside = elementsIn(project, *block, sheet, around);
		auto has = [&inside](Id id) { return std::find(inside.begin(), inside.end(), id) != inside.end(); };
		TEST_ASSERT(has(coil) && has(coilLead));
		TEST_ASSERT(!has(s2) && !has(topRail));
		// Cut the coil's bounds by a little on one side and the coil is no longer wholly inside; the lead still is.
		const std::vector<Id> cut = elementsIn(project, *block, sheet, around.adjusted(0.2, 0, 0, 0));
		TEST_ASSERT(std::find(cut.begin(), cut.end(), coil) == cut.end());
		TEST_ASSERT(std::find(cut.begin(), cut.end(), coilLead) != cut.end());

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
		const Definition* block = project.definition(project.root);
		TEST_ASSERT(block != nullptr);
		const Instance* coil = block->instance(instanceAt(*block, block->sheets().front().id(), { 8, 17 }));	// K1
		TEST_ASSERT(coil != nullptr);
		const QRectF body = filledBody(project, *coil);
		TEST_ASSERT(!body.isEmpty() && instanceBounds(project, *coil).contains(body));
		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
		{
			const Theme& theme = Theme::get(kind);
			const QImage image = render(project, kind);
			TEST_ASSERT(!image.isNull());
			TEST_ASSERT(pixelAt(image, 36.5, 1.5) == theme.bg);			// paper
			TEST_ASSERT(pixelAt(image, 35, 5) == (theme.showGrid ? theme.grid : theme.bg));	// a major grid dot
			TEST_ASSERT(pixelAt(image, 15, 4) == theme.ink);				// top rail
			TEST_ASSERT(pixelAt(image, 8, 4) == theme.ink);				// junction dot of the T at (8, 4)
			TEST_ASSERT(pixelAt(image, insideBody(body)) == theme.fill);	// inside K1's coil box
			TEST_ASSERT(pixelAt(image, body.center().x(), body.top()) == theme.ink);	// its outline
			TEST_ASSERT(pixelAt(image, upperLeadMiddle(project, *coil, body)) == theme.ink);	// its upper lead
		}
	}

	// Simulating: wires take their potential colour (DC + red, M blue), K1's coil box fills with `on` and its upper
	// lead turns DC + once S2 latched it.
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
		const Definition* block = project.definition(project.root);
		TEST_ASSERT(block != nullptr);
		const Instance* coil = block->instance(instanceAt(*block, block->sheets().front().id(), { 8, 17 }));	// K1
		TEST_ASSERT(coil != nullptr);
		const QRectF body = filledBody(project, *coil);
		TEST_ASSERT(!body.isEmpty());
		const QPointF lead = upperLeadMiddle(project, *coil, body);

		QImage image = render(project, Theme::Kind::Dark, simulation.frame().get());
		TEST_ASSERT(pixelAt(image, 15, 4) == theme.plus);
		TEST_ASSERT(pixelAt(image, 15, 20) == theme.m);
		TEST_ASSERT(pixelAt(image, insideBody(body)) == theme.fill);
		TEST_ASSERT(pixelAt(image, lead) == theme.dead);	// S2 open: the coil's upper net is unlabelled

		press(simulation, project, "S2.closed", 0.050);
		simulation.advance(0.100);
		TEST_ASSERT(flag(simulation, project, "K1.on"));
		image = render(project, Theme::Kind::Dark, simulation.frame().get());
		TEST_ASSERT(pixelAt(image, insideBody(body)) == theme.on);
		TEST_ASSERT(pixelAt(image, lead) == theme.plus);
	}
};

TEST_INSTANTIATE(TST_render);
