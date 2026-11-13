// @file TST_wireVertex.h
// @brief Tests of moving one wire vertex (T-093): edit.moveWireVertex keeps the wire orthogonal (a neighbouring corner
// slides, a neighbouring end gets a bend), takes attached wire ends along, refuses a vertex on a pin, is one undo step;
// and the hit test wireVertexAt.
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
}

class TST_wireVertex : public UnitTest::Test
{
	TEST_CLASS(TST_wireVertex)
public:
	TST_wireVertex()
		: Test("TST_wireVertex")
	{
		ADD_TEST(TST_wireVertex::cornerBetweenEndsGetsBends);
		ADD_TEST(TST_wireVertex::neighbourCornerSlidesAndEndsFollow);
		ADD_TEST(TST_wireVertex::freeEndMoves);
		ADD_TEST(TST_wireVertex::refusals);
		ADD_TEST(TST_wireVertex::hitTest);
	}

private:
	// An L between two free ends: the corner goes to (46, 4); both segments keep their direction, so each end gets a
	// bend. One undo step; undo gives the L back.
	TEST_FUNCTION(cornerBetweenEndsGetsBends)
	{
		TEST_START;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id wire = addWire(session, { { 40, 2 }, { 44, 2 }, { 44, 6 } });
		TEST_ASSERT(wire != 0);
		const int steps = session.undoStack().count();

		const CommandResult moved = moveVertex(session, wire, 1, { 46, 4 });
		TEST_ASSERT(moved.ok);
		TEST_COMPARE(moved.data.toInt(), 2);	// the corner's index now
		TEST_ASSERT(pointsOf(session, wire) == (std::vector<QPoint>{ { 40, 2 }, { 40, 4 }, { 46, 4 }, { 46, 6 }, { 44, 6 } }));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("edit.moveWireVertex"));

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(pointsOf(session, wire) == (std::vector<QPoint>{ { 40, 2 }, { 44, 2 }, { 44, 6 } }));
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(pointsOf(session, wire).size(), std::size_t(5));

