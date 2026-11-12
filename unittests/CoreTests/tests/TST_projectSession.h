// @file TST_projectSession.h
// @brief Tests of the ProjectSession (T-031): undo and redo restore the project byte for byte, the clean state
// follows save and undo, the undo limit, undo refused while simulating, frames delivered on the session's thread,
// coalesced, and dropped when the runner goes; edit.setActionBinding on several instances in one step (T-046).
// No sleeps: waits are a bounded local event loop.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

namespace ProjectSessionTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	inline QByteArray bytesOf(const ProjectSession& session)
	{
		return writeProject(session.context().project);
	}

	inline qulonglong partWithTag(ProjectSession& session, const QString& tag)
	{
		for (const QVariant& part : session.run(QStringLiteral("query.parts")).data.toList())
			if (part.toMap().value(QStringLiteral("tag")).toString() == tag)
				return part.toMap().value(QStringLiteral("id")).toULongLong();
		return 0;
	}

	inline bool placeLamp(ProjectSession& session, int x)
	{
		return session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", x }, { "y", 10 } }).ok;
	}
}

class TST_projectSession : public UnitTest::Test
{
	TEST_CLASS(TST_projectSession)
public:
	TST_projectSession()
		: Test("TST_projectSession")
	{
		ADD_TEST(TST_projectSession::undoRedoRestoresExactly);
		ADD_TEST(TST_projectSession::placeWireDeleteUndoRedo);
		ADD_TEST(TST_projectSession::cleanFollowsSaveAndUndo);
		ADD_TEST(TST_projectSession::undoLimit);
		ADD_TEST(TST_projectSession::undoRefusedWhileSimulating);
		ADD_TEST(TST_projectSession::framesCoalescedAndDroppedOnStop);
		ADD_TEST(TST_projectSession::threadedFramesOnSessionThread);
		ADD_TEST(TST_projectSession::startPublishesFirstFrame);
		ADD_TEST(TST_projectSession::commandMetadata);
		ADD_TEST(TST_projectSession::selectionChangedByCommands);
		ADD_TEST(TST_projectSession::actionBindingOfSeveral);
	}

private:
	// T-027 bullet 1: every undo gives back the exact bytes before the edit, every redo the bytes after it.
	TEST_FUNCTION(undoRedoRestoresExactly)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		int documentChanges = 0;
		QObject::connect(&session, &ProjectSession::documentChanged, [&documentChanges](const QList<QUuid>& definitions) {
			if (!definitions.isEmpty())
				++documentChanges;
		});
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_COMPARE(documentChanges, 1);
		TEST_COMPARE(session.undoStack().count(), 0);

