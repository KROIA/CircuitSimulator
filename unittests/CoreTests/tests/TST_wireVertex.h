// @file TST_wireVertex.h
// @brief Tests of moving one wire point (T-093, T-129): edit.moveWireVertex moves the point of every segment ending
// there; each segment keeps its direction (a free neighbouring corner slides, any other far end gets a bend), a point on
// a pin may be dragged off it, the move is one undo step; and the hit test wireVertexAt.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"

namespace WireVertexTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	inline QVariantList pointList(const std::vector<QPoint>& points)
	{
		QVariantList list;
		for (const QPoint& p : points)
			list.append(QVariant(QVariantList{ p.x(), p.y() }));
		return list;
	}

	inline Id addWire(ProjectSession& session, const std::vector<QPoint>& points)
	{
		return Id(session.run(QStringLiteral("edit.addWire"), { { "points", pointList(points) } }).data.toULongLong());
	}

	inline std::vector<QPoint> pointsOf(const ProjectSession& session, Id wire)
	{
		const Project& project = session.context().project;
		const Definition* block = project.definition(session.context().block);
		const Wire* found = block ? block->wire(wire) : nullptr;
		return found ? found->points : std::vector<QPoint>();
	}

	inline CommandResult moveVertex(ProjectSession& session, Id wire, int vertex, const QPoint& to)
	{
		return session.run(QStringLiteral("edit.moveWireVertex"), { { "wire", qulonglong(wire) }, { "vertex", vertex }, { "to", QVariantList{ to.x(), to.y() } } });
	}

	// The segments of the current sheet with both ends at x >= `fromX` (right of the latch), as "x,y-x,y" with the
	// lesser point first, sorted: the geometry without the ids.
	inline QStringList segmentsRightOf(const ProjectSession& session, int fromX)
	{
		const Definition* block = session.context().project.definition(session.context().block);
		QStringList segments;
		if (!block)
			return segments;
		for (const Wire& wire : block->sheet(session.context().sheet)->wires())
		{
			QPoint a = wire.points.front();
			QPoint b = wire.points.back();
			if (a.x() < fromX || b.x() < fromX)
				continue;
			if (std::make_pair(b.x(), b.y()) < std::make_pair(a.x(), a.y()))
				std::swap(a, b);
			segments.append(QStringLiteral("%1,%2-%3,%4").arg(a.x()).arg(a.y()).arg(b.x()).arg(b.y()));
		}
		segments.sort();
		return segments;
	}

	inline QStringList sorted(QStringList list)
	{
		list.sort();
		return list;
	}
}

