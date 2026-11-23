// @file TST_wireOverlap.h
// @brief Tests of a wire drawn over an existing wire (T-131): the overlap is never stored twice. A wire that lies fully
// on existing wire changes nothing (no segment, no junction dot, no undo step), a partial overlap keeps only the part
// that sticks out and joins like an extension, an overlap across a junction or a pin keeps those connections, and
// undo restores the bytes.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_edit.h"
#include "tests/TST_library.h"
#include "tests/TST_wireSegments.h"
#include "tests/TST_wireVertex.h"
#include <QTemporaryDir>

namespace WireOverlapTestHelpers
{
	using namespace CircuitSimulator;

	// A sheet with a plain wire (0,0)-(10,0); a T at (4,10): (0,10)-(4,10), (4,10)-(8,10) and (4,10)-(4,14); and a coil
	// at (20,0) whose pin (20,2) sits where (16,2)-(20,2) meets (20,2)-(24,2).
	inline EditTestHelpers::Circuit fixture()
	{
		using namespace ModelTestHelpers;
		using WireSegmentsTestHelpers::rawWire;

		EditTestHelpers::Circuit c = EditTestHelpers::relayCircuit();
		Definition& block = *c.project.definition(c.root);
		rawWire(block, c.sheet, { { 0, 0 }, { 10, 0 } });
		rawWire(block, c.sheet, { { 0, 10 }, { 4, 10 } });
		rawWire(block, c.sheet, { { 4, 10 }, { 8, 10 } });
		rawWire(block, c.sheet, { { 4, 10 }, { 4, 14 } });
		block.addInstance(c.sheet, instanceOf(c.coil, 20, 0));
		rawWire(block, c.sheet, { { 16, 2 }, { 20, 2 } });
		rawWire(block, c.sheet, { { 20, 2 }, { 24, 2 } });
		return c;
	}

	// The fixture, saved and opened in `session`.
	inline bool openFixture(ProjectSession& session, const QTemporaryDir& dir, EditTestHelpers::Circuit& c)
	{
		c = fixture();
		const QString path = dir.filePath(QStringLiteral("overlap.csim"));
		Diagnostic error;
		if (!saveProject(path, c.project, error, false))
			return false;
		return session.run(QStringLiteral("file.open"), { { "path", path } }).ok && session.context().block == c.root;
	}

	// Whether the pin (20,2) of the fixture's coil is on one net with both wires that end on it, the right one ending
	// at x = `rightEnd`.
	inline bool pinConnected(const Project& project, const Definition& block, const EditTestHelpers::Circuit& c, int rightEnd = 24)
	{
		const Id instance = block.sheet(c.sheet)->instances().front().id();
		const Id left = WireSegmentsTestHelpers::wireAt(block, c.sheet, { 16, 2 }, { 20, 2 });
		const Id right = WireSegmentsTestHelpers::wireAt(block, c.sheet, { 20, 2 }, { rightEnd, 2 });
		for (const Net& net : block.nets(project))
			if (std::count(net.pins.begin(), net.pins.end(), PinRef{ instance, c.coilPins[1] }))
				return left != 0 && right != 0 && std::count(net.wires.begin(), net.wires.end(), left) == 1 && std::count(net.wires.begin(), net.wires.end(), right) == 1;
		return false;
	}

	inline const Definition& blockOf(const ProjectSession& session)
	{
		return *session.context().project.definition(session.context().block);
	}

	inline QStringList segments(const ProjectSession& session)
	{
		return WireSegmentsTestHelpers::segmentsOf(blockOf(session), session.context().sheet);
	}

	inline std::vector<QPoint> dots(const ProjectSession& session)
	{
		const std::shared_ptr<const std::vector<QPoint>> found = junctionDots(session.context().project, blockOf(session), session.context().sheet);
		std::vector<QPoint> result = found ? *found : std::vector<QPoint>();
		std::sort(result.begin(), result.end(), [](const QPoint& a, const QPoint& b) { return std::make_pair(a.x(), a.y()) < std::make_pair(b.x(), b.y()); });
		return result;
	}

	// The fixture's segments, untouched.
	inline QStringList fixtureSegments()
	{
		return WireVertexTestHelpers::sorted({ "0,0-10,0", "0,10-4,10", "4,10-8,10", "4,10-4,14", "16,2-20,2", "20,2-24,2" });
	}
}

