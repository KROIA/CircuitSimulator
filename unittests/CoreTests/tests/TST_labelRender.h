// @file TST_labelRender.h
// @brief Tests of labels and sheet graphics in the renderer and hit testing (T-109): elementAt, elementsIn and
// contentBounds cover labels and graphics; labels per kind, a rect graphic and a missing image are drawn in all three
// themes and the label texts follow setTextsVisible; an image resource is decoded once per content; a label on a wire
// end, a corner or inside a segment draws a junction dot, a lone wire end and a label of an unknown kind do not. A page
// reference (I-017) draws an arrow tip into its flag and no dot on a wire end, a dot at a corner or a T; its name is in
// the SVG and the partner texts stay clear of it at all four rotations.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_sheetContent.h"
#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <cmath>

namespace LabelRenderTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SheetContentTestHelpers;

	constexpr double kPixelsPerGrid = 20;

	inline Definition& rootOf(Project& project)
	{
		return *project.definition(project.root);
	}

	// `area` (grid units) of sheet 1 at kPixelsPerGrid in `kind`, without grid dots (they would count as drawing).
	inline QImage render(const Project& project, Theme::Kind kind, const QRectF& area, bool texts = true)
	{
		QImage image((area.size() * kPixelsPerGrid).toSize(), QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		SheetRenderer renderer(project, *project.definition(project.root), 1, Theme::get(kind));
		renderer.setTextsVisible(texts);
		renderer.setGridVisible(false);
		QPainter painter(&image);
		painter.scale(kPixelsPerGrid, kPixelsPerGrid);
		painter.translate(-area.topLeft());
		renderer.paint(painter, area);
		painter.end();
		return image;
	}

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

	// A PNG of 8 x 8 pixels in `colour`.
	inline QByteArray pngOf(const QColor& colour)
	{
		QImage image(8, 8, QImage::Format_ARGB32);
		image.fill(colour);
		QByteArray bytes;
		QBuffer buffer(&bytes);
		buffer.open(QIODevice::WriteOnly);
		image.save(&buffer, "PNG");
		return bytes;
	}

	inline Label rotated(Label made, int rotation)
	{
		made.rotation = rotation;
		return made;
	}

	inline bool hasDot(const Project& project, Definition& block, const QPoint& point)
	{
		const std::vector<QPoint>& dots = *junctionDots(project, block, 1);
		return std::count(dots.begin(), dots.end(), point) == 1;
	}
}

class TST_labelRender : public UnitTest::Test
{
	TEST_CLASS(TST_labelRender)
public:
	TST_labelRender()
		: Test("TST_labelRender")
	{
		ADD_TEST(TST_labelRender::hits);
		ADD_TEST(TST_labelRender::threeThemes);
		ADD_TEST(TST_labelRender::imageCache);
		ADD_TEST(TST_labelRender::labelOnWireEndDrawsDot);
		ADD_TEST(TST_labelRender::pageReferenceOnWireEndDrawsArrow);
		ADD_TEST(TST_labelRender::pageReferenceNameShown);
		ADD_TEST(TST_labelRender::crossingArea);
	}

private:
	// elementAt finds a label on its text and line, before the wire it sits on; a rotated label reaches down; a rect
	// graphic is hit on its edge, not inside; a filled circle and an image inside; a text graphic on its text. elementsIn
	// and contentBounds hold them.
	TEST_FUNCTION(hits)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelRenderTestHelpers;

		Project project = blockProject(1);
		Definition& block = rootOf(project);
		const Id wire = block.addWire(1, SheetContentTestHelpers::wire({ { 2, 5 }, { 10, 5 } }));
		const Id net = block.addLabel(1, label("K1:13", { 10, 5 }));
		const Id down = block.addLabel(1, rotated(label("L1", { 30, 5 }, Label::Kind::PageReference), 90));
		const Id frame = block.addGraphic(1, graphicOf(rect({ 2, 20 }, { 12, 26 })));
		SymbolShape disc;
		disc.type = SymbolShape::Type::Circle;
		disc.position = QPointF(20, 23);
		disc.radius = 1.5;
		disc.fill = QStringLiteral("fill");
		const Id circle = block.addGraphic(1, graphicOf(disc));
		const Id picture = block.addGraphic(1, graphicOf(image({ 30, 20 }, { 34, 24 }, QStringLiteral("missing"))));
		SymbolShape words;
		words.type = SymbolShape::Type::Text;
		words.text = QStringLiteral("Main supply");
		words.position = QPointF(40, 23);
		words.anchor = TextAnchor::Left;
		words.size = 1.0;
		const Id text = block.addGraphic(1, graphicOf(words));