		// Back onto the line of an end: the bend and the straight-through corner are dropped.
		TEST_ASSERT(moveVertex(session, wire, 2, { 44, 2 }).ok);
		TEST_ASSERT(pointsOf(session, wire) == (std::vector<QPoint>{ { 40, 2 }, { 44, 2 }, { 44, 6 } }));
	}

	// A Z: the first corner moves to (52, 3). The end before it gets a bend; the corner after it slides across to
	// (52, 6), so the last segment only gets shorter. A wire ending on that corner goes along with it, one ending
	// inside the first segment (a T) goes across with that segment; both stay connected.
	TEST_FUNCTION(neighbourCornerSlidesAndEndsFollow)
	{
		TEST_START;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id zed = addWire(session, { { 50, 2 }, { 54, 2 }, { 54, 6 }, { 58, 6 } });
		const Id down = addWire(session, { { 54, 6 }, { 54, 10 } });
		const Id tee = addWire(session, { { 52, -2 }, { 52, 2 } });
		TEST_ASSERT(zed != 0 && down != 0 && tee != 0);
		const int steps = session.undoStack().count();

		const CommandResult moved = moveVertex(session, zed, 1, { 52, 3 });
		TEST_ASSERT(moved.ok);
		TEST_COMPARE(moved.data.toInt(), 2);
		TEST_ASSERT(pointsOf(session, zed) == (std::vector<QPoint>{ { 50, 2 }, { 50, 3 }, { 52, 3 }, { 52, 6 }, { 58, 6 } }));
		TEST_ASSERT(pointsOf(session, down) == (std::vector<QPoint>{ { 52, 6 }, { 52, 10 }, { 54, 10 } }));
		TEST_ASSERT(pointsOf(session, tee) == (std::vector<QPoint>{ { 52, -2 }, { 52, 3 } }));
		TEST_COMPARE(session.undoStack().count(), steps + 1);	// all wires in one step

		// The nets: the three wires are still one.
		const Definition* block = session.context().project.definition(session.context().block);
		bool joined = false;
		for (const Net& net : block->nets(session.context().project))
			joined = joined || (std::count(net.wires.begin(), net.wires.end(), zed) && std::count(net.wires.begin(), net.wires.end(), down)
								&& std::count(net.wires.begin(), net.wires.end(), tee));
		TEST_ASSERT(joined);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(pointsOf(session, down) == (std::vector<QPoint>{ { 54, 6 }, { 54, 10 } }));
		TEST_ASSERT(pointsOf(session, tee) == (std::vector<QPoint>{ { 52, -2 }, { 52, 2 } }));
	}

	// A free end (not on a pin) moves; the other end stays and the wire bends to stay orthogonal. Another wire
	// ending on the moved end goes along.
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
		TEST_COMPARE(moved.data.toInt(), 2);
		TEST_ASSERT(pointsOf(session, wire) == (std::vector<QPoint>{ { 60, 2 }, { 60, 4 }, { 66, 4 } }));
		TEST_ASSERT(pointsOf(session, onward).front() == QPoint(66, 4));
		TEST_ASSERT(pointsOf(session, onward).back() == QPoint(64, -2));
	}

	// A vertex on a pin stays (D: the wire's connection to the part; move the part instead), an index out of range and
	// an unknown wire are refused; nothing changes and no undo step is added.
	TEST_FUNCTION(refusals)
	{
		TEST_START;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		// Wire 24 runs from the rail (8, 4) to S1's upper pin (8, 5).
		const std::vector<QPoint> before = pointsOf(session, 24);
		TEST_ASSERT(before == (std::vector<QPoint>{ { 8, 4 }, { 8, 5 } }));
		const QByteArray bytes = writeProject(session.context().project);

		const CommandResult onPin = moveVertex(session, 24, 1, { 10, 6 });
		TEST_ASSERT(!onPin.ok);
		TEST_COMPARE(firstCode(onPin), QString("edit.wireVertexOnPin"));
		TEST_ASSERT(onPin.diagnostics.front().arguments == (QStringList{ "24", "1" }));
		const CommandResult badIndex = moveVertex(session, 24, 2, { 10, 6 });
		TEST_COMPARE(firstCode(badIndex), QString("edit.badWireVertex"));
		TEST_COMPARE(firstCode(moveVertex(session, 9999, 0, { 10, 6 })), QString("edit.unknownElement"));
		TEST_COMPARE(firstCode(moveVertex(session, 2, 0, { 10, 6 })), QString("edit.unknownElement"));	// an instance
		TEST_ASSERT(writeProject(session.context().project) == bytes);
		TEST_COMPARE(session.undoStack().count(), 0);

		// The free end on the rail moves; the pin end does not.
		TEST_ASSERT(moveVertex(session, 24, 0, { 6, 4 }).ok);
		TEST_ASSERT(pointsOf(session, 24).back() == QPoint(8, 5));
	}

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
		const std::optional<WireVertexHit> corner = wireVertexAt(*block, sheet, QPointF(44.2, 1.9));
		TEST_ASSERT(corner && corner->wire == wire && corner->index == 1 && corner->position == QPoint(44, 2));
		const std::optional<WireVertexHit> end = wireVertexAt(*block, sheet, QPointF(44, 5.8));
		TEST_ASSERT(end && end->wire == wire && end->index == 2);
		TEST_ASSERT(!wireVertexAt(*block, sheet, QPointF(42, 2)).has_value());	// inside a segment
		TEST_ASSERT(!wireVertexAt(*block, sheet, QPointF(44.5, 2)).has_value());	// beyond the tolerance
		TEST_ASSERT(wireVertexAt(*block, sheet, QPointF(44.5, 2), 0.6).has_value());
	}
};

TEST_INSTANTIATE(TST_wireVertex);
