// @file TST_pageRender.h
// @brief Tests of layer 2 of the sheet renderer (T-104): paper on the desk, grid only in the drawing area, frame, zone ticks
// and labels, title block in all three themes (pixel probes); texts follow setTextsVisible; the title block follows
// edits of the project properties and the sheet; SVG export holds the title and, on a document page, "Page n of N" (T-166); a `none` sheet, and a sheet
// with page mode off, are drawn exactly as before (byte-identical images and SVG).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"
#include <QImage>
#include <QPainter>

namespace PageRenderTestHelpers
{
	using namespace CircuitSimulator;

	constexpr double kPixelsPerGrid = 20;

	// Root block "Pump station" with three sheets; sheet 2 "Control" is A3 landscape (168 x 118.8 grid at 2.5 mm:
	// frame 4..164 x 4..114.8 (T-218: 10 mm on every side), ISO title block 92..164 x 98.8..114.8).
	struct Fixture
	{
		Project project;
		Id control = 0;
		Id first = 0;

		Fixture()
		{
			Definition root(Definition::Kind::Block);
			root.name = { { "en", "Pump station" } };
			first = root.addSheet("Power");
			control = root.addSheet("Control");
			root.addSheet("Lamps");
			root.sheet(control)->format = "A3-landscape";
			project.root = root.id();
			project.addDefinition(root);
			project.properties.title = "Star-delta starter";
			project.properties.drawingNumber = "D-0815";
		}

		const Definition& root() const { return *project.definition(project.root); }
	};

	// `area` (grid units) of `sheet` at kPixelsPerGrid in `kind`; texts optional.
	inline QImage render(const Project& project, Id sheet, Theme::Kind kind, const QRectF& area, bool texts = true, bool pageMode = true)
	{
		const Definition& block = *project.definition(project.root);
		QImage image((area.size() * kPixelsPerGrid).toSize(), QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		SheetRenderer renderer(project, block, sheet, Theme::get(kind));
		renderer.setTextsVisible(texts);
		renderer.setPageMode(pageMode);
		QPainter painter(&image);
		painter.scale(kPixelsPerGrid, kPixelsPerGrid);
		painter.translate(-area.topLeft());
		renderer.paint(painter, area);
		painter.end();
		return image;
	}

	// The colour at grid point `p` of an image of `area`.
	inline QColor pixelAt(const QImage& image, const QRectF& area, const QPointF& p)
	{
		const QPointF at = (p - area.topLeft()) * kPixelsPerGrid;
		return image.pixelColor(int(at.x()), int(at.y()));
	}

	// Pixels inside `rect` (grid units) of an image of `area` that differ from `colour`.
	inline int pixelsOtherThan(const QImage& image, const QRectF& area, const QRectF& rect, const QColor& colour)
	{
		const QRect pixels = QRectF((rect.topLeft() - area.topLeft()) * kPixelsPerGrid, rect.size() * kPixelsPerGrid).toRect().intersected(image.rect());
		int count = 0;
		for (int y = pixels.top(); y <= pixels.bottom(); ++y)
			for (int x = pixels.left(); x <= pixels.right(); ++x)
				if (image.pixelColor(x, y) != colour)
					++count;
		return count;
	}
}

class TST_pageRender : public UnitTest::Test
{
	TEST_CLASS(TST_pageRender)
public:
	TST_pageRender()
		: Test("TST_pageRender")
	{
		ADD_TEST(TST_pageRender::threeThemes);
		ADD_TEST(TST_pageRender::textsFollowTheSwitch);
		ADD_TEST(TST_pageRender::titleBlockFollowsEdits);
		ADD_TEST(TST_pageRender::svgHoldsTitleAndSheetNumber);
		ADD_TEST(TST_pageRender::noneSheetUnchanged);
	}

private:
	// Smoke test in dark, light and print: desk around the paper, paper, grid only inside the frame (dark, light; T-218:
	// none in the margin), the frame line, a zone tick, the title block outline, the title's text and no grid dots behind
	// the title block.
	TEST_FUNCTION(threeThemes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageRenderTestHelpers;

		const Fixture f;
		const SheetLayout layout = sheetLayout(f.project, f.project.root, f.control);
		TEST_ASSERT(layout.hasPaper());
		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
		{
			const Theme& theme = Theme::get(kind);
			const std::string name = kind == Theme::Kind::Dark ? "dark" : kind == Theme::Kind::Light ? "light" : "print";
			TEST_ASSERT_M(theme.desk.isValid(), name);

			// The top-left corner: desk left of and above the paper, paper inside, a major grid dot at (10, 15).
			const QRectF corner(-10, -10, 30, 30);
			const QImage top = render(f.project, f.control, kind, corner);
			TEST_ASSERT_M(pixelAt(top, corner, QPointF(-5, -5)) == theme.desk, name);	// a major grid point, but on the desk
			TEST_ASSERT_M(pixelAt(top, corner, QPointF(-0.5, 12.3)) == theme.desk, name);
			TEST_ASSERT_M(pixelAt(top, corner, QPointF(2.3, 12.3)) == theme.bg, name);
			TEST_ASSERT_M(pixelAt(top, corner, QPointF(15, 15)) == (theme.showGrid ? theme.grid : theme.bg), name);
			// No grid dot in the margin between the paper edge and the frame (the dot at (2, 15) before T-218).
			TEST_ASSERT_M(pixelsOtherThan(top, corner, QRectF(1.5, 14.5, 1, 1), theme.bg) == 0, name);
			// The frame: its left line at x = 4 (0.5 mm = 0.2 grid wide; x = 8 before T-218), its top line at y = 4.
			TEST_ASSERT_M(pixelAt(top, corner, QPointF(4, 12.3)) == theme.ink, name);
			TEST_ASSERT_M(pixelAt(top, corner, QPointF(12.3, 4)) == theme.ink, name);
			// The first zone tick above the frame at the border of columns 1 and 2 (x = 4 + 16), 0.25 mm wide.
			const QRectF tickArea(15, 0, 10, 10);
			const QImage tick = render(f.project, f.control, kind, tickArea);
			TEST_ASSERT_M(pixelsOtherThan(tick, tickArea, QRectF(19.9, 2.5, 0.2, 1), theme.bg) > 0, name);
			TEST_ASSERT_M(pixelsOtherThan(tick, tickArea, QRectF(17.3, 2.5, 0.4, 1), theme.bg) == 0, name);

			// The title block: outline on its top edge, the paper colour behind it where a major grid dot would be
			// (100, 105 lies in the empty customer cell), and the title's text in the title cell (112..144 x 98.8..106.8).
			const QRectF block(88, 95, 80, 24);
			const QImage title = render(f.project, f.control, kind, block);
			TEST_ASSERT_M(pixelAt(title, block, QPointF(100.3, layout.titleBlock.top())) == theme.ink, name);
			TEST_ASSERT_M(pixelAt(title, block, QPointF(100, 105)) == theme.bg, name);
			TEST_ASSERT_M(pixelsOtherThan(title, block, QRectF(112.3, 102, 31, 4.5), theme.bg) > 100, name);
		}
	}

