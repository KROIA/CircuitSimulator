// @file TST_moveMode.h
// @brief Move mode without widgets (T-137, T-138): ProjectSession's undo groups, MoveMode for elements (turns, mirror,
// offset; the commit is the commands of the keys and of a drag-move, one undo step) and for a fragment (one edit.paste,
// one undo step), and the ghost (only what the commit changes).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_projectSession.h"

namespace MoveModeTestHelpers
{
	using namespace CircuitSimulator;

	constexpr Id kCoil = 8;	// K1 of the latch, at (8, 17)

	inline const Definition& rootOf(const ProjectSession& session)
	{
		return *session.context().project.definition(session.context().project.root);
	}

	inline std::function<bool(const QString&, const QVariantMap&)> runner(ProjectSession& session)
	{
		return [&session](const QString& id, const QVariantMap& args) { return session.run(id, args).ok; };
	}
}

class TST_moveMode : public UnitTest::Test
{
	TEST_CLASS(TST_moveMode)
public:
	TST_moveMode()
		: Test("TST_moveMode")
	{
		ADD_TEST(TST_moveMode::undoGroupIsOneStep);
		ADD_TEST(TST_moveMode::moveIsTheDragMove);
		ADD_TEST(TST_moveMode::turnsAndMirrorAsTheKeys);
		ADD_TEST(TST_moveMode::nothingChangedNoStep);
		ADD_TEST(TST_moveMode::pasteIsOneStep);
		ADD_TEST(TST_moveMode::turnedPasteKeepsThePivot);
	}

private:
	// Commands between beginUndoGroup and endUndoGroup are one step; undo and redo restore exactly; an empty group adds
	// no step.
	TEST_FUNCTION(undoGroupIsOneStep)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QByteArray before = bytesOf(session);