class TST_wireOverlap : public UnitTest::Test
{
	TEST_CLASS(TST_wireOverlap)
public:
	TST_wireOverlap()
		: Test("TST_wireOverlap")
	{
		ADD_TEST(TST_wireOverlap::normalizeKeepsOverlapOnce);
		ADD_TEST(TST_wireOverlap::fullOverlapAddsNothing);
		ADD_TEST(TST_wireOverlap::partialOverlapKeepsTheRest);
		ADD_TEST(TST_wireOverlap::extensionJoins);
		ADD_TEST(TST_wireOverlap::overlapAcrossJunctionAndPin);
		ADD_TEST(TST_wireOverlap::undoRestoresBytes);
	}

private:
	// Whatever edit adds a wire over existing ones (normalizeWires runs after each), the overlap is stored once: fully
	// over a plain wire, a T junction or a pin it leaves the sheet as it was; partly over, only the part that sticks out
	// stays, joined to the existing wire.
	TEST_FUNCTION(normalizeKeepsOverlapOnce)
	{
		TEST_START;
		using namespace WireOverlapTestHelpers;
		using namespace WireSegmentsTestHelpers;
		using WireVertexTestHelpers::sorted;

		EditTestHelpers::Circuit c = fixture();
		Definition& block = *c.project.definition(c.root);
		TEST_ASSERT(!normalizeWires(c.project, block, c.sheet));
		const Id plain = wireAt(block, c.sheet, { 0, 0 }, { 10, 0 });
		rawWire(block, c.sheet, { { 2, 0 }, { 8, 0 } });
		rawWire(block, c.sheet, { { 10, 0 }, { 0, 0 } });
		rawWire(block, c.sheet, { { 2, 10 }, { 6, 10 } });
		rawWire(block, c.sheet, { { 18, 2 }, { 22, 2 } });
		TEST_ASSERT(normalizeWires(c.project, block, c.sheet));
		TEST_COMPARE(segmentsOf(block, c.sheet), fixtureSegments());
		TEST_ASSERT(block.wire(plain)->points == (std::vector<QPoint>{ { 0, 0 }, { 10, 0 } }));
		TEST_ASSERT(pinConnected(c.project, block, c));

		rawWire(block, c.sheet, { { 6, 0 }, { 14, 0 } });
		rawWire(block, c.sheet, { { 18, 2 }, { 28, 2 } });
		TEST_ASSERT(normalizeWires(c.project, block, c.sheet));
		TEST_ASSERT(block.wire(plain)->points == (std::vector<QPoint>{ { 0, 0 }, { 14, 0 } }));
		QStringList expected = fixtureSegments();
		expected.replace(expected.indexOf("0,0-10,0"), "0,0-14,0");
		expected.replace(expected.indexOf("20,2-24,2"), "20,2-28,2");
		TEST_COMPARE(segmentsOf(block, c.sheet), sorted(expected));
		TEST_ASSERT(pinConnected(c.project, block, c, 28));
	}

	// A wire fully on an existing one (inside it, the same, reversed, or as a chain that doubles back along it) adds no
	// segment, no junction dot and no undo step; the result is the existing wire's id.
	TEST_FUNCTION(fullOverlapAddsNothing)
	{
		TEST_START;
		using namespace WireOverlapTestHelpers;
		using namespace WireVertexTestHelpers;
		using WireSegmentsTestHelpers::wireAt;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		EditTestHelpers::Circuit c;
		TEST_ASSERT(openFixture(session, dir, c));
		const std::vector<QPoint> initialDots = dots(session);	// the T at (4,10), the pin between two wire ends at (20,2)
		TEST_ASSERT(initialDots == (std::vector<QPoint>{ { 4, 10 }, { 20, 2 } }));
		const QByteArray before = writeProject(session.context().project);
		const Id existing = wireAt(blockOf(session), c.sheet, { 0, 0 }, { 10, 0 });
		TEST_ASSERT(existing != 0);
		TEST_ASSERT(dots(session) == initialDots);

		const std::vector<std::vector<QPoint>> drawn = { { { 2, 0 }, { 8, 0 } }, { { 0, 0 }, { 10, 0 } }, { { 10, 0 }, { 0, 0 } }, { { 3, 0 }, { 9, 0 }, { 1, 0 } } };
		for (const std::vector<QPoint>& points : drawn)
		{
			const CommandResult result = session.run(QStringLiteral("edit.addWire"), { { "points", pointList(points) } });
			TEST_ASSERT(result.ok);
			TEST_COMPARE(Id(result.data.toULongLong()), existing);
			TEST_COMPARE(segments(session), fixtureSegments());
			TEST_ASSERT(dots(session) == initialDots);
			TEST_COMPARE(session.undoStack().count(), 0);
			TEST_ASSERT(session.isClean());
			TEST_ASSERT(writeProject(session.context().project) == before);
		}
	}