class TST_wireVertex : public UnitTest::Test
{
	TEST_CLASS(TST_wireVertex)
public:
	TST_wireVertex()
		: Test("TST_wireVertex")
	{
		ADD_TEST(TST_wireVertex::cornerBetweenEndsGetsBends);
		ADD_TEST(TST_wireVertex::neighbourCornerSlidesJunctionBends);
		ADD_TEST(TST_wireVertex::freeEndMoves);
		ADD_TEST(TST_wireVertex::pointOffAPin);
		ADD_TEST(TST_wireVertex::refusals);
		ADD_TEST(TST_wireVertex::hitTest);
	}

private:
	// An L between two free ends: the corner goes to (46, 4); both segments keep their direction, so each far end gets
	// a bend. The moved segment keeps its id on the piece at the point. One undo step; undo gives the L back; moving the
	// corner back drops the bends again.
	TEST_FUNCTION(cornerBetweenEndsGetsBends)
	{
		TEST_START;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id wire = addWire(session, { { 40, 2 }, { 44, 2 }, { 44, 6 } });
		TEST_ASSERT(wire != 0);
		TEST_ASSERT(pointsOf(session, wire) == (std::vector<QPoint>{ { 40, 2 }, { 44, 2 } }));
		const QStringList before = segmentsRightOf(session, 40);
		const int steps = session.undoStack().count();

		const CommandResult moved = moveVertex(session, wire, 1, { 46, 4 });
		TEST_ASSERT(moved.ok);
		TEST_ASSERT(pointsOf(session, wire) == (std::vector<QPoint>{ { 40, 4 }, { 46, 4 } }));
		TEST_COMPARE(moved.data.toInt(), 1);	// the point's index in the wire now
		TEST_COMPARE(segmentsRightOf(session, 40), sorted({ "40,2-40,4", "40,4-46,4", "46,4-46,6", "44,6-46,6" }));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("edit.moveWireVertex"));

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(segmentsRightOf(session, 40), before);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);

		// Back onto the line of the ends: the bends are free corners, they slide away to nothing.
		TEST_ASSERT(moveVertex(session, wire, 1, { 44, 2 }).ok);
		TEST_COMPARE(segmentsRightOf(session, 40), before);
	}

	// A Z: its first corner moves to (52, 3). The free end before it gets a bend; the free corner after it slides
	// across to (52, 6), so the last segment only gets shorter. The same on a second Z whose second corner is a
	// junction (a wire leaves it downwards): the junction stays put, so that segment gets a bend; all stays one net.
	TEST_FUNCTION(neighbourCornerSlidesJunctionBends)
	{
		TEST_START;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id zed = addWire(session, { { 50, 2 }, { 54, 2 }, { 54, 6 }, { 58, 6 } });
		TEST_ASSERT(zed != 0);
		const int steps = session.undoStack().count();
		TEST_ASSERT(moveVertex(session, zed, 1, { 52, 3 }).ok);
		TEST_COMPARE(segmentsRightOf(session, 50), sorted({ "50,2-50,3", "50,3-52,3", "52,3-52,6", "52,6-58,6" }));
		TEST_COMPARE(session.undoStack().count(), steps + 1);	// all segments in one step

		const Id second = addWire(session, { { 70, 2 }, { 74, 2 }, { 74, 6 }, { 78, 6 } });
		const Id down = addWire(session, { { 74, 6 }, { 74, 10 } });
		TEST_ASSERT(second != 0 && down != 0);
		TEST_ASSERT(moveVertex(session, second, 1, { 72, 3 }).ok);
		TEST_COMPARE(segmentsRightOf(session, 70), sorted({ "70,2-70,3", "70,3-72,3", "72,3-72,6", "72,6-74,6", "74,6-78,6", "74,6-74,10" }));
		TEST_ASSERT(pointsOf(session, down) == (std::vector<QPoint>{ { 74, 6 }, { 74, 10 } }));

		const Definition* block = session.context().project.definition(session.context().block);
		bool joined = false;
		for (const Net& net : block->nets(session.context().project))
			joined = joined || (std::count(net.wires.begin(), net.wires.end(), second) && std::count(net.wires.begin(), net.wires.end(), down));
		TEST_ASSERT(joined);
	}

	// A free end moves; the segment keeps its direction and its far end gets a bend. The other segment ending on that
	// point moves its end along in the same way: both stay connected.
	TEST_FUNCTION(freeEndMoves)
	{
		TEST_START;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id wire = addWire(session, { { 60, 2 }, { 64, 2 } });
		const Id onward = addWire(session, { { 64, 2 }, { 64, -2 } });
		TEST_ASSERT(wire != 0 && onward != 0);
		const CommandResult moved = moveVertex(session, wire, 1, { 66, 4 });
		TEST_ASSERT(moved.ok);
		TEST_COMPARE(moved.data.toInt(), 1);
		TEST_ASSERT(pointsOf(session, wire) == (std::vector<QPoint>{ { 60, 4 }, { 66, 4 } }));
		TEST_ASSERT(pointsOf(session, onward) == (std::vector<QPoint>{ { 66, 4 }, { 66, -2 } }));
		TEST_COMPARE(segmentsRightOf(session, 60), sorted({ "60,2-60,4", "60,4-66,4", "66,-2-66,4", "64,-2-66,-2" }));
	}

	// A point on a pin may be dragged off it (T-129, user decision 6): the wire no longer reaches the pin. Wire 24 runs
	// from the rail junction (8, 4) to S1's upper pin (8, 5); its pin end goes to (10, 6), the rail end gets a bend that
	// runs along the rail, so the wire now leaves the rail at (10, 4).
	TEST_FUNCTION(pointOffAPin)
	{
		TEST_START;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(pointsOf(session, 24) == (std::vector<QPoint>{ { 8, 4 }, { 8, 5 } }));
		const CommandResult moved = moveVertex(session, 24, 1, { 10, 6 });
		TEST_ASSERT(moved.ok);
		TEST_ASSERT(pointsOf(session, 24) == (std::vector<QPoint>{ { 10, 4 }, { 10, 6 } }));
		const Definition* block = session.context().project.definition(session.context().block);
		for (const Wire& wire : block->sheet(session.context().sheet)->wires())
			TEST_ASSERT(wire.points.front() != QPoint(8, 5) && wire.points.back() != QPoint(8, 5));
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(pointsOf(session, 24) == (std::vector<QPoint>{ { 8, 4 }, { 8, 5 } }));
	}

	// An index out of range and an unknown wire are refused, and so is a move that leaves no segment at the point;
	// nothing changes and no undo step is added.
	TEST_FUNCTION(refusals)
	{
		TEST_START;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QByteArray bytes = writeProject(session.context().project);

		const CommandResult badIndex = moveVertex(session, 24, 2, { 10, 6 });
		TEST_COMPARE(firstCode(badIndex), QString("edit.badWireVertex"));
		TEST_ASSERT(badIndex.diagnostics.front().arguments == (QStringList{ "24", "2" }));
		TEST_COMPARE(firstCode(moveVertex(session, 9999, 0, { 10, 6 })), QString("edit.unknownElement"));
		TEST_COMPARE(firstCode(moveVertex(session, 2, 0, { 10, 6 })), QString("edit.unknownElement"));	// an instance
		TEST_ASSERT(writeProject(session.context().project) == bytes);
		TEST_COMPARE(session.undoStack().count(), 0);

		// A lone segment's end onto its other end: nothing would be left there.
		const Id lone = addWire(session, { { 60, 2 }, { 64, 2 } });
		TEST_ASSERT(lone != 0);
		const QByteArray drawn = writeProject(session.context().project);
		TEST_COMPARE(firstCode(moveVertex(session, lone, 1, { 60, 2 })), QString("edit.wireTooShort"));
		TEST_ASSERT(writeProject(session.context().project) == drawn);
		TEST_COMPARE(session.undoStack().count(), 1);
	}

	// The corner of a drawn L is the end of both segments; the hit test finds it, and the far end of the second one.
	TEST_FUNCTION(hitTest)
	{
		TEST_START;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id wire = addWire(session, { { 40, 2 }, { 44, 2 }, { 44, 6 } });
		const Definition* block = session.context().project.definition(session.context().block);
		TEST_ASSERT(block != nullptr);
		if (!block)
			return;
		const Id sheet = session.context().sheet;
		Id second = 0;
		for (const Wire& w : block->sheet(sheet)->wires())
			if (w.points == std::vector<QPoint>{ { 44, 2 }, { 44, 6 } })
				second = w.id();
		TEST_ASSERT(wire != 0 && second != 0);
		const std::optional<WireVertexHit> corner = wireVertexAt(*block, sheet, QPointF(44.2, 1.9));
		TEST_ASSERT(corner && corner->position == QPoint(44, 2)
					&& ((corner->wire == wire && corner->index == 1) || (corner->wire == second && corner->index == 0)));
		const std::optional<WireVertexHit> end = wireVertexAt(*block, sheet, QPointF(44, 5.8));
		TEST_ASSERT(end && end->wire == second && end->index == 1);
		TEST_ASSERT(!wireVertexAt(*block, sheet, QPointF(42, 2)).has_value());	// inside a segment
		TEST_ASSERT(!wireVertexAt(*block, sheet, QPointF(44.5, 2)).has_value());	// beyond the tolerance
		TEST_ASSERT(wireVertexAt(*block, sheet, QPointF(44.5, 2), 0.6).has_value());
	}
};

TEST_INSTANTIATE(TST_wireVertex);
