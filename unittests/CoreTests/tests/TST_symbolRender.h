// @file TST_symbolRender.h
// @brief Tests of the symbol renderer (T-037): hit testing on symbol bounds (rotated, mirrored, standards), a test
// symbol with every shape type drawn plain, rotated, mirrored and animated, texts and terminal designations switched
// on and off, text templates, thumbnails, the bundled font, and smoke renders of latch and stardelta (as shipped and
// with generated symbols).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_animation.h"
#include "tests/TST_behaviours.h"
#include "tests/TST_render.h"
#include "tests/TST_symbols.h"

namespace SymbolRenderTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SymbolTestHelpers;

	const QUuid kSheetRoot("5c000000-0000-4000-8000-000000000001");
	const QUuid kShapesPart("5c000000-0000-4000-8000-000000000002");
	const QUuid kPlainPart("5c000000-0000-4000-8000-000000000003");
	const QUuid kTwoStandardsPart("5c000000-0000-4000-8000-000000000004");

	// Rule numbers of everyShape().
	enum Rule : std::size_t
	{
		kFillRule,	// rect: fill "on" when on
		kTurnRule	// group: rotation 90 when closed
	};

	// Every shape type around the origin; bounds x -1.5..2.5, y -2.2..2.2 (asymmetric, so rotation and mirror show).
	//   leads (0,-2)-(0,-1) and (0,2)-(0,1); rect (-1,-1)-(1,1) "fill"; circle (1.5,-1.5) r 0.4 "lamp";
	//   closed triangle (-1.8,1.2) (-1.2,1.2) (-1.5,1.8) "warn"; arc r 1.5 from 0 deg clockwise 90 deg; bold text "M";
	//   group pivot (0,0) with the line (1.2,0.5)-(1.8,0.5); an unknown shape.
	// Text fields: "{tag}" at (2.3, 0) left, "{ratedVoltage} V" at (0, -2.4) bottom.
	inline Symbol everyShape()
	{
		Symbol symbol;
		symbol.bounds = QRectF(-1.5, -2.2, 4.0, 4.4);
		symbol.shapes.push_back(line({ 0, -2 }, { 0, -1 }));
		symbol.shapes.push_back(line({ 0, 2 }, { 0, 1 }));

		SymbolShape rect;
		rect.type = SymbolShape::Type::Rect;
		rect.points = { { -1, -1 }, { 1, 1 } };
		rect.radius = 0.2;
		rect.fill = "fill";
		rect.rules.push_back(stateRule(SymbolRule::Target::Fill, { { when("on"), QString("on"), std::nullopt } }));
		symbol.shapes.push_back(rect);

		SymbolShape circle;
		circle.type = SymbolShape::Type::Circle;
		circle.position = QPointF(1.5, -1.5);
		circle.radius = 0.4;
		circle.fill = "lamp";
		symbol.shapes.push_back(circle);

		SymbolShape triangle;
		triangle.type = SymbolShape::Type::Polyline;
		triangle.points = { { -1.8, 1.2 }, { -1.2, 1.2 }, { -1.5, 1.8 } };
		triangle.closed = true;
		triangle.fill = "warn";
		symbol.shapes.push_back(triangle);

		SymbolShape arc;
		arc.type = SymbolShape::Type::Arc;
		arc.radius = 1.5;
		arc.startAngle = 0;
		arc.sweepAngle = 90;
		arc.dash = { 0.2, 0.1 };
		symbol.shapes.push_back(arc);

		SymbolShape text;
		text.type = SymbolShape::Type::Text;
		text.text = "M";
		text.bold = true;
		text.size = 0.8;
		symbol.shapes.push_back(text);

		SymbolShape group;
		group.type = SymbolShape::Type::Group;
		group.shapes.push_back(line({ 1.2, 0.5 }, { 1.8, 0.5 }));
		group.rules.push_back(stateRule(SymbolRule::Target::Rotation, { { when("closed"), 90.0, std::nullopt } }));
		symbol.shapes.push_back(group);

		SymbolShape unknown;
		unknown.type = SymbolShape::Type::Unknown;
		unknown.raw = json(R"({"type":"spline","points":"0,0 1,1"})");
		symbol.shapes.push_back(unknown);

		symbol.texts.push_back({ "tag", "{tag}", QPointF(2.3, 0), TextAnchor::Left, 0.0 });
		symbol.texts.push_back({ "voltage", "{ratedVoltage} V", QPointF(0, -2.4), TextAnchor::Bottom, 0.0 });
		return symbol;
	}

	inline Definition twoPinPart(const QUuid& id)
	{
		Definition part(Definition::Kind::Part, id);
		part.name = { { "en", "Test part" } };
		part.addPin({ {}, "1", QPoint(0, -2), "A1" });
		part.addPin({ {}, "2", QPoint(0, 2), "A2" });
		ParameterDecl voltage;
		voltage.key = "ratedVoltage";
		voltage.defaultValue = 24.0;
		part.parameters.push_back(voltage);
		ParameterDecl preset;
		preset.key = "preset";
		preset.defaultValue = 0.5;
		part.parameters.push_back(preset);
		return part;
	}

	struct SheetIds
	{
		Id sheet = 0;
		Id plain = 0;		// (10,10), device K7
		Id turned = 0;		// (20,10), rotated 90, 230 V
		Id mirrored = 0;	// (30,10), mirrored
		Id standIn = 0;		// (10,20), part without a symbol
		Id standards = 0;	// (20,20), IEC and ANSI symbols
	};

	inline Project sheetProject(SheetIds& ids)
	{
		Project project;
		project.root = kSheetRoot;
		Definition shapes = twoPinPart(kShapesPart);
		shapes.symbols["IEC"] = everyShape();
		project.addDefinition(shapes);
		project.addDefinition(twoPinPart(kPlainPart));
		Definition standards = twoPinPart(kTwoStandardsPart);
		Symbol iec;
		iec.bounds = QRectF(-3, -3, 6, 6);
		Symbol ansi;
		ansi.bounds = QRectF(-1, -1, 2, 2);
		standards.symbols["IEC"] = iec;
		standards.symbols["ANSI"] = ansi;
		project.addDefinition(standards);

		Definition root(Definition::Kind::Block, kSheetRoot);
		ids.sheet = root.addSheet("Sheet 1");
		const Id device = root.addDevice("K7");
		auto place = [&root, &ids](const QUuid& definition, QPoint position, int rotation, bool mirrored)
		{
			Instance instance;
			instance.definition = definition;
			instance.position = position;
			instance.rotation = rotation;
			instance.mirrored = mirrored;
			return root.addInstance(ids.sheet, instance);
		};
		ids.plain = place(kShapesPart, { 10, 10 }, 0, false);
		ids.turned = place(kShapesPart, { 20, 10 }, 90, false);
		ids.mirrored = place(kShapesPart, { 30, 10 }, 0, true);
		ids.standIn = place(kPlainPart, { 10, 20 }, 0, false);
		ids.standards = place(kTwoStandardsPart, { 20, 20 }, 0, false);
		root.setDevice(ids.plain, device);
		root.instance(ids.turned)->parameters["ratedVoltage"] = 230.0;
		project.addDefinition(root);
		return project;
	}

	// Renders the grid rect (0, 0)-(40, 25) at 20 px per grid.
	inline QImage render(const Project& project, const Theme& theme, const AnimationState* animation = nullptr, const Frame* frame = nullptr)
	{
		const Definition& block = *project.definition(project.root);
		QImage image(40 * RenderTestHelpers::kPixelsPerGrid, 25 * RenderTestHelpers::kPixelsPerGrid, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		SheetRenderer renderer(project, block, block.sheets().front().id(), theme);
		renderer.setFrame(frame);
		renderer.setAnimation(animation);
		QPainter painter(&image);
		painter.scale(RenderTestHelpers::kPixelsPerGrid, RenderTestHelpers::kPixelsPerGrid);
		renderer.paint(painter, QRectF(0, 0, 40, 25));
		painter.end();
		return image;
	}

	// Pixels inside the grid rect `area` whose colour is not `background`.
	inline int pixelsNot(const QImage& image, const QRectF& area, const QColor& background)
	{
		const int k = RenderTestHelpers::kPixelsPerGrid;
		int count = 0;
		for (int x = int(area.left() * k); x < int(area.right() * k); ++x)
			for (int y = int(area.top() * k); y < int(area.bottom() * k); ++y)
				if (image.pixelColor(x, y) != background)
					++count;
		return count;
	}

	// A generated symbol for every part of `project`: a lead from each pin half-way to the origin, and a unit box
	// that fills with `on` while the part is on.
	inline void giveEveryPartASymbol(Project& project)
	{
		for (const auto& [id, definition] : project.definitions())
		{
			if (definition.kind() != Definition::Kind::Part)
				continue;
			Symbol symbol;
			symbol.bounds = QRectF(-0.5, -0.5, 1, 1);
			for (const PinDecl& pin : definition.pins())
			{
				symbol.shapes.push_back(line(QPointF(pin.position), QPointF(pin.position) * 0.5));
				symbol.bounds |= QRectF(QPointF(pin.position) - QPointF(0.05, 0.05), QSizeF(0.1, 0.1));
			}
			SymbolShape box;
			box.type = SymbolShape::Type::Rect;
			box.points = { { -0.5, -0.5 }, { 0.5, 0.5 } };
			box.fill = "fill";
			box.rules.push_back(stateRule(SymbolRule::Target::Fill, { { when("on"), QString("on"), transition(0.2) } }));
			symbol.shapes.push_back(box);
			symbol.texts.push_back({ "tag", "{tag}", QPointF(0.8, 0), TextAnchor::Left, 0.0 });
			project.definition(id)->symbols["IEC"] = symbol;
		}
	}
}