		std::vector<QByteArray> states{ bytesOf(session) };
		TEST_ASSERT(placeLamp(session, 40));
		states.push_back(bytesOf(session));
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 40, 8 }, QVariantList{ 40, 4 } } } }).ok);
		states.push_back(bytesOf(session));
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "P1" }, { "key", "ratedVoltage" }, { "value", 230.0 } }).ok);
		states.push_back(bytesOf(session));
		TEST_ASSERT(session.run(QStringLiteral("edit.setTag"), { { "device", "P1" }, { "tag", "H9" } }).ok);
		states.push_back(bytesOf(session));
		const qulonglong s2 = partWithTag(session, "S2");
		TEST_ASSERT(s2 != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.delete"), { { "element", s2 } }).ok);
		states.push_back(bytesOf(session));
		const int edits = int(states.size()) - 1;
		TEST_COMPARE(session.undoStack().count(), edits);
		TEST_COMPARE(documentChanges, 1 + edits);
		TEST_COMPARE(session.undoStack().text(0), QString("edit.place"));

		// A refused edit and a query push nothing.
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.place"), { { "definition", "No such part" }, { "x", 0 }, { "y", 0 } })),
					 QString("edit.unknownDefinition"));
		TEST_ASSERT(session.run(QStringLiteral("query.parts")).ok);
		TEST_COMPARE(session.undoStack().count(), edits);

		for (int k = edits; k > 0; --k)
		{
			TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
			TEST_ASSERT_M(bytesOf(session) == states[size_t(k - 1)], "undo of step " + std::to_string(k) + " is not exact");
		}
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.undo"))), QString("command.disabled"));
		for (int k = 1; k <= edits; ++k)
		{
			TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
			TEST_ASSERT_M(bytesOf(session) == states[size_t(k)], "redo of step " + std::to_string(k) + " is not exact");
		}
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.redo"))), QString("command.disabled"));
		TEST_COMPARE(documentChanges, 1 + 3 * edits);

		// A new edit after undo drops the redo branch.
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(placeLamp(session, 50));
		TEST_ASSERT(!session.isEnabled(QStringLiteral("edit.redo")));
		TEST_COMPARE(session.undoStack().count(), edits);
	}

	// T-027: place a lamp, draw a wire to it, delete the lamp; three undos and three redos through edit.undo and
	// edit.redo, with the sheet's content checked after each step (the lamp keeps its id and position).
	TEST_FUNCTION(placeWireDeleteUndoRedo)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QUuid root = session.context().project.root;
		const auto sheet = [&session, &root]() -> const Sheet& { return session.context().project.definition(root)->sheets().front(); };
		const std::size_t instances = sheet().instances().size();
		const std::size_t wires = sheet().wires().size();
		const auto has = [&](std::size_t instanceCount, std::size_t wireCount, Id lamp, bool lampThere)
		{
			const Instance* found = lamp != 0 ? session.context().project.definition(root)->instance(lamp) : nullptr;
			return sheet().instances().size() == instanceCount && sheet().wires().size() == wireCount
				   && (found != nullptr) == lampThere && (!found || found->position == QPoint(40, 10));
		};

		std::vector<QByteArray> states{ bytesOf(session) };
		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 40 }, { "y", 10 } });
		TEST_ASSERT(placed.ok);
		const Id lamp = Id(placed.data.toULongLong());
		TEST_ASSERT(has(instances + 1, wires, lamp, true));
		states.push_back(bytesOf(session));
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 40, 8 }, QVariantList{ 40, 4 } } } }).ok);
		TEST_ASSERT(has(instances + 1, wires + 1, lamp, true));
		states.push_back(bytesOf(session));
		TEST_ASSERT(session.run(QStringLiteral("edit.delete"), { { "element", qulonglong(lamp) } }).ok);
		TEST_ASSERT(has(instances, wires + 1, lamp, false));	// the wire stays
		states.push_back(bytesOf(session));
		TEST_COMPARE(session.undoStack().count(), 3);

		// After undo k (and before redo k) the document is as it was after step 3 - k.
		const struct
		{
			std::size_t instances;
			std::size_t wires;
			bool lamp;
		} expected[] = { { instances, wires, false }, { instances + 1, wires, true }, { instances + 1, wires + 1, true }, { instances, wires + 1, false } };
		for (int k = 2; k >= 0; --k)
		{
			TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
			const auto& e = expected[std::size_t(k)];
			TEST_ASSERT_M(has(e.instances, e.wires, lamp, e.lamp), "after undo to step " + std::to_string(k));
			TEST_ASSERT_M(bytesOf(session) == states[std::size_t(k)], "undo to step " + std::to_string(k) + " is not exact");
		}
		TEST_ASSERT(!session.isEnabled(QStringLiteral("edit.undo")));
		for (int k = 1; k <= 3; ++k)
		{
			TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
			const auto& e = expected[std::size_t(k)];
			TEST_ASSERT_M(has(e.instances, e.wires, lamp, e.lamp), "after redo of step " + std::to_string(k));
			TEST_ASSERT_M(bytesOf(session) == states[std::size_t(k)], "redo of step " + std::to_string(k) + " is not exact");
		}
		TEST_ASSERT(!session.isEnabled(QStringLiteral("edit.redo")));
	}

	TEST_FUNCTION(cleanFollowsSaveAndUndo)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		std::vector<bool> reported;
		QObject::connect(&session, &ProjectSession::cleanChanged, [&reported](bool clean) { reported.push_back(clean); });

		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(placeLamp(session, 40));
		TEST_ASSERT(!session.isClean());
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", dir.filePath("latch.csim") } }).ok);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(!session.isClean());
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(placeLamp(session, 50));
		TEST_ASSERT(!session.isClean());
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(reported == std::vector<bool>({ false, true, false, true, false, true }));

		// Opening a file starts clean with an empty stack.
		TEST_ASSERT(placeLamp(session, 60));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(session.isClean());
		TEST_COMPARE(session.undoStack().count(), 0);
		TEST_ASSERT(!session.isEnabled(QStringLiteral("edit.undo")));
	}

	TEST_FUNCTION(undoLimit)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		TEST_COMPARE(session.undoLimit(), 200);
		TEST_COMPARE(session.undoStack().undoLimit(), 200);
		session.setUndoLimit(3);
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QByteArray opened = bytesOf(session);
		TEST_ASSERT(placeLamp(session, 40));
		const QByteArray afterFirst = bytesOf(session);
		for (int x : { 44, 48, 52, 56 })
			TEST_ASSERT(placeLamp(session, x));
		TEST_COMPARE(session.undoStack().count(), 3);
		int undone = 0;
		while (session.run(QStringLiteral("edit.undo")).ok)
			++undone;
		TEST_COMPARE(undone, 3);
		TEST_ASSERT(bytesOf(session) != opened);
		// Two steps were dropped: the oldest kept one starts after the second edit.
		TEST_ASSERT(bytesOf(session) != afterFirst);

		// A limit set while the stack has steps applies at the next file.open.
		session.setUndoLimit(2);
		TEST_COMPARE(session.undoLimit(), 2);
		TEST_COMPARE(session.undoStack().undoLimit(), 3);
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_COMPARE(session.undoStack().undoLimit(), 2);
		for (int x : { 40, 44, 48 })
			TEST_ASSERT(placeLamp(session, x));
		TEST_COMPARE(session.undoStack().count(), 2);
	}

	TEST_FUNCTION(undoRefusedWhileSimulating)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		std::vector<bool> modes;
		QObject::connect(&session, &ProjectSession::modeChanged, [&modes](bool simulating) { modes.push_back(simulating); });
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(placeLamp(session, 40));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.context().simulating() && !session.context().runner->threaded());
		const QByteArray running = bytesOf(session);
		TEST_ASSERT(!session.isEnabled(QStringLiteral("edit.undo")));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.undo"))), QString("command.disabled"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.redo"))), QString("command.disabled"));
		TEST_ASSERT(bytesOf(session) == running);
		TEST_COMPARE(session.undoStack().index(), 1);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(modes == std::vector<bool>({ true, false }));
	}

	// Unthreaded, so the queued calls are exactly predictable: one per burst of frames, none after sim.stop.
	TEST_FUNCTION(framesCoalescedAndDroppedOnStop)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		int frames = 0;
		double lastTime = -1;
		QObject::connect(&session, &ProjectSession::framePublished, [&](const std::shared_ptr<const Frame>& frame) {
			++frames;
			lastTime = frame ? frame->time : -1;
		});
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.step"), { { "count", 5 } }).ok);
		const CommandResult advanced = session.run(QStringLiteral("sim.advance"), { { "seconds", 0.5 } });
		TEST_ASSERT(advanced.ok);
		TEST_COMPARE(frames, 0);	// nothing is delivered synchronously
		QCoreApplication::processEvents();
		TEST_COMPARE(frames, 1);
		TEST_COMPARE_F(lastTime, advanced.data.toDouble(), 1e-12);
		QCoreApplication::processEvents();
		TEST_COMPARE(frames, 1);

		// A call queued for a runner that sim.stop dropped is discarded; a new run gets its frames again.
		TEST_ASSERT(session.run(QStringLiteral("sim.step")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QCoreApplication::processEvents();
		TEST_COMPARE(frames, 1);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.step")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QCoreApplication::processEvents();
		TEST_COMPARE(frames, 2);	// the start frame of the new run (T-033)
		TEST_COMPARE_F(lastTime, 0.0, 1e-12);
		TEST_ASSERT(session.run(QStringLiteral("sim.step")).ok);
		QCoreApplication::processEvents();
		TEST_COMPARE(frames, 3);

		// The session goes away with a call still queued.
		{
			ProjectSession shortLived;
			TEST_ASSERT(shortLived.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
			TEST_ASSERT(shortLived.run(QStringLiteral("sim.start")).ok);
			TEST_ASSERT(shortLived.run(QStringLiteral("sim.step")).ok);
		}
		QCoreApplication::processEvents();
	}

	TEST_FUNCTION(threadedFramesOnSessionThread)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		session.setThreaded(true);
		int frames = 0;
		bool otherThread = false;
		QEventLoop loop;
		QObject::connect(&session, &ProjectSession::framePublished, [&](const std::shared_ptr<const Frame>& frame) {
			++frames;
			otherThread = otherThread || QThread::currentThread() != session.thread() || !frame;
			if (frames >= 3)
				loop.quit();
		});
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start"), { { "speed", 0.0 } }).ok);
		TEST_ASSERT(session.context().runner && session.context().runner->threaded());
		QTimer::singleShot(10000, &loop, &QEventLoop::quit);	// bound only; the frames end the loop long before
		if (frames < 3)
			loop.exec();
		TEST_ASSERT_M(frames >= 3, "no frames delivered within 10 s");
		TEST_ASSERT(!otherThread);

		// Stop while the worker keeps queuing calls: none of them arrives afterwards, nothing crashes.
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		const int atStop = frames;
		QCoreApplication::processEvents();
		TEST_COMPARE(frames, atStop);

		// Threaded explicitly off overrides the session option.
		TEST_ASSERT(session.run(QStringLiteral("sim.start"), { { "threaded", false } }).ok);
		TEST_ASSERT(!session.context().runner->threaded());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// T-033 (carry-over from T-031): sim.start used to start a threaded run before the session set its listener, so
	// the first frames could be missed and a view stayed without a frame until the next one. The session now queues
	// one delivery of the latest frame for every new runner; unthreaded that is the start frame, without any step.
	TEST_FUNCTION(startPublishesFirstFrame)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		std::vector<std::shared_ptr<const Frame>> received;
		QObject::connect(&session, &ProjectSession::framePublished,
						 [&received](const std::shared_ptr<const Frame>& frame) { received.push_back(frame); });
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(received.empty());	// queued, not synchronous
		QCoreApplication::processEvents();
		TEST_COMPARE(received.size(), size_t(1));
		TEST_ASSERT(received.front() && received.front() == session.context().runner->frame());
		TEST_COMPARE_F(received.front()->time, 0.0, 1e-12);
		QCoreApplication::processEvents();
		TEST_COMPARE(received.size(), size_t(1));	// once, not on every event loop pass

		// Threaded and paused at once: the frame reached before the pause still arrives.
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		session.setThreaded(true);
		received.clear();
		TEST_ASSERT(session.run(QStringLiteral("sim.start"), { { "speed", 0.0 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.pause")).ok);
		QCoreApplication::processEvents();
		TEST_ASSERT(!received.empty());
		TEST_ASSERT(received.back() == session.context().runner->frame());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	TEST_FUNCTION(commandMetadata)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		for (const CommandInfo& info : session.registry().all())
			TEST_ASSERT_M(!info.title.isEmpty(), "command " + info.id.toStdString() + " has no title");
		const CommandInfo* undo = session.registry().info(QStringLiteral("edit.undo"));
		TEST_ASSERT(undo && undo->defaultShortcut == QKeySequence(Qt::CTRL | Qt::Key_Z) && undo->icon == ":/icons/commands/edit.undo.svg");
		const CommandInfo* open = session.registry().info(QStringLiteral("file.open"));
		TEST_ASSERT(open && open->title == "Open" && open->defaultShortcut == QKeySequence(Qt::CTRL | Qt::Key_O));
		const CommandInfo* start = session.registry().info(QStringLiteral("sim.start"));
		TEST_ASSERT(start && start->defaultShortcut == QKeySequence(Qt::Key_Space));
		const CommandInfo* query = session.registry().info(QStringLiteral("query.speed"));
		TEST_ASSERT(query && query->defaultShortcut.isEmpty() && query->icon.isEmpty());
	}

	// T-045: a command that drops selected ids (edit.delete, undo, redo, file.open) emits selectionChanged; one that
	// keeps the selection does not.
	TEST_FUNCTION(selectionChangedByCommands)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		int changes = 0;
		QObject::connect(&session, &ProjectSession::selectionChanged, [&changes]() { ++changes; });
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_COMPARE(changes, 0);	// nothing was selected
		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 40 }, { "y", 10 } });
		TEST_ASSERT(placed.ok);
		const Id lamp = Id(placed.data.toULongLong());
		session.setSelection({ lamp });
		TEST_COMPARE(changes, 1);

		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "key", "ratedVoltage" }, { "value", 230.0 } }).ok);
		TEST_COMPARE(changes, 1);
		TEST_ASSERT(session.run(QStringLiteral("edit.delete")).ok);
		TEST_ASSERT(session.context().selection.empty());
		TEST_COMPARE(changes, 2);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);	// the lamp is back, not selected
		TEST_COMPARE(changes, 2);

		session.setSelection({ lamp });
		TEST_COMPARE(changes, 3);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);	// undoes setParameter: the lamp stays
		TEST_COMPARE(changes, 3);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);	// undoes the place: the id goes
		TEST_ASSERT(session.context().selection.empty());
		TEST_COMPARE(changes, 4);
	}

	// T-046: edit.setActionBinding takes a list of instances (notation or ids, default the selection) and sets them
	// in one undo step; a refusal on one of them leaves all unchanged.
	TEST_FUNCTION(actionBindingOfSeveral)
	{
		TEST_START;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const qulonglong s1 = partWithTag(session, "S1");
		const qulonglong s2 = partWithTag(session, "S2");
		TEST_ASSERT(s1 != 0 && s2 != 0);
		const QUuid root = session.context().project.root;
		const auto bindingOf = [&session, &root](qulonglong id) -> std::optional<ActionBinding> {
			const Instance* instance = session.context().project.definition(root)->instance(Id(id));
			if (!instance || !instance->actions.count(Keys::kSwitchManual))
				return std::nullopt;
			return instance->actions.at(Keys::kSwitchManual);
		};
		const QByteArray before = bytesOf(session);
		const QVariantList f5{ QVariantMap{ { "kind", "key" }, { "key", "F5" } } };

		TEST_ASSERT(session.run(QStringLiteral("edit.setActionBinding"), { { "instance", QVariantList{ "S1", s2 } }, { "key", "switchManual" }, { "binding", f5 } }).ok);
		TEST_COMPARE(session.undoStack().count(), 1);
		for (qulonglong id : { s1, s2 })
		{
			const std::optional<ActionBinding> binding = bindingOf(id);
			TEST_ASSERT(binding && binding->size() == 1 && binding->front().kind == ActionSource::Kind::Key && binding->front().key == QStringLiteral("F5")
						&& binding->front().mode == ActionSource::Mode::Hold);
		}
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(!bindingOf(s1) && !bindingOf(s2));
		TEST_ASSERT(bytesOf(session) == before);

		// A lamp has no switchManual: refused, S1 stays unchanged, no undo step.
		const CommandResult refused = session.run(QStringLiteral("edit.setActionBinding"),
												  { { "instance", QVariantList{ s1, "H1" } }, { "key", "switchManual" }, { "binding", f5 } });
		TEST_COMPARE(firstCode(refused), QString("edit.unknownKey"));
		TEST_ASSERT(!bindingOf(s1));
		TEST_COMPARE(session.undoStack().count(), 1);	// the undone step is still on the stack (redo)
		TEST_ASSERT(bytesOf(session) == before);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setActionBinding"), { { "instance", QVariantList{} }, { "key", "switchManual" } })),
					 QString("edit.noElements"));

		// Without instance: the selection; without binding: back to the default.
		session.setSelection({ Id(s1), Id(s2) });
		TEST_ASSERT(session.run(QStringLiteral("edit.setActionBinding"),
								{ { "key", "switchManual" }, { "binding", QVariantList{ QVariantMap{ { "kind", "mouse" }, { "mode", "toggle" } } } } }).ok);
		TEST_ASSERT(bindingOf(s1) && bindingOf(s1)->front().mode == ActionSource::Mode::Toggle && bindingOf(s2) == bindingOf(s1));
		TEST_ASSERT(session.run(QStringLiteral("edit.setActionBinding"), { { "key", "switchManual" } }).ok);
		TEST_ASSERT(!bindingOf(s1) && !bindingOf(s2));
		TEST_ASSERT(bytesOf(session) == before);
	}
};

TEST_INSTANTIATE(TST_projectSession);
