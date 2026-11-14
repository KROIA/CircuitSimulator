// @file TST_blockLock.h
// @brief Locked blocks (T-085; A17, 04 section 8): the file keeps a locked block's body protected and restores it (same
// bytes again), no tag inside it shows in the file, the locked nested example simulates like the unlocked one,
// block.lock and block.unlock are one undo step each, view.open into a locked block is refused, and copy, paste and
// library.export keep the lock.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_library.h"
#include "tests/TST_simulation.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace BlockLockTestHelpers
{
	using namespace CircuitSimulator;

	inline QUuid stageId()
	{
		return LibraryTestHelpers::stableId("example:nested:timerStage");
	}

	inline QUuid lightId()
	{
		return LibraryTestHelpers::stableId("example:nested:delayedLight");
	}

	inline QString text(const QUuid& id)
	{
		return id.toString(QUuid::WithoutBraces);
	}

	// The nested example; with `locked` its two blocks are locked and the project went through the file once.
	inline Project nestedExample(bool locked)
	{
		Project project = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kNestedPath);
		if (!locked || !project.definition(stageId()) || !project.definition(lightId()))
			return project;
		project.definition(stageId())->locked = true;
		project.definition(lightId())->locked = true;
		Project read;
		Diagnostic error;
		return readProject(writeProject(project), read, error) ? read : Project();
	}

	// The instance of the root sheet bound to the device `tag`; 0 when there is none.
	inline Id rootInstance(const Project& project, const QString& tag)
	{
		const Definition* root = project.definition(project.root);
		for (const Sheet& sheet : root ? root->sheets() : std::vector<Sheet>())
			for (const Instance& instance : sheet.instances())
				if (const Device* device = root->device(instance.device()); device && device->tag == tag)
					return instance.id();
		return 0;
	}

	// `bytes` with the first definition of id `id` changed by `change`.
	template <typename Change>
	QByteArray withDefinition(const QByteArray& bytes, const QUuid& id, Change change)
	{
		QJsonObject root = QJsonDocument::fromJson(bytes).object();
		QJsonArray definitions = root.value("definitions").toArray();
		for (qsizetype k = 0; k < definitions.size(); ++k)
		{
			QJsonObject definition = definitions[k].toObject();
			if (definition.value("id").toString() != text(id))
				continue;
			change(definition);
			definitions[k] = definition;
			break;
		}
		root["definitions"] = definitions;
		return QJsonDocument(root).toJson();
	}

	inline QString refusal(const QByteArray& bytes)
	{
		Project project;
		Diagnostic error;
		return readProject(bytes, project, error) ? QString() : error.code;
	}
}

class TST_blockLock : public UnitTest::Test
{
	TEST_CLASS(TST_blockLock)
public:
	TST_blockLock()
		: Test("TST_blockLock")
	{
		ADD_TEST(TST_blockLock::fileRoundTrip);
		ADD_TEST(TST_blockLock::damagedBlobRefused);
		ADD_TEST(TST_blockLock::lockedNestedSimulatesSame);
		ADD_TEST(TST_blockLock::lockUnlockUndo);
		ADD_TEST(TST_blockLock::copyPasteAndExportKeepLock);
		ADD_TEST(TST_blockLock::defaultIsSelectedBlockInstance);
		ADD_TEST(TST_blockLock::recursiveLockOneStep);
	}

private:
	// A locked block is written with `locked` and `protected` and its readable ports; its device tag is not in the file.
	// Reading restores the body; writing again gives the same bytes. Unlocked, the tag shows again.
	TEST_FUNCTION(fileRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockLockTestHelpers;

		Project project = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kNestedPath);
		Definition* stage = project.definition(stageId());
		TEST_ASSERT(stage && project.definition(lightId()));
		if (!stage)
			return;
		const QString secret = QStringLiteral("Kq7secret");
		Device* timer = nullptr;
		for (const Device& device : stage->devices())
			if (device.tag == QLatin1String("T1"))
				timer = stage->device(device.id());
		TEST_ASSERT(timer != nullptr);
		if (!timer)
			return;
		timer->tag = secret;
		TEST_ASSERT(writeProject(project).contains(secret.toUtf8()));

