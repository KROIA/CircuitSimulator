// @file TST_blockRender.h
// @brief Tests of the block symbol drawn from its appearance (T-067): hit testing and nearest pin on a rotated block,
// smoke renders in every theme (body fill, leads, image), a simulating frame with flow dots, thumbnails with pins,
// deterministic output, port parts showing their pin name, and the wider selection backdrop of a block (T-160).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockInterface.h"
#include "tests/TST_render.h"
#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <algorithm>

namespace BlockRenderTestHelpers
{
	using namespace CircuitSimulator;

	// The root sheet's grid rect (0, 0)-(30, 25) at 20 px per grid, `selection` selected.
	inline QImage renderRoot(const Project& project, const Theme& theme, const Frame* frame = nullptr, const std::vector<Id>& selection = {})
	{
		const Definition& root = *project.definition(project.root);
		QImage image(30 * RenderTestHelpers::kPixelsPerGrid, 25 * RenderTestHelpers::kPixelsPerGrid, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		SheetRenderer renderer(project, root, root.sheets().front().id(), theme);
		renderer.setFrame(frame);
		renderer.setFlowVisible(frame != nullptr);
		renderer.setSelection(selection);
		QPainter painter(&image);
		painter.scale(RenderTestHelpers::kPixelsPerGrid, RenderTestHelpers::kPixelsPerGrid);
		renderer.paint(painter, QRectF(0, 0, 30, 25));
		painter.end();
		return image;
	}

	// Pixels of `image` other than `colour` within the grid rect `area`.
	inline int pixelsOtherThan(const QImage& image, const QRectF& area, const QColor& colour)
	{
		const int ppg = RenderTestHelpers::kPixelsPerGrid;
		int count = 0;
		for (int x = int(area.left() * ppg); x < int(area.right() * ppg); ++x)
			for (int y = int(area.top() * ppg); y < int(area.bottom() * ppg); ++y)
				count += image.pixelColor(x, y) != colour ? 1 : 0;
		return count;
	}

	inline int opaquePixels(const QImage& image)
	{
		int count = 0;
		for (int x = 0; x < image.width(); ++x)
			for (int y = 0; y < image.height(); ++y)
				count += image.pixelColor(x, y).alpha() == 255 ? 1 : 0;
		return count;
	}

	// A solid 8 x 8 PNG in `colour`.
	inline QByteArray png(const QColor& colour)
	{
		QImage image(8, 8, QImage::Format_ARGB32);
		image.fill(colour);
		QByteArray data;
		QBuffer buffer(&data);
		buffer.open(QIODevice::WriteOnly);
		image.save(&buffer, "PNG");
		return data;
	}

	// An SVG square in `colour`.
	inline QByteArray svg(const char* colour)
	{
		return QByteArray("<svg xmlns='http://www.w3.org/2000/svg' width='10' height='10'><rect width='10' height='10' fill='") + colour
			+ "'/></svg>";
	}

	inline void setImage(Project& project, const QUuid& block, const QString& type, const QByteArray& data)
	{
		Definition& definition = *project.definition(block);
		definition.resources = { { QStringLiteral("picture"), type, data, {} } };
		definition.appearance.image = QStringLiteral("picture");
	}

	inline bool closeTo(const QColor& a, const QColor& b)
	{
		return std::abs(a.red() - b.red()) <= 8 && std::abs(a.green() - b.green()) <= 8 && std::abs(a.blue() - b.blue()) <= 8;
	}
}

class TST_blockRender : public UnitTest::Test
{
	TEST_CLASS(TST_blockRender)
public:
	TST_blockRender()
		: Test("TST_blockRender")
	{
		ADD_TEST(TST_blockRender::hitTestRotatedBlock);
		ADD_TEST(TST_blockRender::smokeInEveryTheme);
		ADD_TEST(TST_blockRender::imageDecodedAndDrawn);
		ADD_TEST(TST_blockRender::simulatingFrame);
		ADD_TEST(TST_blockRender::thumbnailShowsPins);
		ADD_TEST(TST_blockRender::deterministic);
		ADD_TEST(TST_blockRender::portShowsPinName);
		ADD_TEST(TST_blockRender::selectionBackdrop);
	}

private:
	// The 6 x 4 block at (10, 10) turned by 90: body x 6..10, y 10..16; START (-1, 2) at (8, 9), LAMP (7, 2) at (8, 17).
	TEST_FUNCTION(hitTestRotatedBlock)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;

