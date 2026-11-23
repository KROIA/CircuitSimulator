// @file TST_wireSegments.h
// @brief Tests of wires as 2-point segments (T-129): normalizeWires (split, drop zero length, break at ends, merge
// collinear unless something sits at the shared point, crossings stay apart, deterministic ids), the loader
// normalizing without marking the document modified, edit.addWire with a whole chain, delete, the KiCad drag of
// edit.move and its detached form, moving a point, edit.selectConnection, sheetNet (T-132), and the examples keeping
// their nets.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_compile.h"
#include "tests/TST_edit.h"
#include "tests/TST_editOperations.h"
#include "tests/TST_labelCompile.h"
#include "tests/TST_library.h"
#include "tests/TST_wireVertex.h"
#include <QTemporaryDir>

namespace WireSegmentsTestHelpers
{
	using namespace CircuitSimulator;

	// The wires of a sheet as "x,y-x,y" (lesser point first; a polyline lists all its points), sorted: the geometry
	// without the ids. Only wires with every point at x >= `fromX`.
	inline QStringList segmentsOf(const Definition& block, Id sheet, int fromX = std::numeric_limits<int>::min())
	{
		QStringList segments;
		for (const Wire& wire : block.sheet(sheet)->wires())
		{
			std::vector<QPoint> points = wire.points;
			if (std::any_of(points.begin(), points.end(), [fromX](const QPoint& p) { return p.x() < fromX; }))
				continue;
			if (std::make_pair(points.back().x(), points.back().y()) < std::make_pair(points.front().x(), points.front().y()))
				std::reverse(points.begin(), points.end());
			QStringList text;
			for (const QPoint& p : points)
				text.append(QStringLiteral("%1,%2").arg(p.x()).arg(p.y()));
			segments.append(text.join('-'));
		}
		segments.sort();
		return segments;
	}

	using WireVertexTestHelpers::sorted;

	inline Id wireAt(const Definition& block, Id sheet, const QPoint& a, const QPoint& b)
	{
		for (const Wire& wire : block.sheet(sheet)->wires())
			if (wire.points.size() == 2 && ((wire.points[0] == a && wire.points[1] == b) || (wire.points[0] == b && wire.points[1] == a)))
				return wire.id();
		return 0;
	}

	inline Id rawWire(Definition& block, Id sheet, const std::vector<QPoint>& points)
	{
		Wire wire;
		wire.points = points;
		return block.addWire(sheet, wire);
	}

	// Whether `p` lies on the wire (its ends included).
	inline bool touches(const Wire& wire, const QPoint& p)
	{
		for (std::size_t k = 0; k + 1 < wire.points.size(); ++k)
		{
			const QPoint a = wire.points[k];
			const QPoint b = wire.points[k + 1];
			if ((a.x() == b.x() && p.x() == a.x() && p.y() >= std::min(a.y(), b.y()) && p.y() <= std::max(a.y(), b.y()))
				|| (a.y() == b.y() && p.y() == a.y() && p.x() >= std::min(a.x(), b.x()) && p.x() <= std::max(a.x(), b.x())))
				return true;
		}
		return false;
	}

	// The same project with every wire cut into pieces of one grid step, except where another wire crosses: not in
	// segment form, the same connections.
	inline Project unitPieces(Project project)
	{
		std::vector<QUuid> ids;
		for (const auto& entry : project.definitions())
			ids.push_back(entry.first);
		for (const QUuid& id : ids)
		{
			Definition& block = *project.definition(id);
			for (const Sheet& sheet : std::vector<Sheet>(block.sheets()))
			{
				std::set<std::pair<int, int>> taken;	// pins and labels: a cut there would keep the wire apart
				for (const Instance& instance : sheet.instances())
					if (const Definition* definition = project.definition(instance.definition))
						for (const PinDecl& pin : definition->pins())
							taken.insert({ instance.pinPosition(pin).x(), instance.pinPosition(pin).y() });
				for (const Label& label : sheet.labels())
					taken.insert({ label.position.x(), label.position.y() });
				for (const Wire& wire : sheet.wires())
				{
					std::vector<QPoint> steps;
					for (std::size_t k = 0; k + 1 < wire.points.size(); ++k)
					{
						const QPoint a = wire.points[k];
						const QPoint b = wire.points[k + 1];
						const QPoint step((b.x() > a.x()) - (b.x() < a.x()), (b.y() > a.y()) - (b.y() < a.y()));
						for (QPoint p = a; p != b; p += step)
							if (p == a || (!taken.count({ p.x(), p.y() })
										   && std::none_of(sheet.wires().begin(), sheet.wires().end(), [&](const Wire& other) { return other.id() != wire.id() && touches(other, p); })))
								steps.push_back(p);
					}
					steps.push_back(wire.points.back());
					steps.erase(std::unique(steps.begin(), steps.end()), steps.end());
					if (steps.size() < 2)
						continue;
					block.wire(wire.id())->points = { steps[0], steps[1] };
					for (std::size_t k = 2; k < steps.size(); ++k)
						rawWire(block, sheet.id(), { steps[k - 1], steps[k] });
				}
			}
		}
		return project;
	}