	// Without texts (the view below its text zoom), the lines stay and the zone labels and title block texts go. Print
	// theme: no grid dots in the probed areas.
	TEST_FUNCTION(textsFollowTheSwitch)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageRenderTestHelpers;

		const Fixture f;
		const Theme& theme = Theme::get(Theme::Kind::Print);
		const QRectF area(0, 0, 168, 118.8);
		const QImage with = render(f.project, f.control, Theme::Kind::Print, area);
		const QImage without = render(f.project, f.control, Theme::Kind::Print, area, false);
		// The label "1" in the top margin (column 1: 4..20, centre 2 grid above the frame) and the title cell.
		const QRectF label(11, 1, 2, 2);
		const QRectF title(112.3, 102, 31, 4.5);
		TEST_ASSERT(pixelsOtherThan(with, area, label, theme.bg) > 0);
		TEST_COMPARE(pixelsOtherThan(without, area, label, theme.bg), 0);
		TEST_ASSERT(pixelsOtherThan(with, area, title, theme.bg) > 100);
		TEST_COMPARE(pixelsOtherThan(without, area, title, theme.bg), 0);
		TEST_ASSERT(pixelAt(without, area, QPointF(4, 50.3)) == theme.ink);
	}

	// The cached title block texts follow the project properties (no stamp), a sheet rename (the block's stamp) and the
	// block's name.
	TEST_FUNCTION(titleBlockFollowsEdits)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageRenderTestHelpers;

		Fixture f;
		const QRectF paper = sheetLayout(f.project, f.project.root, f.control).paper;
		const auto svg = [&]() { return QString::fromUtf8(renderSheetSvg(f.project, f.root(), f.control, paper, 4, true)); };
		QString text = svg();
		TEST_ASSERT(text.contains("Star-delta starter") && text.contains("Control") && text.contains("Pump station"));
		TEST_ASSERT(svg() == text);	// from the cache, the same

		f.project.properties.title = "Conveyor";
		text = svg();
		TEST_ASSERT(text.contains("Conveyor") && !text.contains("Star-delta starter"));