	// A wire that overlaps the end of an existing one keeps only the part that sticks out, joined at the end of the
	// overlap: the collinear pieces become one segment, as an extension does; a chain that turns there keeps its corner.
	TEST_FUNCTION(partialOverlapKeepsTheRest)
	{
		TEST_START;
		using namespace WireOverlapTestHelpers;
		using namespace WireVertexTestHelpers;
		using WireSegmentsTestHelpers::wireAt;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		{
			ProjectSession session;
			EditTestHelpers::Circuit c;
			TEST_ASSERT(openFixture(session, dir, c));
		const std::vector<QPoint> initialDots = dots(session);	// the T at (4,10), the pin between two wire ends at (20,2)
		TEST_ASSERT(initialDots == (std::vector<QPoint>{ { 4, 10 }, { 20, 2 } }));
			const Id existing = wireAt(blockOf(session), c.sheet, { 0, 0 }, { 10, 0 });
			TEST_COMPARE(addWire(session, { { 6, 0 }, { 14, 0 } }), existing);
			TEST_ASSERT(blockOf(session).wire(existing)->points == (std::vector<QPoint>{ { 0, 0 }, { 14, 0 } }));
			QStringList expected = fixtureSegments();
			expected.replace(expected.indexOf("0,0-10,0"), "0,0-14,0");
			TEST_COMPARE(segments(session), sorted(expected));
			TEST_ASSERT(dots(session) == initialDots);
			TEST_COMPARE(session.undoStack().count(), 1);

			// Sticking out at the start, and both ends at once.
			TEST_COMPARE(addWire(session, { { 4, 0 }, { -3, 0 } }), existing);
			TEST_ASSERT(blockOf(session).wire(existing)->points == (std::vector<QPoint>{ { -3, 0 }, { 14, 0 } }));
			TEST_ASSERT(addWire(session, { { -5, 0 }, { 16, 0 } }) != 0);
			TEST_ASSERT(blockOf(session).wire(existing)->points == (std::vector<QPoint>{ { -5, 0 }, { 16, 0 } }));
			TEST_COMPARE(segments(session).size(), qsizetype(6));
		}
		{
			ProjectSession session;
			EditTestHelpers::Circuit c;
			TEST_ASSERT(openFixture(session, dir, c));
		const std::vector<QPoint> initialDots = dots(session);	// the T at (4,10), the pin between two wire ends at (20,2)
		TEST_ASSERT(initialDots == (std::vector<QPoint>{ { 4, 10 }, { 20, 2 } }));
			const Id corner = addWire(session, { { 6, 0 }, { 10, 0 }, { 10, 4 } });
			TEST_ASSERT(corner != 0);
			QStringList expected = fixtureSegments();
			expected.append("10,0-10,4");
			TEST_COMPARE(segments(session), sorted(expected));
			TEST_ASSERT(dots(session) == initialDots);
		}
	}

	// A wire that starts where an existing one ends and goes on in the same direction makes one continuous segment
	// with the existing id; no dot.
	TEST_FUNCTION(extensionJoins)
	{
		TEST_START;
		using namespace WireOverlapTestHelpers;
		using namespace WireVertexTestHelpers;
		using WireSegmentsTestHelpers::wireAt;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		EditTestHelpers::Circuit c;
		TEST_ASSERT(openFixture(session, dir, c));
		const std::vector<QPoint> initialDots = dots(session);	// the T at (4,10), the pin between two wire ends at (20,2)
		TEST_ASSERT(initialDots == (std::vector<QPoint>{ { 4, 10 }, { 20, 2 } }));
		const Id existing = wireAt(blockOf(session), c.sheet, { 0, 0 }, { 10, 0 });
		TEST_COMPARE(addWire(session, { { 10, 0 }, { 14, 0 } }), existing);
		TEST_ASSERT(blockOf(session).wire(existing)->points == (std::vector<QPoint>{ { 0, 0 }, { 14, 0 } }));
		TEST_COMPARE(addWire(session, { { -4, 0 }, { 0, 0 } }), existing);
		TEST_ASSERT(blockOf(session).wire(existing)->points == (std::vector<QPoint>{ { -4, 0 }, { 14, 0 } }));
		TEST_COMPARE(segments(session).size(), qsizetype(6));
		TEST_ASSERT(dots(session) == initialDots);
	}