class TST_symbolRender : public UnitTest::Test
{
	TEST_CLASS(TST_symbolRender)
public:
	TST_symbolRender()
		: Test("TST_symbolRender")
	{
		ADD_TEST(TST_symbolRender::bundledFont);
		ADD_TEST(TST_symbolRender::hitTestingOnSymbolBounds);
		ADD_TEST(TST_symbolRender::everyShapeTypeDraws);
		ADD_TEST(TST_symbolRender::animationValuesAreDrawn);
		ADD_TEST(TST_symbolRender::textsFollowTextVisibility);
		ADD_TEST(TST_symbolRender::textTemplates);
		ADD_TEST(TST_symbolRender::thumbnails);
		ADD_TEST(TST_symbolRender::latchAndStarDeltaSmoke);
	}

private:
	TEST_FUNCTION(bundledFont)
	{
		TEST_START;
		using namespace CircuitSimulator;
		TEST_COMPARE(Theme::fontFamily(), QString("Noto Sans"));
		const Theme& dark = Theme::get(Theme::Kind::Dark);
		TEST_ASSERT(dark.token("ink") == dark.ink && dark.token("lamp") == dark.lamp && dark.token("label") == dark.label);
		TEST_ASSERT(dark.token("on") == dark.on && dark.token("warn") == dark.warn && dark.token("fill") == dark.fill);
		TEST_ASSERT(!dark.token("").isValid() && !dark.token("chartreuse").isValid());
	}