		BlockFixture f = blockFixture();
		Definition& root = *f.project.definition(f.project.root);
		root.instance(f.placed)->rotation = 90;
		const Instance& placed = *root.instance(f.placed);

		TEST_ASSERT(standInBox(f.project, placed) == QRectF(6, 10, 4, 6));
		TEST_ASSERT(instanceBounds(f.project, placed) == QRectF(6, 10, 4, 6));
		TEST_COMPARE(elementAt(f.project, root, f.rootSheet, QPointF(8, 13)), f.placed);
		TEST_COMPARE(elementAt(f.project, root, f.rootSheet, QPointF(6.2, 15.8)), f.placed);
		TEST_COMPARE(elementAt(f.project, root, f.rootSheet, QPointF(11, 13)), Id(0));
		TEST_COMPARE(elementAt(f.project, root, f.rootSheet, QPointF(8, 9.5)), Id(0));	// on the lead, outside the body
		TEST_COMPARE(elementAt(f.project, root, f.rootSheet, QPointF(12, 11)), Id(0));	// where the unturned body would be

		const std::optional<PinHit> start = nearestPin(f.project, root, f.rootSheet, QPointF(8.3, 9.2));
		TEST_ASSERT(start && start->pin == (PinRef{ f.placed, f.portIn }) && start->position == QPoint(8, 9));
		const std::optional<PinHit> lamp = nearestPin(f.project, root, f.rootSheet, QPointF(7.7, 16.6));
		TEST_ASSERT(lamp && lamp->pin == (PinRef{ f.placed, f.portOut }) && lamp->position == QPoint(8, 17));
		TEST_ASSERT(!nearestPin(f.project, root, f.rootSheet, QPointF(8, 13)));

		// Body and pins inside: selected by a rectangle; the body alone is not enough.
		const std::vector<Id> all = elementsIn(f.project, root, f.rootSheet, QRectF(5, 8, 6, 10));
		TEST_ASSERT(all == std::vector<Id>{ f.placed });
		TEST_ASSERT(elementsIn(f.project, root, f.rootSheet, QRectF(5.5, 9.5, 5, 7)).empty());

		// Mirrored and turned by 180: x flipped, then turned; the body is the same rect around the origin.
		root.instance(f.placed)->rotation = 180;
		root.instance(f.placed)->mirrored = true;
		TEST_ASSERT(instanceBounds(f.project, *root.instance(f.placed)) == QRectF(10, 6, 6, 4));
	}

	// The block drawn in every theme: body filled, a lead left of it, title and names inked; not blank.
	TEST_FUNCTION(smokeInEveryTheme)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace BlockRenderTestHelpers;