		TEST_COMPARE(elementAt(project, block, 1, QPointF(11, 4.6)), net);		// on the text, right of the point
		TEST_COMPARE(elementAt(project, block, 1, QPointF(10.5, 4.95)), net);	// its line, over the wire's end
		TEST_COMPARE(elementAt(project, block, 1, QPointF(6, 5)), wire);
		const QRectF netBox = labelBounds(*block.label(net));
		TEST_ASSERT(netBox.left() <= 10 && netBox.right() > 11 && netBox.top() < 4.5 && netBox.bottom() >= 5);
		// Turned by 90: the flag runs down from (30, 5).
		const QRectF downBox = labelBounds(*block.label(down));
		TEST_ASSERT(downBox.top() <= 5 && downBox.bottom() > 6 && downBox.width() < 1.5);
		TEST_COMPARE(elementAt(project, block, 1, QPointF(30, 6)), down);
		TEST_COMPARE(elementAt(project, block, 1, QPointF(31.5, 5)), Id(0));

		TEST_COMPARE(elementAt(project, block, 1, QPointF(2.1, 23)), frame);	// on the edge
		TEST_COMPARE(elementAt(project, block, 1, QPointF(7, 23)), Id(0));		// inside, unfilled
		TEST_COMPARE(elementAt(project, block, 1, QPointF(20.5, 23.5)), circle);
		TEST_COMPARE(elementAt(project, block, 1, QPointF(33, 21)), picture);
		TEST_COMPARE(elementAt(project, block, 1, QPointF(41, 23)), text);
		TEST_ASSERT(graphicBounds(*block.graphic(text)).right() > 43);

