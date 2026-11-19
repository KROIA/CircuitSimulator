// @file TST_crossReferenceRender.h
// @brief Tests of the drawn cross-references (T-111, D-045 Q2) on the T-107 fixture: the contact mirror under the coil,
// "/1.1" beside a contact and the page-reference partners in the SVG output; hiding and moving them with the instance
// text `xref`; crossReferenceAt() pointing to the contact, driver and partner; designations with aspects; the layout
// kept while nothing changes; and the probe on a labelled wire (I-016).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_crossReferences.h"
#include "tests/TST_labelCompile.h"
#include <QRegularExpression>

namespace CrossReferenceRenderTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CrossReferenceTestHelpers;

	// The SVG of a whole sheet with its paper.
	inline QString svgOf(const Fixture& f, Id sheet)
	{
		const Definition& root = *f.project.definition(f.root);
		const SheetLayout layout = sheetLayout(root.sheet(sheet)->format, f.project.settings.gridMm);
		return QString::fromUtf8(renderSheetSvg(f.project, root, sheet, layout.paper, 4, true));
	}

	// The first cross-reference hit in `area` (scanned in 0.05 grid steps, row by row) of `kind` pointing to `target`.
	inline std::optional<std::pair<QPointF, CrossReferenceHit>> findHit(const Fixture& f, Id sheet, const QRectF& area, CrossReferenceHit::Kind kind,
																		Id target)
	{
		const Definition& root = *f.project.definition(f.root);
		for (double y = area.top(); y <= area.bottom(); y += 0.05)
			for (double x = area.left(); x <= area.right(); x += 0.05)
				if (const std::optional<CrossReferenceHit> hit = crossReferenceAt(f.project, root, sheet, QPointF(x, y)))
					if (hit->kind == kind && hit->target == target)
						return std::make_pair(QPointF(x, y), *hit);
		return std::nullopt;
	}
}

class TST_crossReferenceRender : public UnitTest::Test
{
	TEST_CLASS(TST_crossReferenceRender)
public:
	TST_crossReferenceRender()
		: Test("TST_crossReferenceRender")
	{
		ADD_TEST(TST_crossReferenceRender::mirrorInSvg);
		ADD_TEST(TST_crossReferenceRender::hideAndMoveViaXref);
		ADD_TEST(TST_crossReferenceRender::hitReturnsReferencedPlace);
		ADD_TEST(TST_crossReferenceRender::designationWithAspects);
		ADD_TEST(TST_crossReferenceRender::probeOnLabelledWire);
	}

private:
	TEST_FUNCTION(mirrorInSvg)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CrossReferenceRenderTestHelpers;

		const Fixture f = fixture();
		const QString control = svgOf(f, f.sheet1);
		// The coil's contact mirror: every row, EPLAN style without a row letter (Q2).
		for (const char* row : { "1.3 1-2", "1.3 3-4", "1.3 5-6", "1.5 13-14", "2.7 21-22" })
			TEST_ASSERT_M(control.contains(QLatin1String(row)), row);
		// The contacts on sheet 1 point to the coil (column 1); the page reference "X" to its partner on sheet 2.
		TEST_ASSERT(control.contains(QLatin1String("/1.1")));
		TEST_ASSERT(control.contains(QLatin1String("/2.1")));
		// Sheet 2: the NC contact points to the coil, "X" back to sheet 1 column 10; "Y" has no partner, no mirror here.
		const QString aux = svgOf(f, f.sheet2);
		TEST_ASSERT(aux.contains(QRegularExpression(QStringLiteral("/1[.]1(?!0)"))));
		TEST_ASSERT(aux.contains(QLatin1String("/1.10")));
		TEST_ASSERT(!aux.contains(QLatin1String("13-14")));