	// An overlap across a T junction or a pin on the existing wire adds nothing: the T keeps its dot, the pin stays
	// connected to both wires that end on it, and no segment is doubled. A partial overlap across them keeps them too.
	TEST_FUNCTION(overlapAcrossJunctionAndPin)
	{
		TEST_START;
		using namespace WireOverlapTestHelpers;
		using namespace WireVertexTestHelpers;
		using WireSegmentsTestHelpers::wireAt;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		EditTestHelpers::Circuit c;
		TEST_ASSERT(openFixture(session, dir, c));
		const std::vector<QPoint> initialDots = dots(session);	// the T at (4,10), the pin between two wire ends at (20,2)
		TEST_ASSERT(initialDots == (std::vector<QPoint>{ { 4, 10 }, { 20, 2 } }));
		const QByteArray before = writeProject(session.context().project);
		const auto connected = [&](int rightEnd = 24) { return pinConnected(session.context().project, blockOf(session), c, rightEnd); };
		TEST_ASSERT(connected());

		TEST_ASSERT(addWire(session, { { 2, 10 }, { 6, 10 } }) != 0);
		TEST_ASSERT(addWire(session, { { 18, 2 }, { 22, 2 } }) != 0);
		TEST_ASSERT(addWire(session, { { 16, 2 }, { 24, 2 } }) != 0);
		TEST_COMPARE(segments(session), fixtureSegments());
		TEST_ASSERT(dots(session) == initialDots);
		TEST_ASSERT(connected());
		TEST_COMPARE(session.undoStack().count(), 0);
		TEST_ASSERT(writeProject(session.context().project) == before);

		// Partly over: only the part beyond the existing wire is added.
		TEST_ASSERT(addWire(session, { { 18, 2 }, { 28, 2 } }) != 0);
		TEST_ASSERT(addWire(session, { { 6, 10 }, { -2, 10 } }) != 0);
		QStringList expected = fixtureSegments();
		expected.replace(expected.indexOf("20,2-24,2"), "20,2-28,2");
		expected.replace(expected.indexOf("0,10-4,10"), "-2,10-4,10");
		TEST_COMPARE(segments(session), sorted(expected));
		TEST_ASSERT(dots(session) == initialDots);
		TEST_ASSERT(connected(28));

		// The latch's rail (2,4)-(30,4), split at its junctions: drawn over across them, between them and from junction
		// to junction, nothing changes.
		ProjectSession latch;
		TEST_ASSERT(latch.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kLatchPath } }).ok);
		const QByteArray latchBefore = writeProject(latch.context().project);
		for (const std::vector<QPoint>& points : std::vector<std::vector<QPoint>>{ { { 10, 4 }, { 16, 4 } }, { { 8, 4 }, { 24, 4 } }, { { 4, 4 }, { 29, 4 } }, { { 30, 4 }, { 2, 4 } } })
			TEST_ASSERT(addWire(latch, points) != 0);
		TEST_COMPARE(latch.undoStack().count(), 0);
		TEST_ASSERT(writeProject(latch.context().project) == latchBefore);
	}

	// Undo of a partial overlap and of an extension gives the bytes from before; redo the bytes after.
	TEST_FUNCTION(undoRestoresBytes)
	{
		TEST_START;
		using namespace WireOverlapTestHelpers;
		using namespace WireVertexTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		EditTestHelpers::Circuit c;
		TEST_ASSERT(openFixture(session, dir, c));
		const std::vector<QPoint> initialDots = dots(session);	// the T at (4,10), the pin between two wire ends at (20,2)
		TEST_ASSERT(initialDots == (std::vector<QPoint>{ { 4, 10 }, { 20, 2 } }));
		const QByteArray before = writeProject(session.context().project);
		TEST_ASSERT(addWire(session, { { 6, 0 }, { 14, 0 } }) != 0);
		const QByteArray partial = writeProject(session.context().project);
		TEST_ASSERT(addWire(session, { { 18, 2 }, { 28, 2 } }) != 0);
		const QByteArray across = writeProject(session.context().project);
		TEST_COMPARE(session.undoStack().count(), 2);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(writeProject(session.context().project) == partial);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(writeProject(session.context().project) == before);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(writeProject(session.context().project) == across);
	}
};

TEST_INSTANTIATE(TST_wireOverlap);
