// @file TST_editOperations.h
// @brief Tests of the editor's edit operations (T-038): move, rotate and mirror keep wires attached (B2), a part
// dropped onto a wire splits it, list delete and set parameter, the project-level undo unit, and the commands
// edit.move, edit.rotate, edit.mirror on the selection.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_edit.h"
#include "tests/TST_library.h"
#include "tests/TST_projectSession.h"
#include <set>

namespace EditOperationsTestHelpers
{
	using namespace CircuitSimulator;

	// The nets of a block as sets of pins; nets without pins are left out (wire ids and geometry may change).
	inline std::set<std::set<PinRef>> pinNets(const Project& project, const QUuid& block)
	{
		std::set<std::set<PinRef>> nets;
		for (const Net& net : project.definition(block)->nets(project))
			if (!net.pins.empty())
				nets.insert(std::set<PinRef>(net.pins.begin(), net.pins.end()));
		return nets;
	}

	// The compiled nodes as sets of (component, pin index); node numbers may differ.
	inline std::set<std::set<std::pair<int, int>>> compiledNets(const RuntimeModel& model)
	{
		std::map<int, std::set<std::pair<int, int>>> byNode;
		for (std::size_t c = 0; c < model.components.size(); ++c)
			for (std::size_t k = 0; k < model.components[c].nodes.size(); ++k)
				byNode[model.components[c].nodes[k]].insert({ int(c), int(k) });
		std::set<std::set<std::pair<int, int>>> nets;
		for (const auto& entry : byNode)
			nets.insert(entry.second);
		return nets;
	}

	inline bool allOrthogonal(const Definition& block)
	{
		for (const Sheet& s : block.sheets())
			for (const Wire& w : s.wires())
				for (std::size_t k = 1; k < w.points.size(); ++k)
					if (w.points[k - 1].x() != w.points[k].x() && w.points[k - 1].y() != w.points[k].y())
						return false;
		return true;
	}

	inline bool isWireEnd(const Definition& block, const QPoint& point)
	{
		for (const Sheet& s : block.sheets())
			for (const Wire& w : s.wires())
				if (w.points.front() == point || w.points.back() == point)
					return true;
		return false;
	}

	// The first instance of the definition with this English name.
	inline Id instanceNamed(const Project& project, const QString& name)
	{
		for (const Sheet& s : project.definition(project.root)->sheets())
			for (const Instance& i : s.instances())
				if (const Definition* d = project.definition(i.definition); d && localized(d->name, "en") == name)
					return i.id();
		return 0;
	}

	inline std::vector<Id> allInstances(const Definition& block, bool withWires)
	{
		std::vector<Id> ids;
		for (const Sheet& s : block.sheets())
		{
			for (const Instance& i : s.instances())
				ids.push_back(i.id());
			if (withWires)
				for (const Wire& w : s.wires())
					ids.push_back(w.id());
		}
		return ids;
	}
}

class TST_editOperations : public UnitTest::Test
{
	TEST_CLASS(TST_editOperations)
public:
	TST_editOperations()
		: Test("TST_editOperations")
	{
		ADD_TEST(TST_editOperations::movingCoilKeepsWires);
		ADD_TEST(TST_editOperations::latchSameNetsAfterMove);
		ADD_TEST(TST_editOperations::splitOnDrop);
		ADD_TEST(TST_editOperations::rotateMirrorRoundTrips);
		ADD_TEST(TST_editOperations::listOperations);
		ADD_TEST(TST_editOperations::projectUnitInTransaction);
		ADD_TEST(TST_editOperations::placeLibraryPartUndoExact);
		ADD_TEST(TST_editOperations::commandsUseSelection);
	}

private:
	TEST_FUNCTION(movingCoilKeepsWires)
	{
		TEST_START;
		using namespace EditOperationsTestHelpers;
		using namespace LibraryTestHelpers;

		Project project = loadOrEmpty(kLatchPath);
		const Id coil = instanceNamed(project, "Contactor / relay coil");
		TEST_ASSERT(coil != 0);
		const auto nets = pinNets(project, project.root);
		const QPoint before = project.definition(project.root)->instance(coil)->position;

		Transaction t(project, "move");
		TEST_ASSERT(moveElements(t, project.root, { coil }, QPoint(3, 2)));
		TEST_ASSERT(t.commit().errors.empty());

		const Definition& root = *project.definition(project.root);
		const Instance& moved = *root.instance(coil);
		TEST_COMPARE(moved.position, before + QPoint(3, 2));
		for (const PinDecl& pin : project.definition(moved.definition)->pins())
			TEST_ASSERT_M(isWireEnd(root, moved.pinPosition(pin)), "no wire ends on coil pin " + pin.name.toStdString());
		TEST_ASSERT(allOrthogonal(root));
		TEST_ASSERT(pinNets(project, project.root) == nets);
	}