	inline QVariantList idList(const std::vector<Id>& ids)
	{
		QVariantList list;
		for (Id id : ids)
			list.append(qulonglong(id));
		return list;
	}
}

class TST_wireSegments : public UnitTest::Test
{
	TEST_CLASS(TST_wireSegments)
public:
	TST_wireSegments()
		: Test("TST_wireSegments")
	{
		ADD_TEST(TST_wireSegments::splitAndDrop);
		ADD_TEST(TST_wireSegments::mergeAndNoMerge);
		ADD_TEST(TST_wireSegments::crossingsStayApart);
		ADD_TEST(TST_wireSegments::deterministic);
		ADD_TEST(TST_wireSegments::loadNormalizesAndRoundTrips);
		ADD_TEST(TST_wireSegments::addWireBreaksAndDots);
		ADD_TEST(TST_wireSegments::deleteMiddleSegment);
		ADD_TEST(TST_wireSegments::dragKeepsConnections);
		ADD_TEST(TST_wireSegments::detachedMove);
		ADD_TEST(TST_wireSegments::labelsRideAndWiresFollow);
		ADD_TEST(TST_wireSegments::pointMoveOffAPin);
		ADD_TEST(TST_wireSegments::selectConnection);
		ADD_TEST(TST_wireSegments::sheetNetOfWirePinAndLabel);
		ADD_TEST(TST_wireSegments::examplesKeepTheirNets);
	}

private:
	// A polyline becomes segments, the first keeping the id and the others numbered from the counter in order; zero
	// length segments and repeated points go; a segment that another one ends inside is broken there.
	TEST_FUNCTION(splitAndDrop)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace EditTestHelpers;