		stage->locked = true;
		const QByteArray bytes = writeProject(project);
		TEST_ASSERT(!bytes.contains(secret.toUtf8()));
		TEST_ASSERT(bytes.contains("\"locked\": true") && bytes.contains("\"protected\": \"") && bytes.contains("\"ports\": ["));
		const QJsonObject written = [&]() {
			for (const QJsonValue& value : QJsonDocument::fromJson(bytes).object().value("definitions").toArray())
				if (value.toObject().value("id").toString() == text(stageId()))
					return value.toObject();
			return QJsonObject();
		}();
		TEST_ASSERT(!written.contains("sheets") && !written.contains("devices") && !written.contains("nextId"));
		TEST_ASSERT(written.contains("parameters") && written.contains("appearance") && written.contains("name"));
		QStringList ports;
		for (const QJsonValue& port : written.value("ports").toArray())
			ports << port.toObject().value("name").toString();
		TEST_COMPARE(ports.join(' '), QString("start out M"));

		Project loaded;
		Diagnostic error;
		TEST_ASSERT_M(readProject(bytes, loaded, error), LibraryTestHelpers::describe(error));
		TEST_ASSERT(loaded.definition(stageId()) && *loaded.definition(stageId()) == *stage);
		TEST_ASSERT(loaded.definition(stageId())->locked);
		TEST_ASSERT(writeProject(loaded) == bytes);