	TEST_FUNCTION(hitTestingOnSymbolBounds)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SymbolRenderTestHelpers;

		SheetIds ids;
		const Project project = sheetProject(ids);
		const Definition& block = *project.definition(project.root);
		const Instance& plain = *block.instance(ids.plain);
		const Instance& turned = *block.instance(ids.turned);
		const Instance& mirrored = *block.instance(ids.mirrored);

		// Bounds move, turn and mirror with the instance.
		TEST_ASSERT(instanceBounds(project, plain) == QRectF(8.5, 7.8, 4.0, 4.4));
		TEST_ASSERT(instanceBounds(project, turned) == QRectF(17.8, 8.5, 4.4, 4.0));
		TEST_ASSERT(instanceBounds(project, mirrored) == QRectF(27.5, 7.8, 4.0, 4.4));
		// No symbol: the stand-in box. A missing standard falls back to IEC.
		const Instance& standIn = *block.instance(ids.standIn);
		const Instance& standards = *block.instance(ids.standards);
		TEST_ASSERT(instanceBounds(project, standIn) == standInBox(project, standIn));
		TEST_ASSERT(instanceBounds(project, standards) == QRectF(17, 17, 6, 6));
		TEST_ASSERT(instanceBounds(project, standards, "ANSI") == QRectF(19, 19, 2, 2));
		TEST_ASSERT(instanceBounds(project, plain, "ANSI") == instanceBounds(project, plain));