		const BlockFixture f = blockFixture();
		for (const Theme::Kind kind : { Theme::Kind::Light, Theme::Kind::Dark, Theme::Kind::Print })
		{
			const Theme& theme = Theme::get(kind);
			const QImage image = renderRoot(f.project, theme);
			TEST_ASSERT(!image.isNull());
			// Inside the body, clear of the texts: the fill.
			TEST_ASSERT(RenderTestHelpers::pixelAt(image, 10.2, 13.7) == theme.fill);
			TEST_ASSERT(RenderTestHelpers::pixelAt(image, 15.8, 10.2) == theme.fill);
			// Outside: paper.
			TEST_ASSERT(RenderTestHelpers::pixelAt(image, 20.5, 20.5) == theme.bg);
			// The leads from the pins (9, 12) and (17, 12) to the body.
			TEST_ASSERT(pixelsOtherThan(image, QRectF(9.1, 11.8, 0.8, 0.4), theme.bg) > 10);
			TEST_ASSERT(pixelsOtherThan(image, QRectF(16.1, 11.8, 0.8, 0.4), theme.bg) > 10);
			// The title "Light" above the middle row, clear of the names START and LAMP inside the edges there (I-030).
			TEST_ASSERT(pixelsOtherThan(image, QRectF(12, 11.1, 2, 0.5), theme.fill) > 10);
			TEST_ASSERT(pixelsOtherThan(image, QRectF(12, 11.85, 2, 0.4), theme.fill) == 0);
			TEST_ASSERT(pixelsOtherThan(image, QRectF(10.2, 11.7, 1.2, 0.6), theme.fill) > 5);
			TEST_ASSERT(pixelsOtherThan(image, QRectF(14.6, 11.7, 1.2, 0.6), theme.fill) > 5);
		}
	}

	// PNG and SVG images are decoded and drawn in the body below the title; data that does not decode draws nothing.
	TEST_FUNCTION(imageDecodedAndDrawn)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace BlockRenderTestHelpers;

		const Theme& theme = Theme::get(Theme::Kind::Light);
		BlockFixture f = blockFixture();
		// Body (10, 10)-(16, 14); image area x 10.5..15.5, y 11..13.5, fitted square 2.5 around (13, 12.25).
		setImage(f.project, f.block, QStringLiteral("image/png"), png(QColor(255, 0, 0)));
		const QImage withPng = renderRoot(f.project, theme);
		TEST_ASSERT(closeTo(RenderTestHelpers::pixelAt(withPng, 13, 12.6), QColor(255, 0, 0)));
		TEST_ASSERT(RenderTestHelpers::pixelAt(withPng, 10.2, 13.7) == theme.fill);

		setImage(f.project, f.block, QStringLiteral("image/svg+xml"), svg("#0000ff"));
		const QImage withSvg = renderRoot(f.project, theme);
		TEST_ASSERT(closeTo(RenderTestHelpers::pixelAt(withSvg, 13, 12.6), QColor(0, 0, 255)));

		setImage(f.project, f.block, QStringLiteral("image/png"), QByteArray("not an image"));
		const QImage broken = renderRoot(f.project, theme);
		TEST_ASSERT(RenderTestHelpers::pixelAt(broken, 13, 12.6) == theme.fill);
	}

	// Simulating: the frame colours the block's leads and flow dots are on; nothing crashes and the picture differs
	// from edit mode.
	TEST_FUNCTION(simulatingFrame)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace BlockRenderTestHelpers;

		BlockFixture f = blockFixture();
		wireLampToBlock(f);
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT(result.model != nullptr);
		if (!result.model)
			return;
		Simulation simulation(result.model);
		simulation.advance(0.01);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		TEST_ASSERT(frame != nullptr);
		const Theme& theme = Theme::get(Theme::Kind::Dark);
		const QImage edit = renderRoot(f.project, theme);
		const QImage live = renderRoot(f.project, theme, frame.get());
		TEST_ASSERT(!live.isNull() && live != edit);
		TEST_ASSERT(RenderTestHelpers::pixelAt(live, 10.2, 13.7) == theme.fill);
	}

	// A block's thumbnail: its body with title and, given the project the ports come from, its pins.
	TEST_FUNCTION(thumbnailShowsPins)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace BlockRenderTestHelpers;

		const BlockFixture f = blockFixture();
		const Definition& block = *f.project.definition(f.block);
		const Theme& light = Theme::get(Theme::Kind::Light);
		const QImage thumbnail = renderThumbnail(block, QSize(64, 48), light, QStringLiteral("IEC"), &f.project);
		TEST_ASSERT(thumbnail.size() == QSize(64, 48));
		TEST_ASSERT(opaquePixels(thumbnail) > 300);
		TEST_ASSERT(thumbnail.pixelColor(32, 40).alpha() == 0 || thumbnail.pixelColor(32, 40) == light.fill);
		// Area (-1, 0)-(7, 4) plus margin: the leads reach the left and right edges at y = 2 (row 24 of 48).
		bool leftLead = false;
		bool rightLead = false;
		for (int y = 20; y < 28; ++y)
		{
			leftLead = leftLead || thumbnail.pixelColor(2, y).alpha() > 0;
			rightLead = rightLead || thumbnail.pixelColor(61, y).alpha() > 0;
		}
		TEST_ASSERT(leftLead && rightLead);

		// Without the source the ports are unknown: no pins, a different picture, still the body.
		const QImage alone = renderThumbnail(block, QSize(64, 48), light);
		TEST_ASSERT(opaquePixels(alone) > 300 && alone != thumbnail);
	}

	// The same project renders the same pixels twice (sheet and thumbnail).
	TEST_FUNCTION(deterministic)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace BlockRenderTestHelpers;

		BlockFixture f = blockFixture();
		f.project.definition(f.project.root)->instance(f.placed)->rotation = 270;
		setImage(f.project, f.block, QStringLiteral("image/svg+xml"), svg("#00ff00"));
		const Theme& theme = Theme::get(Theme::Kind::Print);
		TEST_ASSERT(renderRoot(f.project, theme) == renderRoot(f.project, theme));
		const Definition& block = *f.project.definition(f.block);
		TEST_ASSERT(renderThumbnail(block, QSize(48, 48), theme, "IEC", &f.project) == renderThumbnail(block, QSize(48, 48), theme, "IEC", &f.project));
	}

	// T-160: a selected block gets its backdrop 8 px (at 20 px per grid) left and right of its box, twice a label's
	// margin, so the band round the filled body reads clearly; past that, and without the selection, paper.
	TEST_FUNCTION(selectionBackdrop)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace BlockRenderTestHelpers;

		const BlockFixture f = blockFixture();
		const Theme& theme = Theme::get(Theme::Kind::Light);
		const Instance* placed = f.project.definition(f.project.root)->instance(f.placed);
		TEST_ASSERT(placed != nullptr);
		if (!placed)
			return;
		const QRectF box = instanceBounds(f.project, *placed);
		const QImage plain = renderRoot(f.project, theme);
		const QImage selected = renderRoot(f.project, theme, nullptr, { f.placed });
		const double pixel = 1.0 / RenderTestHelpers::kPixelsPerGrid;
		for (const double y : { box.top() + box.height() / 4, box.bottom() - box.height() / 4 })
		{
			// 6 px out: beyond the old 4 px margin, inside the new band.
			for (const QPointF& at : { QPointF(box.right() + 6 * pixel, y), QPointF(box.left() - 6.5 * pixel, y) })
			{
				TEST_ASSERT(RenderTestHelpers::pixelAt(plain, at) == theme.bg);
				TEST_ASSERT(RenderTestHelpers::pixelAt(selected, at) != theme.bg);
			}
			TEST_ASSERT(RenderTestHelpers::pixelAt(selected, box.right() + 10 * pixel, y) == theme.bg);
			TEST_ASSERT(RenderTestHelpers::pixelAt(selected, box.left() - 10.5 * pixel, y) == theme.bg);
		}
	}

	// A port's "{name}" text is the name of the block pin it makes: its own name, else the default IN1 / IO1.
	TEST_FUNCTION(portShowsPinName)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;

		BlockFixture f = blockFixture();
		Definition& block = *f.project.definition(f.block);
		const Id inner = block.sheets().front().id();
		const Id unnamed = block.addInstance(inner, port("port_bidir", 6, 8));
		TEST_COMPARE(instanceText(f.project, block, *block.instance(f.portIn), "{name}"), QString("START"));
		TEST_COMPARE(instanceText(f.project, block, *block.instance(unnamed), "{name}"), QString("IO1"));
		// The port parts' symbols carry the name field; the inner sheet renders.
		const Definition* part = f.project.definition(LibraryTestHelpers::stableId("port_in"));
		const Symbol* symbol = part ? symbolOf(*part) : nullptr;
		TEST_ASSERT(symbol && std::any_of(symbol->texts.begin(), symbol->texts.end(),
										  [](const SymbolText& text) { return text.text.contains(QLatin1String("{name}")); }));
		QImage image(400, 300, QImage::Format_ARGB32_Premultiplied);
		QPainter painter(&image);
		painter.scale(20, 20);
		SheetRenderer(f.project, block, inner, Theme::get(Theme::Kind::Light)).paint(painter, QRectF(0, 0, 20, 15));
		painter.end();
		TEST_ASSERT(BlockRenderTestHelpers::pixelsOtherThan(image, QRectF(0, 0, 20, 15), Theme::get(Theme::Kind::Light).bg) > 50);
	}
};

TEST_INSTANTIATE(TST_blockRender);
