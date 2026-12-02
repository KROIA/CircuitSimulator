// @file TST_pageFrame.h
// @brief Page mode keeps the content inside the frame (T-136): the drawing-area helpers of model/SheetFormat.h, the
// frame rule of Transaction::commit for edit.place, edit.move, edit.addWire, edit.paste, edit.duplicate, edit.rotate and
// edit.mirror (refused outside with edit.outsideFrame, nothing changed; allowed inside; `none` sheets unaffected),
// elements of an older file that lie outside (they load, stay, move inwards or along, are deleted; not further out),
// and MoveMode's clamped offset.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_projectSession.h"

namespace PageFrameTestHelpers
{
	using namespace CircuitSimulator;

	// The latch example on an A3-landscape sheet: at 2.5 mm the frame runs from (4, 4) to (164, 114.8) (T-218; from x = 8 before). The latch's
	// own content lies at x <= 30; the tests work at x >= 60.
	inline bool openOnA3(ProjectSession& session)
	{
		if (!session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok)
			return false;
		// The ISO title block keeps the whole frame as the drawing area (the example has the compact one since T-236).
		if (!session.run(QStringLiteral("project.setProperties"), { { "titleBlock", "iso" } }).ok)
			return false;
		return session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "A3-landscape" } }).ok;
	}

	// A lamp (pins 2 grid above and below its origin) at (x, y); its instance id, 0 when refused.
	inline Id placeLamp(ProjectSession& session, int x, int y, int rotation = 0)
	{
		const CommandResult result =
			session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", x }, { "y", y }, { "rotation", rotation } });
		return result.ok ? Id(result.data.toULongLong()) : 0;
	}

	inline QVariantList ids(std::initializer_list<Id> list)
	{
		QVariantList result;
		for (Id id : list)
			result.append(qulonglong(id));
		return result;
	}

	inline QVariantList points(std::initializer_list<QPoint> list)
	{
		QVariantList result;
		for (const QPoint& point : list)
			result.append(point);
		return result;
	}

	inline const Definition& rootOf(const ProjectSession& session)
	{
		return *session.context().project.definition(session.context().project.root);
	}

	inline QPoint positionOf(const ProjectSession& session, Id instance)
	{
		const Instance* found = rootOf(session).instance(instance);
		return found ? found->position : QPoint(-9999, -9999);
	}
}

class TST_pageFrame : public UnitTest::Test
{
	TEST_CLASS(TST_pageFrame)
public:
	TST_pageFrame()
		: Test("TST_pageFrame")
	{
		ADD_TEST(TST_pageFrame::areaHelpers);
		ADD_TEST(TST_pageFrame::placeOutsideRefused);
		ADD_TEST(TST_pageFrame::moveOutsideRefused);
		ADD_TEST(TST_pageFrame::wireOutsideRefused);
		ADD_TEST(TST_pageFrame::pasteAndDuplicateOutsideRefused);
		ADD_TEST(TST_pageFrame::rotateAndMirrorOutsideRefused);
		ADD_TEST(TST_pageFrame::freeModeUnaffected);
		ADD_TEST(TST_pageFrame::olderElementOutside);
		ADD_TEST(TST_pageFrame::moveModeClampsTheOffset);
	}

private:
	// drawingArea is the frame (none for `none`); clampToArea rounds inwards at the off-grid bottom edge; clampOffset
	// stops at the edges, always allows 0 and lets bounds beyond an edge only move inwards (or pushes them in).
	TEST_FUNCTION(areaHelpers)
	{
		TEST_START;
		using namespace CircuitSimulator;

		TEST_ASSERT(!drawingArea(sheetLayout(QStringLiteral("none"), 2.5)));
		const std::optional<QRectF> area = drawingArea(sheetLayout(QStringLiteral("A3-landscape"), 2.5));
		TEST_ASSERT(area.has_value());
		if (!area)
			return;
		TEST_ASSERT(std::abs(area->left() - 4) < 1e-9 && std::abs(area->top() - 4) < 1e-9);
		TEST_ASSERT(std::abs(area->right() - 164) < 1e-9 && std::abs(area->bottom() - 114.8) < 1e-9);

		TEST_COMPARE(clampToArea(*area, QPoint(50, 50)), QPoint(50, 50));
		TEST_COMPARE(clampToArea(*area, QPoint(-10, 200)), QPoint(4, 114));
		TEST_COMPARE(clampToArea(*area, QPoint(500, -3)), QPoint(164, 4));

		const QRectF box(QPointF(100, 50), QPointF(110, 60));
		TEST_COMPARE(clampOffset(*area, box, QPoint(5, -5)), QPoint(5, -5));
		TEST_COMPARE(clampOffset(*area, box, QPoint(100, 100)), QPoint(54, 54));
		TEST_COMPARE(clampOffset(*area, box, QPoint(-200, -200)), QPoint(-96, -46));
		// Beyond the left edge: may stay or move right, not left; pushInside moves it in.
		const QRectF outside(QPointF(0, 50), QPointF(2, 52));
		TEST_COMPARE(clampOffset(*area, outside, QPoint(-5, 0)), QPoint(0, 0));
		TEST_COMPARE(clampOffset(*area, outside, QPoint(3, 0)), QPoint(3, 0));
		TEST_COMPARE(clampOffset(*area, outside, QPoint(0, 0), true), QPoint(4, 0));

		const std::vector<QPointF> inside = { QPointF(4, 4), QPointF(164, 114.8) };
		TEST_COMPARE(overshoot(*area, inside), 0.0);
		TEST_COMPARE(overshoot(*area, { QPointF(170, 50), QPointF(5, 50) }), 6.0);
	}