		const std::vector<Id> inside = elementsIn(project, block, 1, QRectF(0, 0, 60, 30));
		for (const Id id : { wire, net, down, frame, circle, picture, text })
			TEST_ASSERT(std::count(inside.begin(), inside.end(), id) == 1);
		TEST_ASSERT(elementsIn(project, block, 1, QRectF(1, 19, 12, 8)) == std::vector<Id>{ frame });
		const QRectF content = contentBounds(project, block, 1);
		TEST_ASSERT(content.contains(netBox) && content.right() > 43 && content.bottom() >= 26);
		const QRectF only = contentBounds(project, block, 1, { picture });
		TEST_ASSERT(std::abs(only.left() - 30) < 1e-9 && std::abs(only.top() - 20) < 1e-9 && std::abs(only.right() - 34) < 0.01
					&& std::abs(only.bottom() - 24) < 0.01);
	}

	// Dark, light and print: a net label's line in ink and its text above it; a page reference's flag with its text
	// inside; a potential's stub and bar with its text beyond; a rect graphic in ink; a missing image as the
	// placeholder. Without texts the lines stay and the texts go.
	TEST_FUNCTION(threeThemes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelRenderTestHelpers;

		Project project = blockProject(1);
		Definition& block = rootOf(project);
		block.addLabel(1, label("NETNAME", { 2, 5 }));
		block.addLabel(1, label("L1", { 2, 10 }, Label::Kind::PageReference));
		block.addLabel(1, label("PE", { 2, 15 }, Label::Kind::Potential));
		block.addGraphic(1, graphicOf(rect({ 20, 2 }, { 30, 8 })));
		block.addGraphic(1, graphicOf(image({ 20, 12 }, { 26, 16 }, QStringLiteral("missing"))));
		const QRectF area(0, 0, 32, 18);
		const QRectF netText(2, 4.1, 3, 0.75);		// above the net label's line
		const QRectF flagText(2.7, 9.7, 0.6, 0.6);	// inside the flag (beyond the arrow tip), short of its tip
		const QRectF potentialText(2.9, 14.6, 1.2, 0.8);	// beyond the bar
		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light, Theme::Kind::Print })
		{
			const Theme& theme = Theme::get(kind);
			const std::string name = kind == Theme::Kind::Dark ? "dark" : kind == Theme::Kind::Light ? "light" : "print";
			const QImage image = render(project, kind, area);
			// Net label: the line from (2, 5) to the right, the text above it.
			TEST_ASSERT_M(pixelAt(image, area, QPointF(2.6, 5)) == theme.ink, name);
			TEST_ASSERT_M(pixelsOtherThan(image, area, netText, theme.bg) > 20, name);
			// Page reference: the arrow tip from the point into the flag, the flag's top edge 0.45 above the point, the
			// text inside.
			TEST_ASSERT_M(pixelAt(image, area, QPointF(2.15, 10)) == theme.ink, name);
			TEST_ASSERT_M(pixelAt(image, area, QPointF(2.6, 9.55)) == theme.ink, name);
			TEST_ASSERT_M(pixelsOtherThan(image, area, flagText, theme.bg) > 5, name);
			// Potential: the stub, the bar across its end (0.6 right of the point, 0.5 up and down), the text beyond.
			TEST_ASSERT_M(pixelAt(image, area, QPointF(2.3, 15)) == theme.ink, name);
			TEST_ASSERT_M(pixelAt(image, area, QPointF(2.6, 14.6)) == theme.ink, name);
			TEST_ASSERT_M(pixelsOtherThan(image, area, potentialText, theme.bg) > 5, name);
			// The rect graphic's left edge; the image placeholder's diagonals through its centre.
			TEST_ASSERT_M(pixelAt(image, area, QPointF(20, 5)) == theme.ink, name);
			TEST_ASSERT_M(pixelsOtherThan(image, area, QRectF(22.6, 13.6, 0.8, 0.8), theme.bg) > 0, name);
			TEST_ASSERT_M(pixelsOtherThan(image, area, QRectF(21, 13.6, 0.5, 0.8), theme.bg) == 0, name);

			const QImage bare = render(project, kind, area, false);
			TEST_ASSERT_M(pixelAt(bare, area, QPointF(2.6, 5)) == theme.ink, name);
			TEST_ASSERT_M(pixelAt(bare, area, QPointF(2.6, 14.6)) == theme.ink, name);
			TEST_ASSERT_M(pixelAt(bare, area, QPointF(2.15, 10)) == theme.ink, name);
			TEST_ASSERT_M(pixelsOtherThan(bare, area, netText, theme.bg) == 0, name);
			TEST_ASSERT_M(pixelsOtherThan(bare, area, flagText, theme.bg) == 0, name);
			TEST_ASSERT_M(pixelsOtherThan(bare, area, potentialText, theme.bg) == 0, name);
		}
	}

	// Two image graphics show the same bytes: one decode for both, in every frame; the bytes copied into another
	// buffer (as after an undo or a paste): found by their hash, no decode; other bytes: one more. The image is drawn
	// in its colour.
	TEST_FUNCTION(imageCache)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelRenderTestHelpers;

		const QColor colour(17, 109, 211);	// unique to this test, so no other test decoded these bytes
		const QColor other(211, 17, 109);
		Project project = blockProject(1);
		Definition& block = rootOf(project);
		block.resources.push_back(png(pngOf(colour), QStringLiteral("logo")));
		block.addGraphic(1, graphicOf(image({ 2, 2 }, { 6, 6 }, QStringLiteral("logo"))));
		block.addGraphic(1, graphicOf(image({ 10, 2 }, { 12, 4 }, QStringLiteral("logo"))));
		const QRectF area(0, 0, 14, 8);

		const std::size_t before = decodedImageCount();
		const QImage first = render(project, Theme::Kind::Light, area);
		TEST_COMPARE(decodedImageCount(), before + 1);
		TEST_ASSERT(pixelAt(first, area, QPointF(4, 4)) == colour);
		TEST_ASSERT(pixelAt(first, area, QPointF(11, 3)) == colour);
		render(project, Theme::Kind::Dark, area);
		TEST_COMPARE(decodedImageCount(), before + 1);

		const QByteArray copy(block.resources.front().data.constData(), block.resources.front().data.size());
		block.resources.front().data = copy;
		render(project, Theme::Kind::Light, area);
		TEST_COMPARE(decodedImageCount(), before + 1);
		TEST_ASSERT(!resourceImage(block.resources.front()).isNull());
		TEST_COMPARE(decodedImageCount(), before + 1);

		block.resources.front().data = pngOf(other);
		const QImage changed = render(project, Theme::Kind::Light, area);
		TEST_COMPARE(decodedImageCount(), before + 2);
		TEST_ASSERT(pixelAt(changed, area, QPointF(4, 4)) == other);
	}

	// A label on a wire end, a corner or inside a segment draws a junction dot; a lone wire end, and a label of an
	// unknown kind on one, do not. The dot is drawn (ink below the line where only the dot reaches) and goes with its
	// label.
	TEST_FUNCTION(labelOnWireEndDrawsDot)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelRenderTestHelpers;

		Project project = blockProject(1);
		Definition& block = rootOf(project);
		block.addWire(1, SheetContentTestHelpers::wire({ { 2, 2 }, { 8, 2 }, { 8, 8 } }));
		block.addWire(1, SheetContentTestHelpers::wire({ { 2, 12 }, { 12, 12 } }));
		const Id end = block.addLabel(1, label("A", { 2, 2 }));
		block.addLabel(1, label("B", { 8, 2 }));		// a corner
		block.addLabel(1, label("C", { 6, 12 }));		// inside a segment
		Label unknown = label("D", { 12, 12 });
		unknown.kind = Label::Kind::Unknown;
		block.addLabel(1, unknown);

		TEST_ASSERT(hasDot(project, block, QPoint(2, 2)));
		TEST_ASSERT(hasDot(project, block, QPoint(8, 2)));
		TEST_ASSERT(hasDot(project, block, QPoint(6, 12)));
		TEST_ASSERT(!hasDot(project, block, QPoint(8, 8)));	// a lone wire end
		TEST_ASSERT(!hasDot(project, block, QPoint(2, 12)));
		TEST_ASSERT(!hasDot(project, block, QPoint(12, 12)));	// unknown kind
		TEST_COMPARE(junctionDots(project, block, 1)->size(), std::size_t(3));

		const QRectF area(0, 0, 14, 14);
		const Theme& theme = Theme::get(Theme::Kind::Light);
		const QImage image = render(project, Theme::Kind::Light, area, false);
		TEST_ASSERT(pixelAt(image, area, QPointF(2, 2.1)) == theme.ink);	// below the line, inside the dot
		TEST_ASSERT(pixelAt(image, area, QPointF(8.1, 8)) != theme.ink);	// no dot at the lone end

		TEST_ASSERT(block.remove(end));
		TEST_ASSERT(!hasDot(project, block, QPoint(2, 2)));
	}

	// A page reference on a wire end draws no junction dot but an arrow tip pointing into its flag (along its
	// rotation); at a corner and inside a segment it still draws one, a T keeps its dot, and a net label on a wire end
	// keeps its dot (T-109). The arrow is part of the label's bounds and hit.
	TEST_FUNCTION(pageReferenceOnWireEndDrawsArrow)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelRenderTestHelpers;

		Project project = blockProject(1);
		Definition& block = rootOf(project);
		block.addWire(1, SheetContentTestHelpers::wire({ { 2, 2 }, { 8, 2 }, { 8, 8 } }));
		block.addWire(1, SheetContentTestHelpers::wire({ { 2, 12 }, { 12, 12 } }));
		block.addWire(1, SheetContentTestHelpers::wire({ { 6, 12 }, { 6, 16 } }));	// a T at (6, 12)
		block.addWire(1, SheetContentTestHelpers::wire({ { 20, 2 }, { 20, 8 } }));
		block.addWire(1, SheetContentTestHelpers::wire({ { 30, 2 }, { 36, 2 } }));
		const Id end = block.addLabel(1, label("L1", { 2, 2 }, Label::Kind::PageReference));
		block.addLabel(1, label("L2", { 8, 2 }, Label::Kind::PageReference));					// a corner
		block.addLabel(1, label("L3", { 12, 12 }, Label::Kind::PageReference));				// a wire end
		block.addLabel(1, rotated(label("L4", { 20, 8 }, Label::Kind::PageReference), 90));	// a wire end, flag down
		block.addLabel(1, label("L5", { 6, 16 }, Label::Kind::PageReference));				// the T's stem end
		block.addLabel(1, label("N1", { 30, 2 }));												// a net label on a wire end
		block.addLabel(1, label("L6", { 33, 2 }, Label::Kind::PageReference));				// inside a segment

		TEST_ASSERT(!hasDot(project, block, QPoint(2, 2)));
		TEST_ASSERT(!hasDot(project, block, QPoint(12, 12)));
		TEST_ASSERT(!hasDot(project, block, QPoint(20, 8)));
		TEST_ASSERT(!hasDot(project, block, QPoint(6, 16)));
		TEST_ASSERT(hasDot(project, block, QPoint(8, 2)));
		TEST_ASSERT(hasDot(project, block, QPoint(6, 12)));	// the T
		TEST_ASSERT(hasDot(project, block, QPoint(30, 2)));	// net label: unchanged
		TEST_ASSERT(hasDot(project, block, QPoint(33, 2)));
		TEST_COMPARE(junctionDots(project, block, 1)->size(), std::size_t(4));

		// The arrow tip: wide at the point, narrowing towards the flag; no dot before the point.
		const QRectF area(0, 0, 40, 18);
		const Theme& theme = Theme::get(Theme::Kind::Light);
		const QImage image = render(project, Theme::Kind::Light, area, false);
		TEST_ASSERT(pixelAt(image, area, QPointF(2.05, 2.1)) == theme.ink);	// the arrow's base, off the wire
		TEST_ASSERT(pixelAt(image, area, QPointF(2.3, 2.15)) != theme.ink);		// beside its narrow tip
		TEST_ASSERT(pixelAt(image, area, QPointF(1.9, 2.15)) != theme.ink);		// no dot
		TEST_ASSERT(pixelAt(image, area, QPointF(20.1, 8.05)) == theme.ink);	// turned by 90: the arrow points down
		TEST_ASSERT(pixelAt(image, area, QPointF(20.15, 7.9)) != theme.ink);

		const QRectF box = labelBounds(*block.label(end));
		TEST_ASSERT(box.left() <= 2 && box.top() < 1.56 && box.bottom() > 2.44);
		TEST_COMPARE(elementAt(project, block, 1, QPointF(2.2, 2.05)), end);	// on the arrow

		TEST_ASSERT(block.remove(end));
		TEST_ASSERT(!hasDot(project, block, QPoint(2, 2)));
	}

	// A page reference's name is drawn level inside its flag: in the SVG, and in pixels at all four rotations; the partner
	// texts "/2.1" of a paired page reference lie beyond its bounds in its direction, never on its name.
	TEST_FUNCTION(pageReferenceNameShown)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelRenderTestHelpers;

		Project project = blockProject(2);
		Definition& block = rootOf(project);
		const Id sheet1 = block.sheets().front().id();
		const Id sheet2 = block.sheets().back().id();
		const QPoint points[4] = { { 4, 4 }, { 14, 4 }, { 26, 4 }, { 34, 10 } };
		Id labels[4] = {};
		for (int k = 0; k < 4; ++k)
		{
			const QString name = QStringLiteral("PR%1").arg(k);
			labels[k] = block.addLabel(sheet1, rotated(label(name, points[k], Label::Kind::PageReference), 90 * k));
			block.addLabel(sheet2, label(name, QPoint(4, 4 + 4 * k), Label::Kind::PageReference));
		}

		const QRectF area(0, 0, 40, 14);
		const QString svg = QString::fromUtf8(renderSheetSvg(project, block, sheet1, area, 20));
		for (int k = 0; k < 4; ++k)
			TEST_ASSERT_M(svg.contains(QStringLiteral("PR%1").arg(k)), std::to_string(k));
		TEST_ASSERT(svg.contains(QLatin1String("/2.")));

		const Theme& theme = Theme::get(Theme::Kind::Light);
		const QImage texts = render(project, Theme::Kind::Light, area);
		const QImage bare = render(project, Theme::Kind::Light, area, false);
		for (int k = 0; k < 4; ++k)
		{
			const std::string which = std::to_string(k);
			const QRectF box = labelBounds(*block.label(labels[k]));
			TEST_ASSERT_M(pixelsOtherThan(texts, area, box, theme.bg) > pixelsOtherThan(bare, area, box, theme.bg) + 5, which);
			if (k % 2 == 1)
				TEST_ASSERT_M(box.width() > 1.2, which);	// vertical: the flag as wide as the level name "PRn"
			// No partner text inside the bounds; one within 3 grid beyond them, in the label's direction.
			bool inside = false;
			for (double y = box.top(); y <= box.bottom(); y += 0.05)
				for (double x = box.left(); x <= box.right(); x += 0.05)
					inside = inside || crossReferenceAt(project, block, sheet1, QPointF(x, y)).has_value();
			TEST_ASSERT_M(!inside, which);
			const QRectF beyond = k == 0 ? QRectF(box.right(), box.top(), 3, box.height())
								: k == 1 ? QRectF(box.left(), box.bottom(), box.width(), 3)
								: k == 2 ? QRectF(box.left() - 3, box.top(), 3, box.height())
										 : QRectF(box.left(), box.top() - 3, box.width(), 3);
			bool found = false;
			for (double y = beyond.top(); y <= beyond.bottom() && !found; y += 0.05)
				for (double x = beyond.left(); x <= beyond.right() && !found; x += 0.05)
				{
					const std::optional<CrossReferenceHit> hit = crossReferenceAt(project, block, sheet1, QPointF(x, y));
					found = hit && hit->kind == CrossReferenceHit::Kind::PageReference && hit->source == labels[k];
				}
			TEST_ASSERT_M(found, which);
		}
	}

	// T-170: areaSelectionOf by the horizontal direction only; segmentTouchesRect is a true segment test (a diagonal
	// passing a corner of the frame misses it although its box overlaps); a crossing takes a wire through the frame, a
	// label it touches, an unfilled frame graphic only on its edge, a filled circle inside, a text by its box.
	TEST_FUNCTION(crossingArea)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelRenderTestHelpers;

		TEST_ASSERT(areaSelectionOf(QPointF(0, 0), QPointF(5, 5)) == AreaSelection::Window);
		TEST_ASSERT(areaSelectionOf(QPointF(0, 5), QPointF(5, 0)) == AreaSelection::Window);
		TEST_ASSERT(areaSelectionOf(QPointF(0, 0), QPointF(0, 5)) == AreaSelection::Window);
		TEST_ASSERT(areaSelectionOf(QPointF(5, 5), QPointF(0, 0)) == AreaSelection::Crossing);
		TEST_ASSERT(areaSelectionOf(QPointF(5, 0), QPointF(0, 5)) == AreaSelection::Crossing);

		const QRectF frame(QPointF(2, 2), QPointF(4, 4));
		TEST_ASSERT(segmentTouchesRect(QPointF(0, 3), QPointF(6, 3), frame));		// through, both ends outside
		TEST_ASSERT(segmentTouchesRect(QPointF(3, 3), QPointF(10, 10), frame));	// one end inside
		TEST_ASSERT(segmentTouchesRect(QPointF(2.5, 2.5), QPointF(3.5, 3.5), frame));	// wholly inside
		TEST_ASSERT(segmentTouchesRect(QPointF(0, 2), QPointF(6, 2), frame));		// along an edge
		TEST_ASSERT(!segmentTouchesRect(QPointF(4, 0), QPointF(4, 1.99), frame));
		TEST_ASSERT(segmentTouchesRect(QPointF(4, 0), QPointF(4, 2), frame));		// ends on a corner
		TEST_ASSERT(segmentTouchesRect(QPointF(0, 5), QPointF(5, 0.2), frame));	// a diagonal through it
		TEST_ASSERT(!segmentTouchesRect(QPointF(3, 6.5), QPointF(6.5, 3), frame));	// its box overlaps, the line misses
		TEST_ASSERT(!segmentTouchesRect(QPointF(5, 0), QPointF(5, 6), frame));		// beside it
		TEST_ASSERT(segmentTouchesRect(QPointF(6, 3), QPointF(0, 3), QRectF(QPointF(4, 4), QPointF(2, 2))));	// any orientation

		Project project = blockProject(1);
		Definition& block = rootOf(project);
		const Id wire = block.addWire(1, SheetContentTestHelpers::wire({ { 2, 5 }, { 10, 5 } }));
		const Id net = block.addLabel(1, label("K1:13", { 10, 5 }));
		const Id outline = block.addGraphic(1, graphicOf(rect({ 2, 20 }, { 12, 26 })));
		SymbolShape disc;
		disc.type = SymbolShape::Type::Circle;
		disc.position = QPointF(20, 23);
		disc.radius = 1.5;
		disc.fill = QStringLiteral("fill");
		const Id circle = block.addGraphic(1, graphicOf(disc));
		SymbolShape words;
		words.type = SymbolShape::Type::Text;
		words.text = QStringLiteral("Main supply");
		words.position = QPointF(40, 23);
		words.anchor = TextAnchor::Left;
		words.size = 1.0;
		const Id text = block.addGraphic(1, graphicOf(words));

		// The wire's middle: a window takes nothing, a crossing the wire.
		const QRectF onWire(QPointF(5, 4), QPointF(7, 6));
		TEST_ASSERT(elementsIn(project, block, 1, onWire).empty());
		TEST_ASSERT(elementsIn(project, block, 1, onWire, AreaSelection::Crossing) == std::vector<Id>{ wire });
		// Just above the wire, below nothing: nothing either way.
		TEST_ASSERT(elementsIn(project, block, 1, QRectF(QPointF(5, 6), QPointF(7, 7)), AreaSelection::Crossing).empty());
		// The label's text right of its point: a crossing takes the label (and not the wire, which ends at 10).
		const QRectF netBox = labelBounds(*block.label(net));
		const QRectF onNet(QPointF(netBox.right() - 0.3, netBox.top()), QPointF(netBox.right() + 1, netBox.top() + 0.2));
		TEST_ASSERT(elementsIn(project, block, 1, onNet).empty());
		TEST_ASSERT(elementsIn(project, block, 1, onNet, AreaSelection::Crossing) == std::vector<Id>{ net });
		// Inside the unfilled frame: nothing; over its left edge: the frame.
		TEST_ASSERT(elementsIn(project, block, 1, QRectF(QPointF(5, 22), QPointF(8, 24)), AreaSelection::Crossing).empty());
		TEST_ASSERT(elementsIn(project, block, 1, QRectF(QPointF(1, 22), QPointF(3, 24)), AreaSelection::Crossing) == std::vector<Id>{ outline });
		// Inside the filled circle: the circle; a frame on a corner of its box, beside the disc: nothing.
		TEST_ASSERT(elementsIn(project, block, 1, QRectF(QPointF(19.8, 22.8), QPointF(20.2, 23.2)), AreaSelection::Crossing) == std::vector<Id>{ circle });
		TEST_ASSERT(elementsIn(project, block, 1, QRectF(QPointF(18.4, 21.4), QPointF(18.7, 21.7)), AreaSelection::Crossing).empty());
		// The text's box: taken by a crossing over its start.
		TEST_ASSERT(elementsIn(project, block, 1, QRectF(QPointF(39, 22.8), QPointF(40.5, 23.2)), AreaSelection::Crossing) == std::vector<Id>{ text });
		// A window over everything takes the same as a crossing.
		TEST_ASSERT(elementsIn(project, block, 1, QRectF(0, 0, 60, 30)) == elementsIn(project, block, 1, QRectF(0, 0, 60, 30), AreaSelection::Crossing));
	}
};

TEST_INSTANTIATE(TST_labelRender);