		f.project.definition(f.project.root)->sheet(f.control)->name = "Interlocks";
		text = svg();
		TEST_ASSERT(text.contains("Interlocks") && !text.contains("Control"));

		f.project.definition(f.project.root)->name = { { "en", "Mixer" } };
		text = svg();
		TEST_ASSERT(text.contains("Mixer") && !text.contains("Pump station"));

		// A title wider than its cell is cut with an ellipsis, not drawn across the next cell.
		f.project.properties.title = QString(200, QLatin1Char('W'));
		text = svg();
		TEST_ASSERT(!text.contains(f.project.properties.title) && text.contains(QChar(0x2026)));
	}

	// SVG export of the paper (page mode on) holds the project title; without page mode it does not. The title block's
	// Page cell (T-166) shows the page in the document: empty without one (no "2 / 3" of the block's sheets any more);
	// on the document page 2 of 3 (renderPageSvg) "Page 2 of 3", there and in the footer.
	TEST_FUNCTION(svgHoldsTitleAndSheetNumber)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageRenderTestHelpers;

		const Fixture f;
		const SheetLayout layout = sheetLayout(f.project, f.project.root, f.control);
		const QString page = QString::fromUtf8(renderSheetSvg(f.project, f.root(), f.control, layout.paper, 4, true));
		TEST_ASSERT(page.contains("Star-delta starter"));
		TEST_ASSERT(!page.contains("2 / 3") && !page.contains(">Page "));
		TEST_ASSERT(page.contains("D-0815"));
		const QString plain = QString::fromUtf8(renderSheetSvg(f.project, f.root(), f.control, layout.paper, 4));
		TEST_ASSERT(!plain.contains("Star-delta starter") && !plain.contains("2 / 3"));
		const QString inDocument = QString::fromUtf8(renderPageSvg(f.project, sheetPage(f.project, f.project.root, f.control), "Doc", 2, 3, "en"));
		TEST_COMPARE(int(inDocument.count(">Page 2 of 3<")), 2);	// title block and footer
		const QString unnumbered = QString::fromUtf8(renderPageSvg(f.project, sheetPage(f.project, f.project.root, f.control), "Doc", 0, 0, "en"));
		TEST_ASSERT(unnumbered.contains("Star-delta starter") && !unnumbered.contains(">Page "));

		// The PNG path draws the page too: the frame line in the print theme's ink.
		const QImage image = renderSheetImage(f.project, f.root(), f.control, layout.paper, kPixelsPerGrid, true);
		TEST_ASSERT(pixelAt(image, layout.paper, QPointF(4, 50.3)) == Theme::get(Theme::Kind::Print).ink);
	}

	// A `none` sheet is drawn byte-identically with and without page mode, as image and as SVG; a sheet with a format
	// drawn with page mode off is identical to the same sheet as `none` (the drawing before T-104).
	TEST_FUNCTION(noneSheetUnchanged)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace PageRenderTestHelpers;

		Project latch = loadOrEmpty(kLatchPath);
		const Definition* block = latch.definition(latch.root);
		TEST_ASSERT(block && !block->sheets().empty());
		if (!block || block->sheets().empty())
			return;
		const Id sheet = block->sheets().front().id();
		TEST_COMPARE(block->sheets().front().format, QString("none"));
		const QRectF area(-5, -5, 60, 40);
		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
			TEST_ASSERT(render(latch, sheet, kind, area, true, true) == render(latch, sheet, kind, area, true, false));
		TEST_ASSERT(renderSheetSvg(latch, *block, sheet, area, 10, true) == renderSheetSvg(latch, *block, sheet, area, 10, false));
		TEST_ASSERT(renderSheetImage(latch, *block, sheet, area, 10, true) == renderSheetImage(latch, *block, sheet, area, 10, false));

		// The same content on A3: page mode off draws it as the `none` sheet did. The cross-references are hidden
		// (instance text `xref`, T-111): their columns follow the format, 16-grid zones on `none`, the frame's on A3.
		for (const Instance& instance : block->sheets().front().instances())
			latch.definition(latch.root)->instance(instance.id())->texts[QStringLiteral("xref")].hidden = true;
		const QImage none = render(latch, sheet, Theme::Kind::Dark, area);
		latch.definition(latch.root)->sheet(sheet)->format = "A3-landscape";
		TEST_ASSERT(render(latch, sheet, Theme::Kind::Dark, area, true, false) == none);
		TEST_ASSERT(render(latch, sheet, Theme::Kind::Dark, area) != none);
	}
};

TEST_INSTANTIATE(TST_pageRender);