		session.beginUndoGroup(QStringLiteral("edit.move"));
		TEST_ASSERT(session.inUndoGroup());
		TEST_ASSERT(placeLamp(session, 40));
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 40, 8 }, QVariantList{ 40, 4 } } } }).ok);
		session.endUndoGroup();
		TEST_ASSERT(!session.inUndoGroup());
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_COMPARE(session.undoStack().text(0), QString("edit.move"));
		TEST_ASSERT(!session.isClean());
		const QByteArray after = bytesOf(session);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == after);

		// Nothing committed (a refused command only): no step.
		session.beginUndoGroup(QStringLiteral("edit.paste"));
		TEST_ASSERT(!session.run(QStringLiteral("edit.move"), { { "elements", QVariantList{ 999999 } }, { "dx", 1 }, { "dy", 0 } }).ok);
		session.endUndoGroup();
		TEST_COMPARE(session.undoStack().count(), 1);
	}

	// M, a move by an offset and a click: exactly edit.move with the same offset (wires stay attached the same way).
	TEST_FUNCTION(moveIsTheDragMove)
	{
		TEST_START;
		using namespace MoveModeTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession moved;
		ProjectSession dragged;
		for (ProjectSession* session : { &moved, &dragged })
			TEST_ASSERT(session->run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QUuid root = moved.context().project.root;
		const Id sheet = moved.context().sheet;
		const QByteArray before = bytesOf(moved);

		std::unique_ptr<MoveMode> mode = MoveMode::forElements(moved.context().project, root, sheet, { kCoil });
		TEST_ASSERT(mode != nullptr);
		if (!mode)
			return;
		TEST_ASSERT(!mode->pasting());
		mode->setOffset(QPoint(3, -2));
		TEST_ASSERT(mode->valid());
		TEST_ASSERT(bytesOf(moved) == before);	// the preview runs on a copy

		// The ghost holds K1 at its new place and the wires that follow, not the parts that stay.
		const Definition* ghost = mode->ghostBlock();
		TEST_ASSERT(ghost != nullptr);
		if (!ghost)
			return;
		const Sheet* ghostSheet = ghost->sheet(sheet);
		TEST_ASSERT(ghostSheet && ghostSheet->instances().size() == 1 && ghostSheet->instances().front().id() == kCoil);
		TEST_COMPARE(ghost->instance(kCoil)->position, QPoint(11, 15));
		TEST_ASSERT(ghostSheet && !ghostSheet->wires().empty() && ghostSheet->wires().size() < rootOf(moved).sheets().front().wires().size());

		TEST_ASSERT(mode->commit(moved, runner(moved)));
		TEST_ASSERT(dragged.run(QStringLiteral("edit.move"), { { "elements", QVariantList{ qulonglong(kCoil) } }, { "dx", 3 }, { "dy", -2 } }).ok);
		TEST_ASSERT(rootOf(moved) == rootOf(dragged));	// (each file.open gives the project a new id)
		TEST_COMPARE(moved.undoStack().count(), 1);
		TEST_COMPARE(moved.undoStack().text(0), QString("edit.move"));
		TEST_ASSERT(moved.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(moved) == before);
	}

	// R, R, Shift+M during move mode: the part as with the keys before a drag (mirror after two turns = mirror, then two
	// turns the other way), one undo step.
	TEST_FUNCTION(turnsAndMirrorAsTheKeys)
	{
		TEST_START;
		using namespace MoveModeTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession moved;
		ProjectSession keyed;
		for (ProjectSession* session : { &moved, &keyed })
			TEST_ASSERT(session->run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		std::unique_ptr<MoveMode> mode = MoveMode::forElements(moved.context().project, moved.context().project.root, moved.context().sheet, { kCoil });
		TEST_ASSERT(mode != nullptr);
		if (!mode)
			return;
		mode->rotate();
		TEST_COMPARE(mode->turns(), 1);
		mode->setOffset(QPoint(20, 0));
		mode->rotate();
		mode->mirror();
		TEST_COMPARE(mode->turns(), 2);
		TEST_ASSERT(mode->mirrored());
		TEST_ASSERT(mode->valid());
		TEST_COMPARE(mode->ghostBlock()->instance(kCoil)->position, QPoint(28, 17));
		TEST_ASSERT(mode->commit(moved, runner(moved)));
		TEST_COMPARE(moved.undoStack().count(), 1);

		const QVariantList coil{ qulonglong(kCoil) };
		TEST_ASSERT(keyed.run(QStringLiteral("edit.rotate"), { { "elements", coil } }).ok);
		TEST_ASSERT(keyed.run(QStringLiteral("edit.rotate"), { { "elements", coil } }).ok);
		TEST_ASSERT(keyed.run(QStringLiteral("edit.mirror"), { { "elements", coil } }).ok);
		TEST_ASSERT(keyed.run(QStringLiteral("edit.move"), { { "elements", coil }, { "dx", 20 }, { "dy", 0 } }).ok);
		const Instance* a = rootOf(moved).instance(kCoil);
		const Instance* b = rootOf(keyed).instance(kCoil);
		TEST_ASSERT(a && b && a->position == b->position && a->rotation == b->rotation && a->mirrored == b->mirrored);
		// The wires follow by the commands of Shift+M, then R twice: the route of the attached wires depends on the
		// order of the steps (R, R, Shift+M routes them differently), the part's place and turn do not.
		ProjectSession ordered;
		TEST_ASSERT(ordered.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(ordered.run(QStringLiteral("edit.mirror"), { { "elements", coil } }).ok);
		TEST_ASSERT(ordered.run(QStringLiteral("edit.rotate"), { { "elements", coil }, { "steps", 2 } }).ok);
		TEST_ASSERT(ordered.run(QStringLiteral("edit.move"), { { "elements", coil }, { "dx", 20 }, { "dy", 0 } }).ok);
		TEST_ASSERT(rootOf(moved) == rootOf(ordered));
	}

	// M and a click in place: no step. Elements of another sheet do not float.
	TEST_FUNCTION(nothingChangedNoStep)
	{
		TEST_START;
		using namespace MoveModeTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QUuid root = session.context().project.root;
		TEST_ASSERT(MoveMode::forElements(session.context().project, root, session.context().sheet, {}) == nullptr);
		TEST_ASSERT(MoveMode::forElements(session.context().project, root, session.context().sheet + 999, { kCoil }) == nullptr);
		std::unique_ptr<MoveMode> mode = MoveMode::forElements(session.context().project, root, session.context().sheet, { kCoil });
		TEST_ASSERT(mode && mode->valid());
		if (!mode)
			return;
		const Definition* ghost = mode->ghostBlock();
		TEST_ASSERT(ghost && ghost->sheet(session.context().sheet)->instances().empty());	// nothing changes: an empty ghost
		TEST_ASSERT(mode->commit(session, runner(session)));
		TEST_COMPARE(session.undoStack().count(), 0);
	}

	// A fragment floats without being pasted; the commit is one edit.paste at the moved place, one step.
	TEST_FUNCTION(pasteIsOneStep)
	{
		TEST_START;
		using namespace MoveModeTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const CommandResult copied = session.run(QStringLiteral("edit.copy"), { { "elements", QVariantList{ qulonglong(kCoil) } } });
		TEST_ASSERT(copied.ok);
		const QByteArray before = bytesOf(session);
		const std::size_t instances = rootOf(session).sheets().front().instances().size();

		std::unique_ptr<MoveMode> mode = MoveMode::forFragment(session.context().project, session.context().project.root, session.context().sheet,
															   copied.data.toString().toUtf8(), QPoint(40, 10), QStringLiteral("edit.duplicate"));
		TEST_ASSERT(mode && mode->pasting() && mode->valid());
		if (!mode)
			return;
		TEST_ASSERT(MoveMode::forFragment(session.context().project, session.context().project.root, session.context().sheet, "{]", QPoint(), {}) == nullptr);
		TEST_ASSERT(bytesOf(session) == before);
		mode->setOffset(QPoint(2, 4));
		TEST_COMPARE(int(mode->ghostBlock()->sheet(session.context().sheet)->instances().size()), 1);
		TEST_COMPARE(mode->ghostBlock()->sheet(session.context().sheet)->instances().front().position, QPoint(42, 14));
		TEST_ASSERT(mode->commit(session, runner(session)));
		TEST_COMPARE(int(rootOf(session).sheets().front().instances().size()), int(instances + 1));
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_COMPARE(session.undoStack().text(0), QString("edit.duplicate"));
		const std::vector<Id> pasted = session.context().selection;
		TEST_ASSERT(pasted.size() == 1 && rootOf(session).instance(pasted.front()) && rootOf(session).instance(pasted.front())->position == QPoint(42, 14));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
	}

	// A turned paste turns about the fragment's pivot (the instance origin), which keeps its place.
	TEST_FUNCTION(turnedPasteKeepsThePivot)
	{
		TEST_START;
		using namespace MoveModeTestHelpers;
		using namespace ProjectSessionTestHelpers;
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const CommandResult copied = session.run(QStringLiteral("edit.copy"), { { "elements", QVariantList{ qulonglong(kCoil) } } });
		TEST_ASSERT(copied.ok);
		QPoint anchor;
		const QByteArray turned = MoveMode::turnFragment(copied.data.toString().toUtf8(), 1, true, &anchor);
		Project fragment;
		Diagnostic problem;
		TEST_ASSERT(readFragment(turned, fragment, problem));
		TEST_ASSERT(fragmentSheet(fragment) && fragmentSheet(fragment)->instances().front().rotation == 90 && fragmentSheet(fragment)->instances().front().mirrored);

		std::unique_ptr<MoveMode> mode = MoveMode::forFragment(session.context().project, session.context().project.root, session.context().sheet,
															   copied.data.toString().toUtf8(), QPoint(40, 10), QStringLiteral("edit.paste"));
		TEST_ASSERT(mode != nullptr);
		if (!mode)
			return;
		mode->rotate();
		TEST_ASSERT(mode->valid());
		TEST_ASSERT(mode->commit(session, runner(session)));
		const std::vector<Id> pasted = session.context().selection;
		const Instance* placed = pasted.size() == 1 ? rootOf(session).instance(pasted.front()) : nullptr;
		TEST_ASSERT(placed && placed->position == QPoint(40, 10) && placed->rotation == 90);
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_COMPARE(session.undoStack().text(0), QString("edit.paste"));
	}
};

TEST_INSTANTIATE(TST_moveMode);