		Circuit c = relayCircuit();
		Definition& block = *c.project.definition(c.root);
		const Id polyline = rawWire(block, c.sheet, { { 0, 0 }, { 4, 0 }, { 4, 0 }, { 4, 4 }, { 8, 4 } });
		const Id dot = rawWire(block, c.sheet, { { 20, 0 }, { 20, 0 } });
		const Id tee = rawWire(block, c.sheet, { { 6, 4 }, { 6, 8 } });
		const Id next = block.nextId();
		TEST_ASSERT(normalizeWires(c.project, block, c.sheet));
		TEST_ASSERT(block.wire(dot) == nullptr);
		TEST_ASSERT(block.wire(polyline)->points == (std::vector<QPoint>{ { 0, 0 }, { 4, 0 } }));
		TEST_ASSERT(block.wire(next)->points == (std::vector<QPoint>{ { 4, 0 }, { 4, 4 } }));
		TEST_ASSERT(block.wire(next + 1)->points == (std::vector<QPoint>{ { 4, 4 }, { 6, 4 } }));	// broken where the tee ends
		TEST_ASSERT(block.wire(tee)->points == (std::vector<QPoint>{ { 6, 4 }, { 6, 8 } }));
		TEST_COMPARE(segmentsOf(block, c.sheet), sorted({ "0,0-4,0", "4,0-4,4", "4,4-6,4", "6,4-8,4", "6,4-6,8" }));
		TEST_ASSERT(!normalizeWires(c.project, block, c.sheet));	// already in segment form: nothing changes
	}

	// Collinear segments that touch or overlap become one (the lower id stays), whatever their direction; not where a
	// third wire end, a label or a pin sits at the shared point, and never at a corner.
	TEST_FUNCTION(mergeAndNoMerge)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace EditTestHelpers;
		using namespace ModelTestHelpers;

		Circuit c = relayCircuit();
		Definition& block = *c.project.definition(c.root);
		const Id touch = rawWire(block, c.sheet, { { 0, 0 }, { 4, 0 } });
		const Id touched = rawWire(block, c.sheet, { { 4, 0 }, { 8, 0 } });
		const Id overlap = rawWire(block, c.sheet, { { 0, 2 }, { 6, 2 } });
		rawWire(block, c.sheet, { { 10, 2 }, { 4, 2 } });
		const Id reversed = rawWire(block, c.sheet, { { 4, 4 }, { 0, 4 } });
		rawWire(block, c.sheet, { { 4, 4 }, { 8, 4 } });
		rawWire(block, c.sheet, { { 0, 6 }, { 4, 6 } });		// a third end at (4, 6)
		rawWire(block, c.sheet, { { 4, 6 }, { 8, 6 } });
		rawWire(block, c.sheet, { { 4, 6 }, { 4, 8 } });
		rawWire(block, c.sheet, { { 0, 12 }, { 4, 12 } });		// a label at (4, 12)
		rawWire(block, c.sheet, { { 4, 12 }, { 8, 12 } });
		block.addLabel(c.sheet, LabelCompileTestHelpers::labelAt("N", 4, 12, Label::Kind::Net));
		rawWire(block, c.sheet, { { 0, 14 }, { 4, 14 } });		// a corner
		rawWire(block, c.sheet, { { 4, 14 }, { 4, 18 } });
		block.addInstance(c.sheet, instanceOf(c.coil, 20, 0));	// pins at (20, -2) and (20, 2)
		rawWire(block, c.sheet, { { 16, 2 }, { 20, 2 } });
		rawWire(block, c.sheet, { { 20, 2 }, { 24, 2 } });
		TEST_ASSERT(normalizeWires(c.project, block, c.sheet));

		TEST_ASSERT(block.wire(touch)->points == (std::vector<QPoint>{ { 0, 0 }, { 8, 0 } }));
		TEST_ASSERT(block.wire(touched) == nullptr);
		TEST_ASSERT(block.wire(overlap)->points == (std::vector<QPoint>{ { 0, 2 }, { 10, 2 } }));
		TEST_ASSERT(block.wire(reversed)->points == (std::vector<QPoint>{ { 8, 4 }, { 0, 4 } }) || block.wire(reversed)->points == (std::vector<QPoint>{ { 0, 4 }, { 8, 4 } }));
		TEST_COMPARE(segmentsOf(block, c.sheet),
					 sorted({ "0,0-8,0", "0,2-10,2", "0,4-8,4", "0,6-4,6", "4,6-8,6", "4,6-4,8", "0,12-4,12", "4,12-8,12", "0,14-4,14", "4,14-4,18",
							  "16,2-20,2", "20,2-24,2" }));
	}

	// Two wires that cross without a dot stay whole and on separate nets; one that ends on the other connects.
	TEST_FUNCTION(crossingsStayApart)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace EditTestHelpers;

		Circuit c = relayCircuit();
		Definition& block = *c.project.definition(c.root);
		const Id across = rawWire(block, c.sheet, { { 0, 0 }, { 8, 0 } });
		const Id down = rawWire(block, c.sheet, { { 4, -4 }, { 4, 4 } });
		TEST_ASSERT(!normalizeWires(c.project, block, c.sheet));
		TEST_COMPARE(segmentsOf(block, c.sheet), sorted({ "0,0-8,0", "4,-4-4,4" }));
		for (const Net& net : block.nets(c.project))
			TEST_ASSERT(!(std::count(net.wires.begin(), net.wires.end(), across) && std::count(net.wires.begin(), net.wires.end(), down)));
	}

	// The same wires give the same ids and bytes, however often normalized.
	TEST_FUNCTION(deterministic)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace LibraryTestHelpers;

		const Project raw = latch(loadOrEmpty(kLibraryPath), false);
		Project once = raw;
		Project twice = raw;
		normalizeWires(once, *once.definition(once.root));
		normalizeWires(twice, *twice.definition(twice.root));
		TEST_ASSERT(writeProject(once) == writeProject(twice));
		TEST_ASSERT(!normalizeWires(once, *once.definition(once.root)));
		Project file;
		Diagnostic error;
		TEST_ASSERT(loadProject(kLatchPath, file, error));
		TEST_ASSERT(*file.definition(file.root) == *once.definition(once.root));
	}

	// Opening a file with polylines and wire ends inside wires gives segments, and the document is not modified; saved
	// and opened again, the bytes stay the same.
	TEST_FUNCTION(loadNormalizesAndRoundTrips)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace EditTestHelpers;
		using namespace CommandTestHelpers;

		Circuit c = relayCircuit();
		Definition& block = *c.project.definition(c.root);
		const Id polyline = rawWire(block, c.sheet, { { 0, 0 }, { 4, 0 }, { 4, 4 } });
		rawWire(block, c.sheet, { { 2, -4 }, { 2, 0 } });
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("polylines.csim");
		Diagnostic error;
		TEST_ASSERT(saveProject(path, c.project, error, false));

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		TEST_ASSERT(session.isClean());
		TEST_COMPARE(session.undoStack().count(), 0);
		const Definition& loaded = *session.context().project.definition(c.root);
		TEST_COMPARE(segmentsOf(loaded, c.sheet), sorted({ "0,0-2,0", "2,0-4,0", "4,0-4,4", "2,-4-2,0" }));
		TEST_ASSERT(loaded.wire(polyline)->points == (std::vector<QPoint>{ { 0, 0 }, { 2, 0 } }));

		const QString again = dir.filePath("segments.csim");
		TEST_ASSERT(session.run(QStringLiteral("file.saveAs"), { { "path", again } }).ok);
		QFile file(again);
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		const QByteArray bytes = file.readAll();
		Project reread;
		TEST_ASSERT(readProject(bytes, reread, error));
		TEST_ASSERT(writeProject(reread) == bytes);
		TEST_ASSERT(bytes.contains("\"points\": \"0,0 2,0\"") && !bytes.contains("\"points\": \"0,0 4,0 4,4\""));
	}

	// edit.addWire takes a whole chain as one undo step and returns the segment that holds its first drawn segment. A
	// chain that starts inside a wire breaks it there and gets a junction dot; one that ends inside a wire as well.
	TEST_FUNCTION(addWireBreaksAndDots)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QByteArray before = writeProject(session.context().project);
		const Id sheet = session.context().sheet;
		const Id chain = addWire(session, { { 12, 4 }, { 12, 1 }, { 20, 1 } });
		TEST_ASSERT(chain != 0);
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_COMPARE(session.undoStack().text(0), QString("edit.addWire"));
		const Definition* block = session.context().project.definition(session.context().block);
		TEST_ASSERT(block->wire(chain)->points == (std::vector<QPoint>{ { 12, 4 }, { 12, 1 } }));
		TEST_ASSERT(wireAt(*block, sheet, { 8, 4 }, { 12, 4 }) != 0 && wireAt(*block, sheet, { 12, 4 }, { 18, 4 }) != 0);
		const std::shared_ptr<const std::vector<QPoint>> dots = junctionDots(session.context().project, *block, sheet);
		TEST_ASSERT(dots && std::count(dots->begin(), dots->end(), QPoint(12, 4)) == 1);

		const Id onto = addWire(session, { { 16, -2 }, { 16, 1 } });
		block = session.context().project.definition(session.context().block);
		TEST_ASSERT(onto != 0 && wireAt(*block, sheet, { 12, 1 }, { 16, 1 }) != 0 && wireAt(*block, sheet, { 16, 1 }, { 20, 1 }) != 0);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(writeProject(session.context().project) == before);

		// A chain without any length is refused.
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.addWire"), { { "points", pointList({ { 40, 2 }, { 40, 2 } }) } })), QString("edit.wireTooShort"));
	}

	// Deleting the middle segment of a Z leaves its two ends; deleting the branch of a T joins the two halves again.
	TEST_FUNCTION(deleteMiddleSegment)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace WireVertexTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id sheet = session.context().sheet;
		const auto block = [&session]() { return session.context().project.definition(session.context().block); };
		TEST_ASSERT(addWire(session, { { 40, 2 }, { 44, 2 }, { 44, 6 }, { 48, 6 } }) != 0);
		const Id middle = wireAt(*block(), sheet, { 44, 2 }, { 44, 6 });
		TEST_ASSERT(session.run(QStringLiteral("edit.delete"), { { "element", qulonglong(middle) } }).ok);
		TEST_COMPARE(segmentsOf(*block(), sheet, 40), sorted({ "40,2-44,2", "44,6-48,6" }));

		const Id rail = addWire(session, { { 50, 2 }, { 58, 2 } });
		const Id branch = addWire(session, { { 54, 2 }, { 54, 6 } });
		TEST_COMPARE(segmentsOf(*block(), sheet, 50), sorted({ "50,2-54,2", "54,2-58,2", "54,2-54,6" }));
		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("edit.delete"), { { "element", qulonglong(branch) } }).ok);
		TEST_COMPARE(segmentsOf(*block(), sheet, 50), QStringList({ "50,2-58,2" }));
		TEST_ASSERT(block()->wire(rail)->points == (std::vector<QPoint>{ { 50, 2 }, { 58, 2 } }));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
	}

	// KiCad drag: wire 24 (from the rail junction (8, 4) to S1's pin (8, 5)) moved right by two. Its pin end stays
	// connected through a new piece, the rail pieces at its other end follow; the nets stay the same.
	TEST_FUNCTION(dragKeepsConnections)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace EditOperationsTestHelpers;
		using namespace LibraryTestHelpers;

		Project project = loadOrEmpty(kLatchPath);
		const auto nets = pinNets(project, project.root);
		const Id sheet = project.definition(project.root)->sheets().front().id();
		Transaction t(project, "drag");
		TEST_ASSERT(moveElements(t, project.root, { 24 }, QPoint(2, 0)));
		TEST_ASSERT(t.commit().errors.empty());
		const Definition& root = *project.definition(project.root);
		TEST_ASSERT(root.wire(24)->points == (std::vector<QPoint>{ { 10, 4 }, { 10, 5 } }));
		TEST_ASSERT(wireAt(root, sheet, { 8, 5 }, { 10, 5 }) != 0);
		TEST_ASSERT(pinNets(project, project.root) == nets);
		TEST_ASSERT(allOrthogonal(root));
		for (const Wire& w : root.sheet(sheet)->wires())
			TEST_ASSERT(w.points.size() == 2);
	}

	// edit.move {detach: true}: only the listed wire moves; the pin it left is open, nothing follows.
	TEST_FUNCTION(detachedMove)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace EditOperationsTestHelpers;
		using namespace CommandTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Project& project = session.context().project;
		const auto nets = pinNets(project, project.root);
		const Id sheet = session.context().sheet;
		const QStringList others = segmentsOf(*project.definition(project.root), sheet);
		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "elements", idList({ 24 }) }, { "dx", 2 }, { "dy", 0 }, { "detach", true } }).ok);
		const Definition& root = *project.definition(project.root);
		TEST_ASSERT(root.wire(24)->points == (std::vector<QPoint>{ { 10, 4 }, { 10, 5 } }));
		TEST_ASSERT(!isWireEnd(root, QPoint(8, 5)));
		TEST_ASSERT(pinNets(project, project.root) != nets);
		// The rest is where it was; the rail is broken where the moved wire now ends on it, and joined where it left.
		QStringList expected = others;
		expected.removeAll(QStringLiteral("8,4-8,5"));
		expected.removeAll(QStringLiteral("2,4-8,4"));
		expected.removeAll(QStringLiteral("8,4-18,4"));
		expected << QStringLiteral("10,4-10,5") << QStringLiteral("2,4-10,4") << QStringLiteral("10,4-18,4");
		TEST_COMPARE(segmentsOf(root, sheet), sorted(expected));
		TEST_COMPARE(session.undoStack().count(), 1);
	}

	// A net label on a dragged segment goes with it; a segment whose corner is on the dragged one follows it. Detached,
	// the label stays.
	TEST_FUNCTION(labelsRideAndWiresFollow)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace EditTestHelpers;

		Circuit c = relayCircuit();
		Definition& block = *c.project.definition(c.root);
		const Id rail = rawWire(block, c.sheet, { { 0, 0 }, { 8, 0 } });
		const Id leg = rawWire(block, c.sheet, { { 8, 0 }, { 8, 6 } });
		const Id label = block.addLabel(c.sheet, LabelCompileTestHelpers::labelAt("L+", 4, 0, Label::Kind::Net));
		{
			Transaction t(c.project, "drag");
			TEST_ASSERT(moveElements(t, c.root, { rail }, QPoint(0, -2)));
			TEST_ASSERT(t.commit().errors.empty());
		}
		const Definition& moved = *c.project.definition(c.root);
		TEST_ASSERT(moved.label(label)->position == QPoint(4, -2));
		TEST_ASSERT(moved.wire(leg)->points == (std::vector<QPoint>{ { 8, -2 }, { 8, 6 } }));
		TEST_COMPARE(segmentsOf(moved, c.sheet), sorted({ "0,-2-8,-2", "8,-2-8,6" }));
		{
			Transaction t(c.project, "detached");
			TEST_ASSERT(moveElements(t, c.root, { rail }, QPoint(0, -2), true));
			TEST_ASSERT(t.commit().errors.empty());
		}
		TEST_ASSERT(c.project.definition(c.root)->label(label)->position == QPoint(4, -2));
		TEST_COMPARE(segmentsOf(*c.project.definition(c.root), c.sheet), sorted({ "0,-4-8,-4", "8,-2-8,6" }));
	}

	// edit.moveWireVertex moves the point of all segments ending there; on a pin it may leave it (user decision 6).
	TEST_FUNCTION(pointMoveOffAPin)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace WireVertexTestHelpers;
		using namespace EditOperationsTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id sheet = session.context().sheet;
		const Id first = addWire(session, { { 40, 2 }, { 44, 2 }, { 44, 6 } });
		TEST_ASSERT(moveVertex(session, first, 1, { 44, 0 }).ok);	// the corner up: a bend at the free end, the leg longer
		TEST_COMPARE(segmentsOf(*session.context().project.definition(session.context().block), sheet, 40), sorted({ "40,0-40,2", "40,0-44,0", "44,0-44,6" }));

		// S1's pin end of wire 24 to the left, off the pin; its rail end gets a bend along the rail, so it now leaves
		// the rail at (6, 4) and nothing reaches the pin (8, 5).
		TEST_ASSERT(moveVertex(session, 24, 1, { 6, 5 }).ok);
		const Definition& root = *session.context().project.definition(session.context().block);
		TEST_ASSERT(pointsOf(session, 24) == (std::vector<QPoint>{ { 6, 4 }, { 6, 5 } }));
		TEST_ASSERT(!isWireEnd(root, QPoint(8, 5)));
		for (const Wire& w : root.sheet(sheet)->wires())
			TEST_ASSERT(w.points.size() == 2 && !(w.points[0].x() == 8 && w.points[1].x() == 8 && std::min(w.points[0].y(), w.points[1].y()) < 5 && std::max(w.points[0].y(), w.points[1].y()) > 5));
	}

	// I-037: one call selects the whole net on the sheet, from every segment of the examples (a segment of a run with
	// corners between a pin and a junction, one between two junctions, ...), with that segment selected (a click) or
	// named while nothing is selected. With connection: true (the double click) the first call selects the segments up
	// to junctions, pins and labels and a second one while that selection stands the whole net. No undo step; without
	// a wire it is refused.
	TEST_FUNCTION(selectConnection)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace WireVertexTestHelpers;

		for (const QString& path : { kLatchPath, kStarDeltaPath })
		{
			ProjectSession session;
			TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
			const Definition& root = *session.context().project.definition(session.context().block);
			const int steps = session.undoStack().count();
			int runs = 0;	// segments whose connection is more than the segment and less than the net
			int alone = 0;	// segments that are their own connection, in a larger net
			for (const Sheet& sheet : root.sheets())
				for (const Wire& w : sheet.wires())
				{
					const std::vector<Id> net = sheetNetWires(session.context().project, root, w.id());
					const std::vector<Id> connection = connectedSegments(session.context().project, root, w.id());
					TEST_ASSERT(!net.empty());
					runs += connection.size() > 1 && connection.size() < net.size() ? 1 : 0;
					alone += connection.size() == 1 && net.size() > 1 ? 1 : 0;
					const std::string where = (path + QStringLiteral(": wire %1").arg(w.id())).toStdString();

					session.setSelection({ w.id() });
					const CommandResult clicked = session.run(QStringLiteral("edit.selectConnection"));
					TEST_ASSERT_M(clicked.ok && clicked.data.toList() == idList(net), where);
					TEST_ASSERT_M(session.context().selection == net, where);

					session.setSelection({});
					const CommandResult named = session.run(QStringLiteral("edit.selectConnection"), { { "wire", qulonglong(w.id()) } });
					TEST_ASSERT_M(named.ok && named.data.toList() == idList(net), where);
				}
			TEST_ASSERT_M(runs > 0 && alone > 0, path.toStdString());
			TEST_COMPARE(session.undoStack().count(), steps);
		}

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Id sheet = session.context().sheet;
		const Definition& root = *session.context().project.definition(session.context().block);
		// The rail segment between two junctions: U takes the whole top rail net at once.
		const Id rail = wireAt(root, sheet, { 8, 4 }, { 18, 4 });
		session.setSelection({ rail });
		const CommandResult net = session.run(QStringLiteral("edit.selectConnection"));
		std::set<Id> onSheet;
		for (const Wire& w : root.sheet(sheet)->wires())
			onSheet.insert(w.id());
		std::vector<Id> expected;
		for (const Net& n : root.nets(session.context().project))
			if (std::count(n.wires.begin(), n.wires.end(), rail))
				for (Id w : n.wires)
					if (onSheet.count(w))
						expected.push_back(w);
		std::sort(expected.begin(), expected.end());
		TEST_ASSERT(expected.size() > 3);
		TEST_ASSERT(net.ok && net.data.toList() == idList(expected));

		// connection: true (the double click): the segments of the run first, again the whole net.
		const Id wire = wireAt(root, sheet, { 2, 12 }, { 2, 20 });
		const std::vector<Id> connection = connectedSegments(session.context().project, root, wire);
		const std::vector<Id> wholeNet = sheetNetWires(session.context().project, root, wire);
		TEST_ASSERT(connection.size() >= 2 && wholeNet.size() > connection.size());
		session.setSelection({ wire });
		const CommandResult first = session.run(QStringLiteral("edit.selectConnection"), { { "wire", qulonglong(wire) }, { "connection", true } });
		TEST_ASSERT(first.ok && first.data.toList() == idList(connection));
		const CommandResult second = session.run(QStringLiteral("edit.selectConnection"), { { "wire", qulonglong(wire) }, { "connection", true } });
		TEST_ASSERT(second.ok && second.data.toList() == idList(wholeNet));
		// The rail is its own connection: with it selected the first stage would change nothing, so the net (I-034).
		session.setSelection({ rail });
		const CommandResult railNet = session.run(QStringLiteral("edit.selectConnection"), { { "wire", qulonglong(rail) }, { "connection", true } });
		TEST_ASSERT(railNet.ok && railNet.data.toList() == idList(expected));
		session.setSelection({});
		const CommandResult railAlone = session.run(QStringLiteral("edit.selectConnection"), { { "wire", qulonglong(rail) }, { "connection", true } });
		TEST_ASSERT(railAlone.ok && railAlone.data.toList() == idList({ rail }));
		TEST_COMPARE(session.undoStack().count(), 0);

		session.setSelection({});
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.selectConnection"))), QString("edit.noElements"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.selectConnection"), { { "wire", 9999 } })), QString("edit.unknownElement"));
		const CommandInfo* info = session.registry().info(QStringLiteral("edit.selectConnection"));
		TEST_ASSERT(info && info->defaultShortcut == QKeySequence(Qt::Key_U) && !(info->flags & CommandFlag::ChangesDocument));
	}

	// sheetNet (T-132, view.highlightNet): the part of a net on one sheet, the same from a wire, a pin or a label of it:
	// its wires, the pins on it and the labels joined by name on that sheet; a same-name label on another sheet, and
	// another net, stay out. sheetNetWires is its wires.
	TEST_FUNCTION(sheetNetOfWirePinAndLabel)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;

		Project project = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLatchPath);
		Definition& root = *project.definition(project.root);
		TEST_ASSERT(!root.sheets().empty());
		const Id sheet = root.sheets().front().id();
		const Id rail = wireAt(root, sheet, { 8, 4 }, { 18, 4 });
		TEST_ASSERT(rail != 0);

		// Net label X on the rail, a far wire with X at its end, a wire with Y, and X on a second sheet.
		const auto label = [&root](Id on, const QString& name, const QPoint& at, Label::Kind kind = Label::Kind::Net) {
			Label l;
			l.name = name;
			l.kind = kind;
			l.position = at;
			return root.addLabel(on, l);
		};
		const Id onRail = label(sheet, QStringLiteral("X"), { 10, 4 });
		const Id farWire = rawWire(root, sheet, { { 60, 40 }, { 64, 40 } });
		const Id farLabel = label(sheet, QStringLiteral("X"), { 64, 40 }, Label::Kind::PageReference);
		const Id other = rawWire(root, sheet, { { 60, 50 }, { 64, 50 } });
		const Id otherLabel = label(sheet, QStringLiteral("Y"), { 64, 50 });
		const Id second = root.addSheet(QStringLiteral("Two"));
		const Id elsewhere = label(second, QStringLiteral("X"), { 4, 4 });
		const Id elsewhereWire = rawWire(root, second, { { 0, 4 }, { 4, 4 } });

		const SheetNet net = sheetNet(project, root, rail);
		TEST_ASSERT(std::is_sorted(net.wires.begin(), net.wires.end()) && std::is_sorted(net.labels.begin(), net.labels.end()));
		TEST_ASSERT(std::count(net.wires.begin(), net.wires.end(), rail) == 1);
		TEST_ASSERT(std::count(net.wires.begin(), net.wires.end(), farWire) == 1);
		TEST_ASSERT(std::count(net.wires.begin(), net.wires.end(), other) == 0);
		TEST_ASSERT(std::count(net.wires.begin(), net.wires.end(), elsewhereWire) == 0);
		TEST_ASSERT(net.labels == (std::vector<Id>{ std::min(onRail, farLabel), std::max(onRail, farLabel) }));
		TEST_ASSERT(std::count(net.labels.begin(), net.labels.end(), elsewhere) == 0);
		TEST_ASSERT(std::count(net.labels.begin(), net.labels.end(), otherLabel) == 0);
		TEST_ASSERT(!net.pins.empty());
		for (const PinRef& pin : net.pins)
			TEST_ASSERT(root.sheetOf(pin.instance) && root.sheetOf(pin.instance)->id() == sheet);
		TEST_ASSERT(sheetNetWires(project, root, rail) == net.wires);

		// The same from a pin, the far label and the far wire.
		const auto same = [&net](const SheetNet& got) { return got.wires == net.wires && got.pins == net.pins && got.labels == net.labels; };
		TEST_ASSERT(same(sheetNet(project, root, net.pins.front())));
		TEST_ASSERT(same(sheetNet(project, root, farLabel)));
		TEST_ASSERT(same(sheetNet(project, root, farWire)));

		// The other net; X on the second sheet: its own sheet's part.
		const SheetNet y = sheetNet(project, root, otherLabel);
		TEST_ASSERT(y.wires == std::vector<Id>{ other } && y.labels == std::vector<Id>{ otherLabel } && y.pins.empty());
		const SheetNet two = sheetNet(project, root, elsewhere);
		TEST_ASSERT(two.wires == std::vector<Id>{ elsewhereWire } && two.labels == std::vector<Id>{ elsewhere } && two.pins.empty());

		// Not a wire or label, or unknown: empty.
		TEST_ASSERT(sheetNet(project, root, Id(9999)).empty());
		TEST_ASSERT(sheetNet(project, root, net.pins.front().instance).empty());
		TEST_ASSERT(sheetNet(project, root, PinRef{ 9999, 1 }).empty());
		TEST_ASSERT(sheetNetWires(project, root, onRail).empty());
	}

	// The examples as drawn (polylines, ends inside wires) and as loaded (segments) give the same compiled nets, pin
	// nets and diagnostics; so does a form cut into unit pieces, which normalizes back to the loaded segments.
	TEST_FUNCTION(examplesKeepTheirNets)
	{
		TEST_START;
		using namespace WireSegmentsTestHelpers;
		using namespace EditOperationsTestHelpers;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const std::vector<std::pair<Project, QString>> examples = { { latch(library, false), kLatchPath }, { starDelta(library, false), kStarDeltaPath },
																	 { nested(library, false), kNestedPath }, { Project(), QStringLiteral(":/examples/stardelta-doc.csim") } };
		for (const auto& [drawn, path] : examples)
		{
			const Project loaded = loadOrEmpty(path);
			const CompileResult reference = compile(loaded, loaded.root);
			TEST_ASSERT_M(reference.model != nullptr, path.toStdString());
			if (!reference.model)
				continue;
			std::vector<const Project*> variants;
			const Project pieces = unitPieces(loaded);
			variants.push_back(&pieces);
			if (drawn.definition(drawn.root))
				variants.push_back(&drawn);
			for (const Project* variant : variants)
			{
				const CompileResult result = compile(*variant, variant->root);
				TEST_ASSERT_M(result.model && compiledNets(*result.model) == compiledNets(*reference.model), path.toStdString());
				TEST_ASSERT_M(CompileTestHelpers::codes(result) == CompileTestHelpers::codes(reference),
							  path.toStdString() + ": " + CompileTestHelpers::codes(result) + "/ " + CompileTestHelpers::codes(reference));
				for (const auto& entry : loaded.definitions())
					if (entry.second.kind() == Definition::Kind::Block && variant->definition(entry.first))
						TEST_ASSERT_M(pinNets(*variant, entry.first) == pinNets(loaded, entry.first), path.toStdString() + (variant == &pieces ? " pieces" : " drawn"));
			}
			Project normalized = pieces;
			for (const auto& entry : loaded.definitions())
				if (normalized.definition(entry.first))
				{
					normalizeWires(normalized, *normalized.definition(entry.first));
					for (const Sheet& sheet : entry.second.sheets())
						TEST_ASSERT_M(segmentsOf(*normalized.definition(entry.first), sheet.id()) == segmentsOf(entry.second, sheet.id()), path.toStdString());
				}
		}
	}
};

TEST_INSTANTIATE(TST_wireSegments);