		loaded.definition(stageId())->locked = false;
		const QByteArray open = writeProject(loaded);
		TEST_ASSERT(open.contains(secret.toUtf8()) && !open.contains("\"protected\"") && !open.contains("\"locked\""));
	}

	// A broken blob, a blob on a part, or a body key beside the blob refuses the file with file.invalid; a blob that
	// declares a body above kMaxProtectedBytes with file.tooLarge.
	TEST_FUNCTION(damagedBlobRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockLockTestHelpers;

		Project project = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kNestedPath);
		TEST_ASSERT(project.definition(stageId()));
		if (!project.definition(stageId()))
			return;
		project.definition(stageId())->locked = true;
		const QByteArray bytes = writeProject(project);
		TEST_COMPARE(refusal(bytes), QString());
		TEST_COMPARE(refusal(withDefinition(bytes, stageId(), [](QJsonObject& d) { d["protected"] = "not base64 !"; })), QString("file.invalid"));
		TEST_COMPARE(refusal(withDefinition(bytes, stageId(), [](QJsonObject& d) { d["protected"] = QString::fromLatin1(qCompress(QByteArray("not json")).toBase64()); })),
					 QString("file.invalid"));
		// "plain" is no qCompress output: its first four bytes declare far more than the cap.
		TEST_COMPARE(refusal(withDefinition(bytes, stageId(), [](QJsonObject& d) { d["protected"] = QString::fromLatin1(QByteArray("plain").toBase64()); })),
					 QString("file.tooLarge"));
		TEST_COMPARE(refusal(withDefinition(bytes, stageId(), [](QJsonObject& d) { d["sheets"] = QJsonArray(); })), QString("file.invalid"));
		const QUuid lamp = LibraryTestHelpers::stableId("lamp");
		const QString stageBlob = [&]() {
			for (const QJsonValue& value : QJsonDocument::fromJson(bytes).object().value("definitions").toArray())
				if (value.toObject().value("id").toString() == text(stageId()))
					return value.toObject().value("protected").toString();
			return QString();
		}();
		TEST_ASSERT(!stageBlob.isEmpty());
		TEST_COMPARE(refusal(withDefinition(bytes, lamp, [&stageBlob](QJsonObject& d) { d["protected"] = stageBlob; })), QString("file.invalid"));
	}

	// The nested example with both blocks locked (through the file) compiles and runs step by step like the unlocked one.
	TEST_FUNCTION(lockedNestedSimulatesSame)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockLockTestHelpers;
		using SimulationTestHelpers::flag;
		using SimulationTestHelpers::number;
		using SimulationTestHelpers::post;

		const Project plain = nestedExample(false);
		const Project locked = nestedExample(true);
		TEST_ASSERT(locked.definition(lightId()) && locked.definition(lightId())->locked && locked.definition(stageId())->locked);
		const CompileResult a = compile(plain, plain.root);
		const CompileResult b = compile(locked, locked.root);
		TEST_ASSERT(a.model && b.model && a.diagnostics.empty() && b.diagnostics.empty());
		if (!a.model || !b.model)
			return;
		Simulation first(a.model);
		Simulation second(b.model);
		const char* watched[] = { "A1/H1.on", "A2/H1.on", "A1/A3/T1.output", "A2/A3/T1.output" };
		int differences = 0;
		bool lit = false;
		for (int step = 0; step < 7000; ++step)
		{
			if (step == 500 || step == 1000)
			{
				const char* sw = step == 500 ? "S1.switchManual" : "S2.switchManual";
				post(first, plain, sw, Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
				post(second, locked, sw, Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
			}
			first.advance(0.001);
			second.advance(0.001);
			for (const char* signal : watched)
				differences += flag(first, plain, signal) != flag(second, locked, signal) ? 1 : 0;
			differences += number(first, plain, "A1/H1.X1") != number(second, locked, "A1/H1.X1") ? 1 : 0;
			lit = flag(second, locked, "A2/H1.on");
		}
		TEST_COMPARE(differences, 0);
		TEST_ASSERT(lit);
	}

	// block.lock and block.unlock: one undo step each, none when nothing changes; view.open into the locked block is
	// refused (edit.locked) while staying in it is not; refusals for the root, a part and an unknown name.
	TEST_FUNCTION(lockUnlockUndo)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace BlockLockTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kNestedPath }, { "untitled", true } }).ok);
		const Project& project = session.context().project;
		const auto lightLocked = [&project]() { return project.definition(lightId()) && project.definition(lightId())->locked; };
		const int steps = session.undoStack().count();

		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", "Delayed light" } }).ok);
		TEST_ASSERT(lightLocked());
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", text(lightId()) } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);

		const CommandResult byDefinition = session.run(QStringLiteral("view.open"), { { "definition", "Delayed light" } });
		TEST_COMPARE(firstCode(byDefinition), QString("edit.locked"));
		TEST_COMPARE(byDefinition.diagnostics.front().arguments, QStringList({ text(lightId()), "Delayed light" }));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("view.open"), { { "path", "A1" } })), QString("edit.locked"));
		TEST_ASSERT(session.context().block == project.root);
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A1/A3" } }).ok);	// Timer stage itself is not locked

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(!lightLocked());
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(lightLocked());
		TEST_ASSERT(session.run(QStringLiteral("block.unlock"), { { "definition", "Delayed light" } }).ok);
		TEST_ASSERT(!lightLocked());
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		TEST_ASSERT(session.run(QStringLiteral("block.unlock"), { { "definition", "Delayed light" } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(lightLocked());
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(!lightLocked());

		// Locked while shown (the default is the current block): the location may stay, e.g. move to another sheet.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A1" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("block.lock")).ok);
		TEST_ASSERT(lightLocked());
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "sheet", qulonglong(session.context().sheet) } }).ok);
		TEST_ASSERT(session.context().block == lightId());

		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.lock"), { { "definition", text(project.root) } })), QString("edit.rootDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.lock"), { { "definition", text(LibraryTestHelpers::stableId("lamp")) } })),
					 QString("edit.notBlock"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.unlock"), { { "definition", "No such block" } })), QString("edit.unknownDefinition"));
	}

	// The copied fragment, the pasted definition and the exported library all keep the lock.
	TEST_FUNCTION(copyPasteAndExportKeepLock)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace BlockLockTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kNestedPath }, { "untitled", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", "Delayed light" } }).ok);
		const Id a1 = rootInstance(session.context().project, QStringLiteral("A1"));
		TEST_ASSERT(a1 != 0);

		const CommandResult copied = session.run(QStringLiteral("edit.copy"), { { "elements", QVariantList{ qulonglong(a1) } } });
		TEST_ASSERT(copied.ok);
		const QString fragmentText = copied.data.toString();
		TEST_ASSERT(fragmentText.contains("\"protected\""));
		Project fragment;
		Diagnostic problem;
		TEST_ASSERT(readFragment(fragmentText.toUtf8(), fragment, problem));
		TEST_ASSERT(fragment.definition(lightId()) && fragment.definition(lightId())->locked);

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString file = dir.filePath("locked.csim");
		const CommandResult exported = session.run(QStringLiteral("library.export"), { { "definition", "Delayed light" }, { "file", file } });
		TEST_ASSERT_M(exported.ok, firstCode(exported).toStdString());
		Project library;
		TEST_ASSERT(loadLibrary(file, library, problem));
		TEST_ASSERT(library.definition(lightId()) && library.definition(lightId())->locked);
		TEST_ASSERT(library.definition(stageId()) && !library.definition(stageId())->locked);

		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(!session.context().project.definition(lightId()));
		TEST_ASSERT(session.run(QStringLiteral("edit.paste"), { { "fragment", fragmentText }, { "at", QVariantList{ 10, 10 } } }).ok);
		const Definition* pasted = session.context().project.definition(lightId());
		TEST_ASSERT(pasted && pasted->locked && !pasted->sheets().empty());
	}

	// T-096: without `definition`, block.lock and block.unlock take the block of the single selected instance; with a
	// part, several or no instances selected, the current block.
	TEST_FUNCTION(defaultIsSelectedBlockInstance)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace BlockLockTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kNestedPath }, { "untitled", true } }).ok);
		const Project& project = session.context().project;
		const Id a1 = rootInstance(project, QStringLiteral("A1"));
		const Id a2 = rootInstance(project, QStringLiteral("A2"));
		const Id s1 = rootInstance(project, QStringLiteral("S1"));
		TEST_ASSERT(a1 != 0 && a2 != 0 && s1 != 0);

		session.setSelection({ a1 });
		TEST_ASSERT(session.run(QStringLiteral("block.lock")).ok);
		TEST_ASSERT(project.definition(lightId())->locked && !project.definition(stageId())->locked);
		session.setSelection({ a1 });
		TEST_ASSERT(session.run(QStringLiteral("block.unlock")).ok);
		TEST_ASSERT(!project.definition(lightId())->locked);

		// The current block is the root: a part, two instances or nothing selected falls back to it (refused).
		for (const std::vector<Id>& selection : { std::vector<Id>{ s1 }, std::vector<Id>{ a1, a2 }, std::vector<Id>{} })
		{
			session.setSelection(selection);
			TEST_COMPARE(firstCode(session.run(QStringLiteral("block.lock"))), QString("edit.rootDefinition"));
		}

		// Inside A1 with A3 selected: the Timer stage, not the shown Delayed light.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A1" } }).ok);
		const Definition* light = project.definition(lightId());
		Id a3 = 0;
		for (const Sheet& sheet : light->sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.definition == stageId())
					a3 = instance.id();
		TEST_ASSERT(a3 != 0);
		session.setSelection({ a3 });
		TEST_ASSERT(session.run(QStringLiteral("block.lock")).ok);
		TEST_ASSERT(project.definition(stageId())->locked && !project.definition(lightId())->locked);
		session.setSelection({});
		TEST_ASSERT(session.run(QStringLiteral("block.lock")).ok);
		TEST_ASSERT(project.definition(lightId())->locked);
	}

	// T-096: block.lock {recursive: true} locks a three-level nest (Delayed light > Timer stage > Inner) in one undo step;
	// a library part inside is not touched; undo unlocks all three. block.unlock {recursive: true} likewise.
	TEST_FUNCTION(recursiveLockOneStep)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace BlockLockTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kNestedPath }, { "untitled", true } }).ok);
		const Project& project = session.context().project;

		// A third level: the timer T1 (all its parts) in the Timer stage becomes a block "Inner".
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A1/A3" } }).ok);
		const Definition* stage = project.definition(stageId());
		TEST_ASSERT(stage != nullptr);
		if (!stage)
			return;
		QVariantList timer;	// every part of the device T1
		for (const Sheet& sheet : stage->sheets())
			for (const Instance& instance : sheet.instances())
				if (const Device* device = stage->device(instance.device()); device && device->tag == QLatin1String("T1"))
					timer.append(qulonglong(instance.id()));
		TEST_ASSERT(!timer.isEmpty());
		const CommandResult made = session.run(QStringLiteral("block.fromSelection"), { { "elements", timer }, { "name", "Inner" } });
		TEST_ASSERT_M(made.ok, firstCode(made).toStdString());
		const QUuid inner(made.data.toMap().value("definition").toString());
		TEST_ASSERT(project.definition(inner) != nullptr);
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", text(project.root) } }).ok);

		const QByteArray before = writeProject(project);
		const auto lockedCount = [&project, &inner]() {
			int count = 0;
			for (const QUuid& id : { lightId(), stageId(), inner })
				count += project.definition(id) && project.definition(id)->locked ? 1 : 0;
			return count;
		};
		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", "Delayed light" }, { "recursive", true } }).ok);
		TEST_COMPARE(lockedCount(), 3);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		for (const auto& [id, definition] : project.definitions())
			if (definition.readOnly())
				TEST_ASSERT(!definition.locked);
		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", "Delayed light" }, { "recursive", true } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);	// nothing left to lock: no step

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(lockedCount(), 0);
		TEST_ASSERT(writeProject(project) == before);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(lockedCount(), 3);

		// Without recursive only the named block; recursive unlock takes the rest along in one step.
		TEST_ASSERT(session.run(QStringLiteral("block.unlock"), { { "definition", "Delayed light" } }).ok);
		TEST_COMPARE(lockedCount(), 2);
		TEST_ASSERT(session.run(QStringLiteral("block.unlock"), { { "definition", "Delayed light" }, { "recursive", true } }).ok);
		TEST_COMPARE(lockedCount(), 0);
		TEST_COMPARE(session.undoStack().count(), steps + 3);
	}
};

TEST_INSTANTIATE(TST_blockLock);