		// Below the text zoom nothing of it is drawn.
		const Definition& root = *f.project.definition(f.root);
		QImage image(200, 150, QImage::Format_ARGB32_Premultiplied);
		const QRectF area(10, 40, 20, 15);	// under the coil: its mirror and nothing else
		const auto paint = [&](bool texts) {
			image.fill(Qt::white);
			QPainter painter(&image);
			painter.scale(10, 10);
			painter.translate(-area.topLeft());
			SheetRenderer renderer(f.project, root, f.sheet1, Theme::get(Theme::Kind::Print));
			renderer.setTextsVisible(texts);
			renderer.paint(painter, area);
			painter.end();
			return image.copy();
		};
		const QImage shown = paint(true);
		const QImage hidden = paint(false);
		TEST_ASSERT(shown != hidden);
	}

	TEST_FUNCTION(hideAndMoveViaXref)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CrossReferenceRenderTestHelpers;

		Fixture f = fixture();
		const QRectF underCoil(10, 40, 20, 10);
		const std::optional<std::pair<QPointF, CrossReferenceHit>> before =
			findHit(f, f.sheet1, underCoil, CrossReferenceHit::Kind::Contact, f.no);
		TEST_ASSERT(before.has_value());

		// Moved: the whole mirror follows the offset.
		rootOf(f).instance(f.coil)->texts[QStringLiteral("xref")].offset = QPointF(0, 3);
		const std::optional<std::pair<QPointF, CrossReferenceHit>> moved =
			findHit(f, f.sheet1, underCoil.adjusted(0, 0, 0, 3), CrossReferenceHit::Kind::Contact, f.no);
		TEST_ASSERT(moved.has_value());
		if (before && moved)
			TEST_COMPARE_F(moved->first.y() - before->first.y(), 3.0, 0.06);
		TEST_ASSERT(svgOf(f, f.sheet1).contains(QLatin1String("1.5 13-14")));

		// Hidden: no mirror, no hit; the followers keep their "/1.1".
		rootOf(f).instance(f.coil)->texts[QStringLiteral("xref")].hidden = true;
		const QString hidden = svgOf(f, f.sheet1);
		TEST_ASSERT(!hidden.contains(QLatin1String("1.5 13-14")));
		TEST_ASSERT(!hidden.contains(QLatin1String("2.7 21-22")));
		TEST_ASSERT(hidden.contains(QLatin1String("/1.1")));
		TEST_ASSERT(!findHit(f, f.sheet1, underCoil.adjusted(0, 0, 0, 3), CrossReferenceHit::Kind::Contact, f.no));

		// A follower's own `xref` hides its text.
		rootOf(f).instance(f.nc)->texts[QStringLiteral("xref")].hidden = true;
		static const QRegularExpression coilPlace(QStringLiteral("/1[.]1(?!0)"));	// "/1.10" is X's partner
		TEST_ASSERT(svgOf(f, f.sheet2).contains(QLatin1String("/1.10")));
		TEST_ASSERT(!svgOf(f, f.sheet2).contains(coilPlace));
	}

	TEST_FUNCTION(hitReturnsReferencedPlace)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CrossReferenceRenderTestHelpers;

		const Fixture f = fixture();
		const Definition& root = *f.project.definition(f.root);
		const std::shared_ptr<const CrossReferences> references = crossReferences(f.project, f.root);
		const DeviceCrossReference* k1 = references->device(f.k1);
		TEST_ASSERT(k1);
		if (!k1)
			return;

		// A mirror row gives its contact: the NO on sheet 1 and the NC on sheet 2, at their reference points.
		const QRectF underCoil(10, 40, 20, 10);
		const auto no = findHit(f, f.sheet1, underCoil, CrossReferenceHit::Kind::Contact, f.no);
		TEST_ASSERT(no.has_value());
		if (no)
		{
			TEST_COMPARE(no->second.source, f.coil);
			TEST_COMPARE(no->second.sheet, f.sheet1);
			TEST_COMPARE(no->second.location, QString("1.5"));
			TEST_COMPARE(no->second.text, QString("1.5 13-14"));
			TEST_ASSERT(no->second.point == k1->contacts[3].place.point);
		}
		const auto nc = findHit(f, f.sheet1, underCoil, CrossReferenceHit::Kind::Contact, f.nc);
		TEST_ASSERT(nc.has_value());
		if (nc)
		{
			TEST_COMPARE(nc->second.sheet, f.sheet2);
			TEST_COMPARE(nc->second.location, QString("2.7"));
			TEST_ASSERT(nc->second.point == k1->contacts[4].place.point);
		}

		// "/1.1" left of the NO contact gives the coil.
		const QRectF noBox = instanceBounds(f.project, *root.instance(f.no));
		const auto driver = findHit(f, f.sheet1, QRectF(noBox.left() - 3, noBox.top(), 3, noBox.height()), CrossReferenceHit::Kind::Driver, f.coil);
		TEST_ASSERT(driver.has_value());
		if (driver)
		{
			TEST_COMPARE(driver->second.source, f.no);
			TEST_COMPARE(driver->second.sheet, f.sheet1);
			TEST_ASSERT(driver->second.point == k1->drivers.front().place.point);
		}

		// "/2.1" beyond the page reference X on sheet 1 gives its partner on sheet 2.
		const QRectF flag = labelBounds(*root.label(f.x1));
		const auto partner = findHit(f, f.sheet1, QRectF(flag.right(), flag.top(), 3, flag.height()), CrossReferenceHit::Kind::PageReference, f.x2);
		TEST_ASSERT(partner.has_value());
		if (partner)
		{
			TEST_COMPARE(partner->second.source, f.x1);
			TEST_COMPARE(partner->second.sheet, f.sheet2);
			TEST_ASSERT(partner->second.point == QPointF(10, 10));
			TEST_COMPARE(partner->second.location, QString("2.1"));
		}

		// Nothing on empty paper, the coil itself or an unknown sheet.
		TEST_ASSERT(!crossReferenceAt(f.project, root, f.sheet1, QPointF(100, 80)));
		TEST_ASSERT(!crossReferenceAt(f.project, root, f.sheet1, QPointF(20, 40)));
		TEST_ASSERT(!crossReferenceAt(f.project, root, 9999, QPointF(20, 45)));
	}

	TEST_FUNCTION(designationWithAspects)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CrossReferenceRenderTestHelpers;

		Fixture f = fixture();
		const Definition& root = *f.project.definition(f.root);
		// The default scheme: the prefix sign.
		TEST_COMPARE(instanceText(f.project, root, *root.instance(f.coil), "{tag}"), QString("-K1"));
		TEST_ASSERT(svgOf(f, f.sheet1).contains(QLatin1String("-K1")));

		// Device aspects differing from the sheet's are shown (Auto).
		rootOf(f).device(f.k1)->function = QStringLiteral("A1");
		rootOf(f).device(f.k1)->location = QStringLiteral("S2");
		TEST_COMPARE(instanceText(f.project, root, *root.instance(f.coil), "{tag}"), QString("=A1+S2-K1"));
		TEST_ASSERT(svgOf(f, f.sheet1).contains(QLatin1String("=A1+S2-K1")));

		// An aspect equal to the sheet's is left out.
		rootOf(f).sheet(f.sheet1)->function = QStringLiteral("A1");
		TEST_ASSERT(svgOf(f, f.sheet1).contains(QLatin1String("+S2-K1")));
		TEST_ASSERT(!svgOf(f, f.sheet1).contains(QLatin1String("=A1+S2-K1")));
		TEST_ASSERT(svgOf(f, f.sheet2).contains(QLatin1String("=A1+S2-K1")));	// sheet 2 has no function

		// The tag scheme renews no stamp but changes the texts: Never shows no aspects, no prefix sign gives "K1".
		f.project.settings.tags.aspects = TagAspects::Never;
		f.project.settings.tags.prefixSign = false;
		const QString plain = svgOf(f, f.sheet2);
		TEST_ASSERT(!plain.contains(QLatin1String("+S2")));
		TEST_ASSERT(!plain.contains(QLatin1String("-K1")));
		TEST_ASSERT(plain.contains(QLatin1String("K1")));
	}

	TEST_FUNCTION(probeOnLabelledWire)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.1 } }).ok);
		const std::shared_ptr<const Frame> frame = context.runner->frame();
		Definition* root = context.project.definition(context.project.root);
		TEST_ASSERT(frame && root);
		if (!frame || !root)
			return;
		const Id sheet = context.sheet;
		const ProbeResult bare = probe(*frame, context.project, *root, sheet, {}, QPointF(16, 4));
		TEST_ASSERT(bare.kind == ProbeResult::Kind::Wire);

		// A net label on the top rail (its segment wire 39, 8,4 - 18,4; T-129), probed exactly on its point: the rail's net (I-016).
		root->addLabel(sheet, LabelCompileTestHelpers::labelAt("L+", 16, 4, Label::Kind::Net));
		TEST_ASSERT(elementAt(context.project, *root, sheet, QPointF(16, 4)) != Id(39));	// the label is on top
		const ProbeResult labelled = probe(*frame, context.project, *root, sheet, {}, QPointF(16, 4));
		TEST_ASSERT(labelled.kind == ProbeResult::Kind::Wire);
		TEST_COMPARE(labelled.wire, Id(39));
		TEST_ASSERT(labelled.potential.has_value() && bare.potential.has_value());
		if (labelled.potential && bare.potential)
			TEST_COMPARE_F(labelled.potential->dc, bare.potential->dc, 1e-9);
		// The label's text away from any wire still gives nothing.
		const QRectF box = labelBounds(root->sheet(sheet)->labels().back());
		TEST_ASSERT(probe(*frame, context.project, *root, sheet, {}, QPointF(box.center().x(), box.top() + 0.05)).kind == ProbeResult::Kind::None);
		// A label exactly on a wire end (the corner of wires 41 and 36 at 30,4, no pin there): the rail's net too.
		root->addLabel(sheet, LabelCompileTestHelpers::labelAt("L+", 30, 4, Label::Kind::Net));
		const ProbeResult atEnd = probe(*frame, context.project, *root, sheet, {}, QPointF(30, 4));
		TEST_ASSERT(atEnd.kind == ProbeResult::Kind::Wire);
		TEST_ASSERT(atEnd.wire == Id(41) || atEnd.wire == Id(36));
		TEST_ASSERT(atEnd.potential.has_value() && bare.potential.has_value());
		if (atEnd.potential && bare.potential)
			TEST_COMPARE_F(atEnd.potential->dc, bare.potential->dc, 1e-9);
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
	}
};

TEST_INSTANTIATE(TST_crossReferenceRender);