		// Element at a point: inside the symbol bounds, outside the old stand-in box.
		TEST_COMPARE(elementAt(project, block, ids.sheet, QPointF(12.3, 10)), ids.plain);
		TEST_COMPARE(elementAt(project, block, ids.sheet, QPointF(8.3, 10)), Id(0));
		TEST_COMPARE(elementAt(project, block, ids.sheet, QPointF(20, 12.3)), ids.turned);
		TEST_COMPARE(elementAt(project, block, ids.sheet, QPointF(20, 8.3)), Id(0));
		TEST_COMPARE(elementAt(project, block, ids.sheet, QPointF(27.8, 10)), ids.mirrored);
		TEST_COMPARE(elementAt(project, block, ids.sheet, QPointF(31.8, 10)), Id(0));
		TEST_COMPARE(elementAt(project, block, ids.sheet, QPointF(22.5, 22.5)), ids.standards);
		TEST_COMPARE(elementAt(project, block, ids.sheet, QPointF(22.5, 22.5), 0.3, "ANSI"), Id(0));

		// Elements in a rectangle: the whole bounds and the pins.
		const std::vector<Id> around = elementsIn(project, block, ids.sheet, QRectF(8, 7, 5, 6));
		TEST_ASSERT(around == std::vector<Id>{ ids.plain });
		TEST_ASSERT(elementsIn(project, block, ids.sheet, QRectF(9, 7, 3, 6)).empty());
	}

	// Dark theme, nothing animated: every shape type at its place, plain, rotated and mirrored; texts and terminal
	// designations; the stand-in box for the part without a symbol; the unknown shape is skipped.
	TEST_FUNCTION(everyShapeTypeDraws)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace RenderTestHelpers;
		using namespace SymbolRenderTestHelpers;

		SheetIds ids;
		const Project project = sheetProject(ids);
		const Theme& theme = Theme::get(Theme::Kind::Dark);
		const QImage image = SymbolRenderTestHelpers::render(project, theme);
		TEST_ASSERT(!image.isNull());

		// The plain instance at (10, 10).
		TEST_ASSERT(pixelAt(image, 10, 8.5) == theme.ink);		// lead
		TEST_ASSERT(pixelAt(image, 9.4, 10.6) == theme.fill);	// rect
		TEST_ASSERT(pixelAt(image, 11.5, 8.5) == theme.lamp);	// circle
		TEST_ASSERT(pixelAt(image, 8.5, 11.4) == theme.warn);	// closed polyline
		TEST_ASSERT(pixelAt(image, 11.5, 10.5) == theme.ink);	// line in the group
		TEST_ASSERT(pixelsNot(image, QRectF(10.6, 11.15, 0.3, 0.3), theme.bg) > 0);	// arc (dashed) at 60 deg
		TEST_ASSERT(pixelsNot(image, QRectF(9.7, 9.6, 0.6, 0.8), theme.fill) > 10);	// "M"
		TEST_ASSERT(pixelsNot(image, QRectF(12.3, 9.7, 1.3, 0.6), theme.bg) > 10);	// tag K7, right of the bounds
		TEST_ASSERT(pixelsNot(image, QRectF(9.3, 7.0, 1.4, 0.6), theme.bg) > 10);	// "24 V" above
		TEST_ASSERT(pixelsNot(image, QRectF(9.0, 8.3, 0.65, 0.5), theme.bg) > 5);	// "A1" left of the upper lead
		TEST_ASSERT(pixelsNot(image, QRectF(9.0, 11.2, 0.65, 0.5), theme.bg) > 5);	// "A2" left of the lower lead

		// Rotated by 90: the upper lead points right, the circle sits bottom right; "A1" hangs above its lead.
		TEST_ASSERT(pixelAt(image, 21.5, 10) == theme.ink);
		TEST_ASSERT(pixelAt(image, 21.5, 11.5) == theme.lamp);
		TEST_ASSERT(pixelAt(image, 18.5, 11.5) == theme.bg);
		TEST_ASSERT(pixelsNot(image, QRectF(21.2, 9.25, 0.6, 0.45), theme.bg) > 5);
		// Mirrored: the circle sits top left.
		TEST_ASSERT(pixelAt(image, 28.5, 8.5) == theme.lamp);
		TEST_ASSERT(pixelAt(image, 31.5, 8.5) == theme.bg);

		// No symbol: the stand-in box of renderer v0.
		TEST_ASSERT(pixelAt(image, 10.3, 20.3) == theme.fill);
	}

	// With animation values: the rect fills with `on`, the group turns by 90 around its pivot. A frame without an
	// AnimationState draws its settled state.
	TEST_FUNCTION(animationValuesAreDrawn)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace RenderTestHelpers;
		using namespace SymbolRenderTestHelpers;
		using namespace AnimationTestHelpers;

		SheetIds ids;
		const Project project = sheetProject(ids);
		const Theme& theme = Theme::get(Theme::Kind::Dark);
		AnimationState state;
		TestSignals in;
		in.values["on"] = true;
		in.values["closed"] = true;
		state.update({}, ids.plain, everyShape(), in.lookup(), 0.0);
		TEST_COMPARE(token(state, kFillRule, ids.plain), QString("on"));

		const QImage image = SymbolRenderTestHelpers::render(project, theme, &state);
		TEST_ASSERT(pixelAt(image, 9.4, 10.6) == theme.on);
		TEST_ASSERT(pixelAt(image, 11.5, 10.5) == theme.bg);
		TEST_ASSERT(pixelAt(image, 9.5, 11.72) == theme.ink);
		// The other instances have no values: drawn state.
		TEST_ASSERT(pixelAt(image, 19.4, 10.6) == theme.fill);
	}

	// Texts switched off (the sheet view below its text zoom, T-032): no symbol text field, no tag, no terminal
	// designation is drawn, the symbols are (T-059); switched on, all of them are. The grid is off so the text areas
	// hold nothing else.
	TEST_FUNCTION(textsFollowTextVisibility)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace RenderTestHelpers;
		using namespace SymbolRenderTestHelpers;

		SheetIds ids;
		const Project project = sheetProject(ids);
		const Theme& theme = Theme::get(Theme::Kind::Dark);
		const Definition& block = *project.definition(project.root);
		const auto renderTexts = [&](bool texts)
		{
			QImage image(40 * kPixelsPerGrid, 25 * kPixelsPerGrid, QImage::Format_ARGB32_Premultiplied);
			image.fill(Qt::transparent);
			SheetRenderer renderer(project, block, ids.sheet, theme);
			renderer.setGridVisible(false);
			renderer.setTextsVisible(texts);
			QPainter painter(&image);
			painter.scale(kPixelsPerGrid, kPixelsPerGrid);
			renderer.paint(painter, QRectF(0, 0, 40, 25));
			painter.end();
			return image;
		};
		const std::vector<QRectF> textAreas = {
			QRectF(12.3, 9.7, 1.3, 0.6),	// tag K7 (text field) of the plain instance
			QRectF(9.3, 7.0, 1.4, 0.6),		// its "24 V"
			QRectF(9.0, 8.3, 0.65, 0.5),	// its terminal designation "A1"
			QRectF(9.0, 11.2, 0.65, 0.5),	// and "A2"
			QRectF(21.2, 9.25, 0.6, 0.45)	// "A1" of the rotated instance
		};

		const QImage shown = renderTexts(true);
		const QImage hidden = renderTexts(false);
		for (const QRectF& area : textAreas)
		{
			TEST_ASSERT(pixelsNot(shown, area, theme.bg) > 5);
			TEST_COMPARE(pixelsNot(hidden, area, theme.bg), 0);
		}
		TEST_ASSERT(pixelAt(hidden, 10, 8.5) == theme.ink);		// the symbols are still drawn: lead
		TEST_ASSERT(pixelAt(hidden, 11.5, 8.5) == theme.lamp);	// circle
		TEST_ASSERT(pixelAt(hidden, 21.5, 10) == theme.ink);	// lead of the rotated instance
	}

	TEST_FUNCTION(textTemplates)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SymbolRenderTestHelpers;

		SheetIds ids;
		const Project project = sheetProject(ids);
		const Definition& block = *project.definition(project.root);
		const Instance& plain = *block.instance(ids.plain);
		const Instance& turned = *block.instance(ids.turned);
		TEST_COMPARE(instanceText(project, block, plain, "{tag}"), QString("-K7"));	// the designation (T-111): prefix sign on
		TEST_COMPARE(instanceText(project, block, plain, "{ratedVoltage} V"), QString("24 V"));
		TEST_COMPARE(instanceText(project, block, turned, "{ratedVoltage} V"), QString("230 V"));
		TEST_COMPARE(instanceText(project, block, plain, "{preset} s"), QString("0.5 s"));
		TEST_COMPARE(instanceText(project, block, turned, "{tag}"), QString(""));
		TEST_COMPARE(instanceText(project, block, plain, "x{unknown}y"), QString("xy"));
		TEST_COMPARE(instanceText(project, block, plain, "{tag} {tag"), QString("-K7 {tag"));
	}

	TEST_FUNCTION(thumbnails)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SymbolRenderTestHelpers;

		SheetIds ids;
		const Project project = sheetProject(ids);
		const Theme& light = Theme::get(Theme::Kind::Light);
		const QImage symbol = renderThumbnail(*project.definition(kShapesPart), QSize(64, 48));
		TEST_ASSERT(symbol.size() == QSize(64, 48));
		int opaque = 0;
		for (int x = 0; x < symbol.width(); ++x)
			for (int y = 0; y < symbol.height(); ++y)
				opaque += symbol.pixelColor(x, y).alpha() == 255 ? 1 : 0;
		TEST_ASSERT(opaque > 200);
		TEST_ASSERT(symbol.pixelColor(0, 0).alpha() == 0 && symbol.pixelColor(63, 47).alpha() == 0);

		// No symbol: the stand-in box, filled, in the middle.
		const QImage standIn = renderThumbnail(*project.definition(kPlainPart), QSize(32, 32), light);
		TEST_ASSERT(standIn.pixelColor(16, 16) == light.fill);
		TEST_ASSERT(standIn.pixelColor(0, 0).alpha() == 0);
		TEST_ASSERT(renderThumbnail(*project.definition(kPlainPart), QSize(0, 0)).isNull());
	}

	// latch and stardelta as shipped (no symbols yet) and with a generated symbol on every part, in every theme,
	// edit mode and simulating. With symbols: K1's box fills with `on` once latched and its leads take the net colour.
	TEST_FUNCTION(latchAndStarDeltaSmoke)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;
		using namespace RenderTestHelpers;
		using namespace SymbolRenderTestHelpers;

		for (const QString& path : { kLatchPath, kStarDeltaPath })
			for (bool symbols : { false, true })
			{
				Project project = loadOrEmpty(path);
				TEST_ASSERT(project.definition(project.root) != nullptr);
				if (symbols)
					giveEveryPartASymbol(project);
				Simulation simulation(compiled(project));
				simulation.advance(0.100);
				for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
				{
					const Theme& theme = Theme::get(kind);
					for (const Frame* frame : { static_cast<const Frame*>(nullptr), simulation.frame().get() })
					{
						const QImage image = SymbolRenderTestHelpers::render(project, theme, nullptr, frame);
						TEST_ASSERT(!image.isNull());
						TEST_ASSERT(pixelsNot(image, QRectF(0, 0, 40, 25), theme.bg) > 1000);
					}
				}
			}

		Project latch = loadOrEmpty(kLatchPath);
		giveEveryPartASymbol(latch);
		Simulation simulation(compiled(latch));
		simulation.advance(0.050);
		const Theme& theme = Theme::get(Theme::Kind::Dark);
		QImage image = SymbolRenderTestHelpers::render(latch, theme, nullptr, simulation.frame().get());
		TEST_ASSERT(pixelAt(image, 8.3, 17.3) == theme.fill);
		TEST_ASSERT(pixelAt(image, 8, 18.7) == theme.m);	// lower lead of K1

		press(simulation, latch, "S2.closed", 0.050);
		simulation.advance(0.100);
		TEST_ASSERT(flag(simulation, latch, "K1.on"));
		image = SymbolRenderTestHelpers::render(latch, theme, nullptr, simulation.frame().get());
		TEST_ASSERT(pixelAt(image, 8.3, 17.3) == theme.on);	// settled: no fade without an AnimationState
		TEST_ASSERT(pixelAt(image, 8, 15.3) == theme.plus);	// upper lead of K1
		image = SymbolRenderTestHelpers::render(latch, theme);
		TEST_ASSERT(pixelAt(image, 8.3, 17.3) == theme.fill);	// edit mode: no rules
		TEST_ASSERT(pixelAt(image, 8, 15.3) == theme.ink);
	}
};

TEST_INSTANTIATE(TST_symbolRender);