	TEST_FUNCTION(latchSameNetsAfterMove)
	{
		TEST_START;
		using namespace EditOperationsTestHelpers;
		using namespace LibraryTestHelpers;

		Project project = loadOrEmpty(kLatchPath);
		const CompileResult before = compile(project, project.root);
		TEST_ASSERT(before.model != nullptr);
		const auto nets = pinNets(project, project.root);

		Transaction t(project, "move all parts");
		TEST_ASSERT(moveElements(t, project.root, allInstances(*project.definition(project.root), false), QPoint(3, 2)));
		TEST_ASSERT(t.commit().errors.empty());

		const CompileResult after = compile(project, project.root);
		TEST_ASSERT(after.model != nullptr);
		TEST_ASSERT(compiledNets(*after.model) == compiledNets(*before.model));
		TEST_ASSERT(pinNets(project, project.root) == nets);
		TEST_COMPARE(after.diagnostics.size(), before.diagnostics.size());
		TEST_ASSERT(allOrthogonal(*project.definition(project.root)));
	}

	TEST_FUNCTION(splitOnDrop)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;
		using namespace EditTestHelpers;
		using namespace EditOperationsTestHelpers;

		Circuit c = relayCircuit();
		Transaction t(c.project, "split");
		const Id through = addWire(t, c.root, c.sheet, wireThrough({ QPoint(-4, 0), QPoint(10, 0) }));
		// Turned a quarter, the coil's pins (0,-2) and (0,2) land on (5,0) and (1,0): the piece between them goes.
		const Id coil = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 3, 0, 90));
		TEST_ASSERT(coil != 0);
		const Definition& root = *c.project.definition(c.root);
		TEST_ASSERT(root.wire(through)->points == std::vector<QPoint>({ QPoint(-4, 0), QPoint(1, 0) }));
		const Wire& rest = root.sheet(c.sheet)->wires().back();
		TEST_ASSERT(rest.id() != through && rest.points == std::vector<QPoint>({ QPoint(5, 0), QPoint(10, 0) }));
		const std::vector<Net> nets = root.nets(c.project);
		TEST_ASSERT(netOf(nets, { coil, c.coilPins[0] }) != netOf(nets, { coil, c.coilPins[1] }));

		// One pin inside a wire: two wires that both end on it.
		const Id cross = addWire(t, c.root, c.sheet, wireThrough({ QPoint(16, 0), QPoint(24, 0) }));
		const Id contact = placeInstance(t, c.root, c.sheet, instanceOf(c.contact, 20, 2));
		TEST_ASSERT(root.wire(cross)->points == std::vector<QPoint>({ QPoint(16, 0), QPoint(20, 0) }));
		TEST_ASSERT(root.sheet(c.sheet)->wires().back().points == std::vector<QPoint>({ QPoint(20, 0), QPoint(24, 0) }));

		// Moving a part onto a wire splits it as well; a crossing without a pin on the wire does not.
		const Id lower = addWire(t, c.root, c.sheet, wireThrough({ QPoint(30, 10), QPoint(30, 20) }));
		TEST_ASSERT(moveElements(t, c.root, { contact }, QPoint(10, 13)));	// pins at (30,13) and (30,17)
		TEST_ASSERT(root.wire(lower)->points == std::vector<QPoint>({ QPoint(30, 10), QPoint(30, 13) }));
		// The bends of the wires that follow the contact are new segments (T-129), so the rest is not the newest wire.
		const std::vector<Wire>& after = root.sheet(c.sheet)->wires();
		TEST_ASSERT(std::any_of(after.begin(), after.end(), [](const Wire& w) { return w.points == std::vector<QPoint>({ QPoint(30, 17), QPoint(30, 20) }); }));
		const Id crossing = addWire(t, c.root, c.sheet, wireThrough({ QPoint(36, 15), QPoint(44, 15) }));
		TEST_ASSERT(placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 40, 15)) != 0);	// pins at (40,13), (40,17)
		TEST_ASSERT(root.wire(crossing)->points == std::vector<QPoint>({ QPoint(36, 15), QPoint(44, 15) }));
	}

	TEST_FUNCTION(rotateMirrorRoundTrips)
	{
		TEST_START;
		using namespace EditOperationsTestHelpers;
		using namespace EditTestHelpers;
		using namespace LibraryTestHelpers;
		using namespace ModelTestHelpers;

		Project project = loadOrEmpty(kLatchPath);
		const Project saved = project;
		const Definition& root = *project.definition(project.root);
		const std::vector<Id> everything = allInstances(root, true);

		// Everything selected: all wires move as a whole, so the round trips are exact.
		for (int step = 0; step < 4; ++step)
		{
			Transaction t(project, "rotate");
			TEST_ASSERT(rotateElements(t, project.root, everything, 1));
			TEST_ASSERT(t.commit().errors.empty());
			TEST_ASSERT(pinNets(project, project.root) == pinNets(saved, saved.root));
			TEST_ASSERT(allOrthogonal(root));
		}
		TEST_ASSERT(sameProject(project, saved));
		for (int step = 0; step < 2; ++step)
		{
			Transaction t(project, "mirror");
			TEST_ASSERT(mirrorElements(t, project.root, everything));
			TEST_ASSERT(t.commit().errors.empty());
			TEST_ASSERT(pinNets(project, project.root) == pinNets(saved, saved.root));
		}
		TEST_ASSERT(sameProject(project, saved));

		// One part: it turns about its origin; its wires follow and stay orthogonal. Turning back restores the part.
		const Id coil = instanceNamed(project, "Contactor / relay coil");
		const Instance original = *root.instance(coil);
		{
			Transaction t(project, "rotate coil");
			TEST_ASSERT(rotateElements(t, project.root, { coil }, 1));
			TEST_COMPARE(root.instance(coil)->rotation, 90);
			TEST_COMPARE(root.instance(coil)->position, original.position);
			TEST_ASSERT(pinNets(project, project.root) == pinNets(saved, saved.root));
			TEST_ASSERT(allOrthogonal(root));
			for (const PinDecl& pin : project.definition(original.definition)->pins())
				TEST_ASSERT(isWireEnd(root, root.instance(coil)->pinPosition(pin)));
			TEST_ASSERT(rotateElements(t, project.root, { coil }, -1));
			TEST_ASSERT(mirrorElements(t, project.root, { coil }));
			TEST_ASSERT(root.instance(coil)->mirrored);
			TEST_ASSERT(pinNets(project, project.root) == pinNets(saved, saved.root));
			TEST_ASSERT(mirrorElements(t, project.root, { coil }));
			TEST_ASSERT(*root.instance(coil) == original);
			TEST_ASSERT(pinNets(project, project.root) == pinNets(saved, saved.root));
		}

		// Mirror and rotate of a turned, mirrored part land every pin where the transform takes it.
		Circuit c = relayCircuit();
		Transaction t(c.project, "pins");
		const Id part = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 3, 1, 90, true));
		TEST_ASSERT(part != 0);
		const Definition& block = *c.project.definition(c.root);
		const PinDecl& a1 = *c.project.definition(c.coil)->pin(c.coilPins[0]);
		const QPoint pin = block.instance(part)->pinPosition(a1);
		TEST_ASSERT(mirrorElements(t, c.root, { part }));
		TEST_COMPARE(block.instance(part)->pinPosition(a1), QPoint(2 * 3 - pin.x(), pin.y()));
		TEST_ASSERT(rotateElements(t, c.root, { part }, 1));
		const QPoint mirrored(2 * 3 - pin.x(), pin.y());
		TEST_COMPARE(block.instance(part)->pinPosition(a1), QPoint(3 - (mirrored.y() - 1), 1 + (mirrored.x() - 3)));
	}

	TEST_FUNCTION(listOperations)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;
		using namespace EditTestHelpers;

		Circuit c = relayCircuit();
		Id first = 0, second = 0, wire = 0;
		{
			Transaction t(c.project, "set up");
			first = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 0, 0));
			second = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 6, 0));
			wire = addWire(t, c.root, c.sheet, wireThrough({ QPoint(0, 2), QPoint(6, 2) }));
			TEST_ASSERT(t.commit().errors.empty());
		}
		const Project saved = c.project;
		Transaction t(c.project, "lists");

		TEST_ASSERT(setParameter(t, c.root, { first, second }, "ratedVoltage", 230.0));
		const Definition& root = *c.project.definition(c.root);
		TEST_ASSERT(root.instance(first)->parameters.at("ratedVoltage") == ParameterValue(230.0));
		TEST_ASSERT(root.instance(second)->parameters.at("ratedVoltage") == ParameterValue(230.0));
		const CommitResult step = t.commit();
		TEST_COMPARE(step.changes.size(), std::size_t(1));	// one undo step for both

		// A refusal part-way leaves the document unchanged.
		const Project changed = c.project;
		TEST_ASSERT(!setParameter(t, c.root, { first, 999 }, "ratedVoltage", 24.0));
		TEST_ASSERT(sameProject(c.project, changed));
		TEST_ASSERT(!deleteElements(t, c.root, { wire, 999 }));
		TEST_ASSERT(t.refusal() && t.refusal()->code == "edit.unknownElement");
		TEST_ASSERT(sameProject(c.project, changed));
		TEST_ASSERT(!deleteElements(t, c.root, {}));
		TEST_COMPARE(t.refusal()->code, QString("edit.noElements"));
		TEST_ASSERT(!moveElements(t, c.root, {}, QPoint(1, 0)));
		TEST_COMPARE(t.refusal()->code, QString("edit.noElements"));
		const Id device = root.instance(first)->device();
		TEST_ASSERT(!rotateElements(t, c.root, { first, device }, 1));
		TEST_ASSERT(t.refusal()->code == "edit.notMovable" && t.refusal()->arguments == QStringList{ QString::number(device) });
		TEST_ASSERT(sameProject(c.project, changed));

		TEST_ASSERT(deleteElements(t, c.root, { wire, first, second }));
		TEST_ASSERT(!root.wire(wire) && !root.instance(first) && !root.instance(second));
		t.rollBack();
		TEST_ASSERT(sameProject(c.project, changed));
		TEST_ASSERT(!sameProject(c.project, saved));
	}

	TEST_FUNCTION(projectUnitInTransaction)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;
		using namespace EditTestHelpers;
		using namespace LibraryTestHelpers;

		Circuit c = relayCircuit();
		const Project saved = c.project;
		const Project library = loadOrEmpty(kLibraryPath);
		const QUuid lamp = stableId("lamp");
		TEST_ASSERT(library.definition(lamp) != nullptr);

		{
			Transaction t(c.project, "embed");
			TEST_ASSERT(embedDefinition(t, library, lamp));
			TEST_ASSERT(c.project.definition(lamp) != nullptr);
			TEST_ASSERT(placeInstance(t, c.root, c.sheet, instanceOf(lamp, 0, 0)) != 0);
			t.rollBack();
			TEST_ASSERT(sameProject(c.project, saved));
		}
		Transaction t(c.project, "embed");
		TEST_ASSERT(!embedDefinition(t, library, QUuid::createUuid()));
		TEST_COMPARE(t.refusal()->code, QString("edit.unknownDefinition"));
		TEST_ASSERT(embedDefinition(t, library, lamp));
		TEST_ASSERT(embedDefinition(t, library, lamp));	// already there: nothing more
		t.edit(lamp)->tagLetter = "P";	// edited after adding: still one added definition, no change of it
		TEST_ASSERT(placeInstance(t, c.root, c.sheet, instanceOf(lamp, 0, 0)) != 0);
		const CommitResult result = t.commit();
		TEST_ASSERT(result.errors.empty());
		TEST_COMPARE(result.project.added.size(), std::size_t(1));
		TEST_ASSERT(result.project.added.front().id() == lamp && result.project.added.front().tagLetter == "P");
		TEST_COMPARE(result.changes.size(), std::size_t(1));
		TEST_ASSERT(result.changes.front().after.id() == c.root);
	}

	// Placing a part the project lacks embeds it from the library; undo leaves the file bytes as they were.
	TEST_FUNCTION(placeLibraryPartUndoExact)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;
		using namespace LibraryTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.place"), { { "definition", "Switch NO" }, { "x", 40 }, { "y", 10 } })),
					 QString("edit.unknownDefinition"));
		session.addLibrary(loadOrEmpty(kLibraryPath));
		const QByteArray before = bytesOf(session);
		const int definitions = int(session.context().project.definitions().size());

		QList<QUuid> reported;
		QObject::connect(&session, &ProjectSession::documentChanged, [&reported](const QList<QUuid>& changed) { reported = changed; });
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", "Switch NO" }, { "x", 40 }, { "y", 10 } }).ok);
		const QByteArray after = bytesOf(session);
		TEST_COMPARE(int(session.context().project.definitions().size()), definitions + 1);
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_COMPARE(reported.size(), 2);	// the root and the embedded part

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_COMPARE(int(session.context().project.definitions().size()), definitions);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == after);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);

		// A part the project has is not embedded again.
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 40 }, { "y", 10 } }).ok);
		TEST_COMPARE(int(session.context().project.definitions().size()), definitions);
	}

	TEST_FUNCTION(commandsUseSelection)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;
		using namespace EditOperationsTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const Project& project = session.context().project;
		const Definition& root = *project.definition(project.root);
		const qulonglong lamp = partWithTag(session, "H1");
		const qulonglong motor = partWithTag(session, "M1");
		const QPoint lampAt = root.instance(Id(lamp))->position;

		// Without a selection there is nothing to act on.
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.rotate"))), QString("edit.noElements"));
		session.setSelection({ Id(lamp) });
		TEST_ASSERT(session.run(QStringLiteral("edit.rotate")).ok);
		TEST_COMPARE(root.instance(Id(lamp))->rotation, 90);
		TEST_ASSERT(session.run(QStringLiteral("edit.mirror")).ok);
		TEST_ASSERT(root.instance(Id(lamp))->mirrored);
		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "dx", 2 }, { "dy", 0 } }).ok);
		TEST_COMPARE(root.instance(Id(lamp))->position, lampAt + QPoint(2, 0));
		TEST_ASSERT(session.run(QStringLiteral("edit.rotate"), { { "elements", QVariantList{ "H1", motor } }, { "steps", -1 } }).ok);
		TEST_COMPARE(session.undoStack().count(), 4);
		TEST_ASSERT(allOrthogonal(root));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.move"), { { "elements", QVariantList{ "Z9" } }, { "dx", 1 }, { "dy", 0 } })),
					 QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.move"), { { "elements", QVariantList{ QVariant(QVariantList{ 1 }) } }, { "dx", 1 }, { "dy", 0 } })),
					 QString("command.badArgument"));

		// setParameter on the selection: one step for both lamps.
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 50 }, { "y", 10 } }).ok);
		const qulonglong second = partWithTag(session, "P1");	// the library lamp's tag letter is P
		TEST_ASSERT(second != 0);
		session.setSelection({ Id(lamp), Id(second) });
		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "key", "ratedVoltage" }, { "value", 230.0 } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(root.instance(Id(second))->parameters.at("ratedVoltage") == ParameterValue(230.0));

		// Place at the cursor; delete the selection; undo drops selected ids that are gone, and restores.
		session.setCursor(QPoint(60, 12));
		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" } });
		TEST_ASSERT(placed.ok);
		TEST_COMPARE(root.instance(Id(placed.data.toULongLong()))->position, QPoint(60, 12));
		session.setSelection({ Id(placed.data.toULongLong()), Id(second) });
		TEST_ASSERT(session.run(QStringLiteral("edit.delete")).ok);
		TEST_ASSERT(!root.instance(Id(second)) && session.context().selection.empty());
		TEST_ASSERT(session.run(QStringLiteral("edit.delete"), { { "element", QVariantList{ motor } } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(root.instance(Id(second)) != nullptr);
		session.setSelection({ Id(placed.data.toULongLong()) });
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);	// the place of it
		TEST_ASSERT(session.context().selection.empty());

		const CommandInfo* rotate = session.registry().info(QStringLiteral("edit.rotate"));
		TEST_ASSERT(rotate && rotate->title == "Rotate" && rotate->defaultShortcut == QKeySequence(Qt::Key_R) && rotate->icon == ":/icons/commands/edit.rotate.svg");
		const CommandInfo* mirror = session.registry().info(QStringLiteral("edit.mirror"));
		TEST_ASSERT(mirror && mirror->defaultShortcut == QKeySequence(Qt::SHIFT | Qt::Key_M));
		// No two commands share a shortcut, except sim.start and sim.stop (one key toggles the mode).
		std::map<QString, QString> shortcuts;
		for (const CommandInfo& info : session.registry().all())
		{
			if (info.defaultShortcut.isEmpty() || info.id == QLatin1String("sim.stop"))
				continue;
			const bool unique = shortcuts.emplace(info.defaultShortcut.toString(), info.id).second;
			TEST_ASSERT_M(unique, "shortcut of " + info.id.toStdString() + " is taken");
		}
	}
};

TEST_INSTANTIATE(TST_editOperations);