	// edit.place outside the frame (the origin, or only a pin) is refused with edit.outsideFrame and changes nothing;
	// inside, and on the frame line, it is placed.
	TEST_FUNCTION(placeOutsideRefused)
	{
		TEST_START;
		using namespace PageFrameTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(openOnA3(session));
		const QByteArray before = bytesOf(session);
		const int steps = session.undoStack().count();

		const CommandResult away = session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 200 }, { "y", 40 } });
		TEST_ASSERT(!away.ok);
		TEST_COMPARE(firstCode(away), QString("edit.outsideFrame"));
		TEST_ASSERT(!away.diagnostics.empty() && away.diagnostics.front().arguments.size() == 3);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_COMPARE(session.undoStack().count(), steps);

		TEST_COMPARE(placeLamp(session, 60, 5), Id(0));	// the pin X1 at y = 3 is above the frame
		TEST_ASSERT(bytesOf(session) == before);
		TEST_ASSERT(placeLamp(session, 60, 6) != 0);	// X1 on the frame line
		TEST_ASSERT(placeLamp(session, 100, 60) != 0);
	}

	// edit.move that would take an element out is refused as a whole; a move inside works.
	TEST_FUNCTION(moveOutsideRefused)
	{
		TEST_START;
		using namespace PageFrameTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(openOnA3(session));
		const Id lamp = placeLamp(session, 100, 60);
		const Id other = placeLamp(session, 150, 60);
		TEST_ASSERT(lamp != 0 && other != 0);
		const QByteArray before = bytesOf(session);

		const CommandResult out = session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp, other }) }, { "dx", 20 }, { "dy", 0 } });
		TEST_ASSERT(!out.ok);
		TEST_COMPARE(firstCode(out), QString("edit.outsideFrame"));
		TEST_ASSERT(!out.diagnostics.empty() && !out.diagnostics.front().locations.empty() && out.diagnostics.front().locations.front().element == other);
		TEST_ASSERT(bytesOf(session) == before);

		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp, other }) }, { "dx", 14 }, { "dy", 0 } }).ok);
		TEST_COMPARE(positionOf(session, other), QPoint(164, 60));
		TEST_ASSERT(!session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp }) }, { "dx", 0 }, { "dy", 60 } }).ok);
	}

	// edit.addWire with a point outside is refused; inside it is added.
	TEST_FUNCTION(wireOutsideRefused)
	{
		TEST_START;
		using namespace PageFrameTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(openOnA3(session));
		const QByteArray before = bytesOf(session);

		const CommandResult out = session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(100, 50), QPoint(170, 50) }) } });
		TEST_ASSERT(!out.ok);
		TEST_COMPARE(firstCode(out), QString("edit.outsideFrame"));
		TEST_ASSERT(!session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(100, 110), QPoint(100, 120) }) } }).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(100, 50), QPoint(164, 50), QPoint(164, 114) }) } }).ok);
	}

	// edit.paste at a point that puts the copy outside and edit.duplicate (2 grid right and down) at the edge are
	// refused; inside they paste.
	TEST_FUNCTION(pasteAndDuplicateOutsideRefused)
	{
		TEST_START;
		using namespace PageFrameTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(openOnA3(session));
		const Id lamp = placeLamp(session, 163, 60);
		TEST_ASSERT(lamp != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.copy"), { { "elements", ids({ lamp }) } }).ok);
		const QByteArray before = bytesOf(session);

		const CommandResult away = session.run(QStringLiteral("edit.paste"), { { "at", QPoint(300, 40) } });
		TEST_ASSERT(!away.ok);
		TEST_COMPARE(firstCode(away), QString("edit.outsideFrame"));
		const CommandResult duplicate = session.run(QStringLiteral("edit.duplicate"), { { "elements", ids({ lamp }) } });
		TEST_ASSERT(!duplicate.ok);
		TEST_COMPARE(firstCode(duplicate), QString("edit.outsideFrame"));
		TEST_ASSERT(bytesOf(session) == before);

		TEST_ASSERT(session.run(QStringLiteral("edit.paste"), { { "at", QPoint(80, 40) } }).ok);
		const Id inner = placeLamp(session, 100, 80);
		TEST_ASSERT(session.run(QStringLiteral("edit.duplicate"), { { "elements", ids({ inner }) } }).ok);
	}

	// A quarter turn of a lamp next to the left edge puts a pin outside: refused. A wire mirrored about its first
	// point past the left edge: refused. Away from the edge both work.
	TEST_FUNCTION(rotateAndMirrorOutsideRefused)
	{
		TEST_START;
		using namespace PageFrameTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(openOnA3(session));
		// T-218: the frame's left edge is at x = 4 (8 before), so the lamp and the wire start at x = 5 (9 before).
		const Id lamp = placeLamp(session, 5, 60);
		TEST_ASSERT(lamp != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(5, 90), QPoint(9, 90) }) } }).ok);
		const Definition& root = rootOf(session);
		Id wire = 0;
		for (const Wire& candidate : root.sheet(session.context().sheet)->wires())
			if (candidate.points.front() == QPoint(5, 90) || candidate.points.back() == QPoint(5, 90))
				wire = candidate.id();
		TEST_ASSERT(wire != 0);
		const QByteArray before = bytesOf(session);

		const CommandResult turned = session.run(QStringLiteral("edit.rotate"), { { "elements", ids({ lamp }) }, { "steps", 1 } });
		TEST_ASSERT(!turned.ok);
		TEST_COMPARE(firstCode(turned), QString("edit.outsideFrame"));
		const CommandResult mirrored = session.run(QStringLiteral("edit.mirror"), { { "elements", ids({ wire }) } });
		TEST_ASSERT(!mirrored.ok);
		TEST_COMPARE(firstCode(mirrored), QString("edit.outsideFrame"));
		TEST_ASSERT(bytesOf(session) == before);

		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp, wire }) }, { "dx", 40 }, { "dy", 0 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.rotate"), { { "elements", ids({ lamp }) }, { "steps", 1 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.mirror"), { { "elements", ids({ lamp }) } }).ok);
	}

	// On a `none` sheet every one of these edits works well outside where a frame would be.
	TEST_FUNCTION(freeModeUnaffected)
	{
		TEST_START;
		using namespace PageFrameTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		const Id lamp = placeLamp(session, 200, 40);
		TEST_ASSERT(lamp != 0);
		TEST_ASSERT(placeLamp(session, -50, -50) != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp }) }, { "dx", 300 }, { "dy", 0 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(100, 50), QPoint(400, 50) }) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.copy"), { { "elements", ids({ lamp }) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.paste"), { { "at", QPoint(900, 900) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.duplicate"), { { "elements", ids({ lamp }) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.rotate"), { { "elements", ids({ lamp }) }, { "steps", 1 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.mirror"), { { "elements", ids({ lamp }) } }).ok);
	}

	// An older file with a lamp and a wire outside the frame (placed on `none`, then the format set: no refusal, the
	// file round-trips): ERC reports them; other edits work; moving further out is refused, along the edge or inwards
	// is allowed, and so is deleting.
	TEST_FUNCTION(olderElementOutside)
	{
		TEST_START;
		using namespace PageFrameTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		const Id lamp = placeLamp(session, 190, 40);
		TEST_ASSERT(lamp != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(180, 80), QPoint(180, 90) }) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "A3-landscape" } }).ok);

		// Saved and loaded again: nothing moves, the load does not fail.
		const QByteArray saved = bytesOf(session);
		Project reread;
		Diagnostic problem;
		TEST_ASSERT(readProject(saved, reread, problem));
		TEST_ASSERT(writeProject(reread) == saved);
		const QStringList findings = session.run(QStringLiteral("erc.run")).data.toStringList();
		TEST_ASSERT_M(findings.filter(QStringLiteral("erc.outsideFrame")).size() >= 2, findings.join(QStringLiteral("\n")).toStdString());

		// Other edits on the sheet still work, also on the element outside.
		TEST_ASSERT(placeLamp(session, 100, 60) != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.setTag"), { { "device", "H1" }, { "tag", "H9" } }).ok);

		const QByteArray before = bytesOf(session);
		const CommandResult further = session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp }) }, { "dx", 5 }, { "dy", 0 } });
		TEST_ASSERT(!further.ok);
		TEST_COMPARE(firstCode(further), QString("edit.outsideFrame"));
		TEST_ASSERT(bytesOf(session) == before);
		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp }) }, { "dx", 0 }, { "dy", 10 } }).ok);	// along the edge
		TEST_COMPARE(positionOf(session, lamp), QPoint(190, 50));
		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp }) }, { "dx", -10 }, { "dy", 0 } }).ok);	// inwards, still outside
		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp }) }, { "dx", -60 }, { "dy", 0 } }).ok);	// inside now
		TEST_COMPARE(positionOf(session, lamp), QPoint(120, 50));
		TEST_ASSERT(!session.run(QStringLiteral("edit.move"), { { "elements", ids({ lamp }) }, { "dx", 60 }, { "dy", 0 } }).ok);	// not out again

		Id wire = 0;
		for (const Wire& candidate : rootOf(session).sheet(session.context().sheet)->wires())
			if (candidate.points.front().x() == 180)
				wire = candidate.id();
		TEST_ASSERT(wire != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.delete"), { { "element", ids({ wire }) } }).ok);
	}

	// MoveMode on a sheet with paper: the offset stops at the frame (clamped), the preview stays valid and the commit
	// leaves the element on the frame line; on a `none` sheet the offset is taken as it is.
	TEST_FUNCTION(moveModeClampsTheOffset)
	{
		TEST_START;
		using namespace PageFrameTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(openOnA3(session));
		const Id lamp = placeLamp(session, 100, 60);
		TEST_ASSERT(lamp != 0);
		std::unique_ptr<MoveMode> mode = MoveMode::forElements(session.context().project, session.context().block, session.context().sheet, { lamp });
		TEST_ASSERT(mode != nullptr);
		if (!mode)
			return;
		mode->setOffset(QPoint(500, 0));
		TEST_COMPARE(mode->offset(), QPoint(64, 0));
		TEST_ASSERT(mode->clamped());
		TEST_ASSERT(mode->valid());
		mode->setOffset(QPoint(10, 0));
		TEST_ASSERT(!mode->clamped());
		mode->setOffset(QPoint(500, 500));
		TEST_COMPARE(mode->offset(), QPoint(64, 52));	// pin X2 at y = 114, the last grid row inside
		TEST_ASSERT(mode->commit(session, [&session](const QString& id, const QVariantMap& args) { return session.run(id, args).ok; }));
		TEST_COMPARE(positionOf(session, lamp), QPoint(164, 112));

		// A turn at the edge: the lamp lying across x = 164 would leave the frame; the offset pushes it back in, and
		// the commit (moving first) succeeds.
		mode = MoveMode::forElements(session.context().project, session.context().block, session.context().sheet, { lamp });
		TEST_ASSERT(mode != nullptr);
		if (!mode)
			return;
		mode->rotate();
		TEST_ASSERT(mode->valid());
		TEST_COMPARE(mode->offset(), QPoint(-2, 0));
		TEST_ASSERT(mode->commit(session, [&session](const QString& id, const QVariantMap& args) { return session.run(id, args).ok; }));
		TEST_COMPARE(positionOf(session, lamp), QPoint(162, 112));
		TEST_COMPARE(rootOf(session).instance(lamp)->rotation, 90);

		ProjectSession free;
		TEST_ASSERT(free.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		const Id loose = placeLamp(free, 100, 60);
		std::unique_ptr<MoveMode> unclamped = MoveMode::forElements(free.context().project, free.context().block, free.context().sheet, { loose });
		TEST_ASSERT(unclamped != nullptr);
		if (!unclamped)
			return;
		unclamped->setOffset(QPoint(500, 0));
		TEST_COMPARE(unclamped->offset(), QPoint(500, 0));
		TEST_ASSERT(!unclamped->clamped() && unclamped->valid());
	}
};

TEST_INSTANTIATE(TST_pageFrame);
