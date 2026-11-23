// @file TST_blockCommands.h
// @brief Tests of the navigation and structure commands (T-064): view.open by definition and by path, sheet add,
// rename and delete (the last sheet stays), block.new and definition.delete undone byte for byte, where-used with a
// nested use once per path, locationChanged after view.open, undo and redo.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"

namespace BlockCommandsTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	inline QByteArray bytesOf(const ProjectSession& session)
	{
		return writeProject(session.context().project);
	}

	// Root places block A twice (A1, A2); A places block B once (its tag A1). Returns false when a step fails.
	struct Nested
	{
		QString a;
		QString b;
		qulonglong a1 = 0;
		qulonglong a2 = 0;
		qulonglong bInA = 0;
	};

	inline bool buildNested(ProjectSession& session, Nested& nested)
	{
		if (!session.run(QStringLiteral("file.new")).ok)
			return false;
		const QString root = session.context().project.root.toString(QUuid::WithoutBraces);
		nested.b = session.run(QStringLiteral("block.new"), { { "name", "Inner" } }).data.toString();
		nested.a = session.run(QStringLiteral("block.new"), { { "name", "Outer" } }).data.toString();
		if (nested.a.isEmpty() || nested.b.isEmpty() || !session.run(QStringLiteral("view.open"), { { "definition", nested.a } }).ok)
			return false;
		nested.bInA = session.run(QStringLiteral("edit.place"), { { "definition", nested.b }, { "x", 10 }, { "y", 10 } }).data.toULongLong();
		if (!session.run(QStringLiteral("view.open"), { { "definition", root } }).ok)
			return false;
		nested.a1 = session.run(QStringLiteral("edit.place"), { { "definition", nested.a }, { "x", 10 }, { "y", 10 } }).data.toULongLong();
		nested.a2 = session.run(QStringLiteral("edit.place"), { { "definition", nested.a }, { "x", 30 }, { "y", 10 } }).data.toULongLong();
		return nested.bInA != 0 && nested.a1 != 0 && nested.a2 != 0;
	}

	inline InstancePath pathOf(std::initializer_list<qulonglong> ids)
	{
		InstancePath path;
		for (qulonglong id : ids)
			path.push_back(Id(id));
		return path;
	}
}

class TST_blockCommands : public UnitTest::Test
{
	TEST_CLASS(TST_blockCommands)
public:
	TST_blockCommands()
		: Test("TST_blockCommands")
	{
		ADD_TEST(TST_blockCommands::blockNewUndoIsExact);
		ADD_TEST(TST_blockCommands::definitionDeleteUndoIsExact);
		ADD_TEST(TST_blockCommands::whereUsedListsNestedUsePerPath);
		ADD_TEST(TST_blockCommands::sheetCommands);
		ADD_TEST(TST_blockCommands::viewOpenByPath);
		ADD_TEST(TST_blockCommands::locationChangedOnUndo);
		ADD_TEST(TST_blockCommands::queries);
	}

private:
	// Undo of block.new gives back the bytes before it, redo the bytes after it.
	TEST_FUNCTION(blockNewUndoIsExact)
	{
		TEST_START;
		using namespace BlockCommandsTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QByteArray before = bytesOf(session);
		const CommandResult created = session.run(QStringLiteral("block.new"), { { "name", "Motor Starter" } });
		TEST_ASSERT(created.ok);
		const Definition* block = session.context().project.definition(QUuid::fromString(created.data.toString()));
		TEST_ASSERT(block && block->kind() == Definition::Kind::Block && block->tagLetter == "A" && block->sheets().size() == 1);
		TEST_COMPARE(session.undoStack().count(), 1);
		const QByteArray after = bytesOf(session);
		TEST_ASSERT(after != before);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == after);

		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.new"), { { "name", "  " } })), QString("command.badArgument"));
		TEST_ASSERT(session.run(QStringLiteral("block.rename"), { { "definition", "Motor Starter" }, { "name", "Star-Delta" } }).ok);
		TEST_COMPARE(localized(session.context().project.definition(QUuid::fromString(created.data.toString()))->name, "en"), QString("Star-Delta"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == after);
	}

	// Undo of definition.delete puts the definition back byte for byte; a used definition and the root are refused.
	TEST_FUNCTION(definitionDeleteUndoIsExact)
	{
		TEST_START;
		using namespace BlockCommandsTestHelpers;

		ProjectSession session;
		Nested nested;
		TEST_ASSERT(buildNested(session, nested));
		const QString root = session.context().project.root.toString(QUuid::WithoutBraces);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("definition.delete"), { { "definition", nested.b } })), QString("edit.definitionInUse"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("definition.delete"), { { "definition", root } })), QString("edit.rootDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("definition.delete"), { { "definition", "No such" } })), QString("edit.unknownDefinition"));

		// An unused block with content, open while it is deleted.
		const QString spare = session.run(QStringLiteral("block.new"), { { "name", "Spare" } }).data.toString();
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", spare } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.add"), { { "name", "Second" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", nested.b }, { "x", 14 }, { "y", 14 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);	// B unplaced again: Spare is unused
		const QByteArray before = bytesOf(session);
		const int steps = session.undoStack().index();	// the undone placement is dropped by the next step

		TEST_ASSERT(session.run(QStringLiteral("definition.delete"), { { "definition", spare } }).ok);
		TEST_ASSERT(!session.context().project.definition(QUuid::fromString(spare)));
		TEST_ASSERT(session.context().block == session.context().project.root);	// moved off the deleted block
		TEST_COMPARE(session.undoStack().index(), steps + 1);
		const QByteArray after = bytesOf(session);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_ASSERT(session.context().block == QUuid::fromString(spare));
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == after);
		TEST_ASSERT(session.context().block == session.context().project.root);
	}

	// B inside A, A placed twice: where-used of B lists it once per path from the root.
	TEST_FUNCTION(whereUsedListsNestedUsePerPath)
	{
		TEST_START;
		using namespace BlockCommandsTestHelpers;

		ProjectSession session;
		Nested nested;
		TEST_ASSERT(buildNested(session, nested));
		const CommandResult used = session.run(QStringLiteral("query.whereUsed"), { { "definition", "Inner" } });
		TEST_ASSERT(used.ok);
		const QVariantList uses = used.data.toList();
		TEST_COMPARE(uses.size(), qsizetype(2));
		const QVariantMap first = uses.value(0).toMap();
		const QVariantMap second = uses.value(1).toMap();
		for (const QVariantMap& use : { first, second })
		{
			TEST_COMPARE(use.value("definition").toString(), nested.a);
			TEST_COMPARE(use.value("instance").toULongLong(), nested.bInA);
			TEST_COMPARE(use.value("tag").toString(), QString("A1"));
			TEST_ASSERT(use.value("sheet").toULongLong() != 0);
		}
		TEST_ASSERT(first.value("path").toList() == (QVariantList{ nested.a1, nested.bInA }));
		TEST_ASSERT(second.value("path").toList() == (QVariantList{ nested.a2, nested.bInA }));

		const QVariantList outer = session.run(QStringLiteral("query.whereUsed"), { { "definition", nested.a } }).data.toList();
		TEST_COMPARE(outer.size(), qsizetype(2));
		TEST_ASSERT(session.run(QStringLiteral("query.whereUsed"), { { "definition", session.context().project.root.toString() } }).data.toList().isEmpty());
		TEST_COMPARE(firstCode(session.run(QStringLiteral("query.whereUsed"), { { "definition", "No such" } })), QString("command.badArgument"));

		// A use in a block the root does not reach is listed once, without a path.
		const QString loose = session.run(QStringLiteral("block.new"), { { "name", "Loose" } }).data.toString();
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", loose } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", nested.b }, { "x", 10 }, { "y", 10 } }).ok);
		const QVariantList all = session.run(QStringLiteral("query.whereUsed"), { { "definition", nested.b } }).data.toList();
		TEST_COMPARE(all.size(), qsizetype(3));
		TEST_COMPARE(all.value(2).toMap().value("definition").toString(), loose);
		TEST_ASSERT(!all.value(2).toMap().contains("path"));
	}

	// sheet.add, sheet.rename and sheet.delete in the current block; the last sheet is refused.
	TEST_FUNCTION(sheetCommands)
	{
		TEST_START;
		using namespace BlockCommandsTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const Id mainSheet = session.context().sheet;
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sheet.delete"), { { "sheet", qulonglong(mainSheet) } })), QString("edit.lastSheet"));
		TEST_COMPARE(session.undoStack().count(), 0);

		const CommandResult added = session.run(QStringLiteral("sheet.add"));
		TEST_ASSERT(added.ok);
		const Id second = Id(added.data.toULongLong());
		TEST_COMPARE(session.context().sheet, mainSheet);	// the location stays
		QVariantList sheets = session.run(QStringLiteral("query.sheets")).data.toList();
		TEST_COMPARE(sheets.size(), qsizetype(2));
		TEST_COMPARE(sheets.value(1).toMap().value("name").toString(), QString("Sheet 2"));

		TEST_ASSERT(session.run(QStringLiteral("sheet.rename"), { { "sheet", qulonglong(second) }, { "name", "Control" } }).ok);
		TEST_COMPARE(session.context().project.definition(session.context().block)->sheet(second)->name, QString("Control"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sheet.rename"), { { "sheet", 999 }, { "name", "X" } })), QString("edit.unknownElement"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sheet.rename"), { { "sheet", qulonglong(second) }, { "name", "" } })), QString("command.badArgument"));

		// Deleting the current sheet moves the location to the first one; undo brings both back.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "sheet", qulonglong(second) } }).ok);
		const QByteArray before = bytesOf(session);
		TEST_ASSERT(session.run(QStringLiteral("sheet.delete"), { { "sheet", qulonglong(second) } }).ok);
		TEST_COMPARE(session.context().sheet, mainSheet);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sheet.delete"), { { "sheet", qulonglong(mainSheet) } })), QString("edit.lastSheet"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_COMPARE(session.context().sheet, second);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(session.context().sheet, mainSheet);
	}

	// view.open with a path makes the path's block current; ids, tags and `A1/A1` text all name it.
	TEST_FUNCTION(viewOpenByPath)
	{
		TEST_START;
		using namespace BlockCommandsTestHelpers;

		ProjectSession session;
		Nested nested;
		TEST_ASSERT(buildNested(session, nested));
		const QUuid b = QUuid::fromString(nested.b);

		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", QVariantList{ nested.a2, nested.bInA } } }).ok);
		TEST_ASSERT(session.context().block == b);
		TEST_ASSERT(session.context().instancePath == pathOf({ nested.a2, nested.bInA }));
		TEST_ASSERT(session.context().sheet == session.context().project.definition(b)->sheets().front().id());

		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A1/A1" } }).ok);
		TEST_ASSERT(session.context().block == b && session.context().instancePath == pathOf({ nested.a1, nested.bInA }));
		const CommandResult opened = session.run(QStringLiteral("view.open"), { { "path", QVariantList{ "-a2" } }, { "definition", "Outer" } });
		TEST_ASSERT(opened.ok);
		TEST_ASSERT(session.context().block == QUuid::fromString(nested.a) && session.context().instancePath == pathOf({ nested.a2 }));
		TEST_COMPARE(opened.data.toMap().value("block").toString(), nested.a);

		// By definition: the first instance in walk order; the root has the empty path.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", "Inner" } }).ok);
		TEST_ASSERT(session.context().instancePath == pathOf({ nested.a1, nested.bInA }));
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", QVariantList() } }).ok);
		TEST_ASSERT(session.context().block == session.context().project.root && session.context().instancePath.empty());

		// Unknown ids are refused and change nothing.
		TEST_COMPARE(firstCode(session.run(QStringLiteral("view.open"), { { "path", "A9" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("view.open"), { { "definition", "No such" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("view.open"), { { "sheet", 999 } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("view.open"), { { "path", "A1" }, { "definition", "Inner" } })), QString("command.badArgument"));
		TEST_ASSERT(session.context().block == session.context().project.root);
	}

	// locationChanged fires after view.open, undo and redo with the step's location.
	TEST_FUNCTION(locationChangedOnUndo)
	{
		TEST_START;
		using namespace BlockCommandsTestHelpers;

		ProjectSession session;
		Nested nested;
		TEST_ASSERT(buildNested(session, nested));
		int changes = 0;
		QUuid lastBlock;
		InstancePath lastPath;
		QObject::connect(&session, &ProjectSession::locationChanged, [&](const QUuid& block, Id, const InstancePath& path) {
			++changes;
			lastBlock = block;
			lastPath = path;
		});

		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A2/A1" } }).ok);
		TEST_COMPARE(changes, 1);
		TEST_ASSERT(session.run(QStringLiteral("sheet.add")).ok);	// the location stays: no signal
		TEST_COMPARE(changes, 1);
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", QVariantList() } }).ok);
		TEST_COMPARE(changes, 2);
		TEST_ASSERT(lastBlock == session.context().project.root);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(changes, 3);
		TEST_ASSERT(lastBlock == QUuid::fromString(nested.b) && lastPath == pathOf({ nested.a2, nested.bInA }));
		TEST_ASSERT(session.context().instancePath == lastPath);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(changes, 4);
	}

	TEST_FUNCTION(queries)
	{
		TEST_START;
		using namespace BlockCommandsTestHelpers;

		ProjectSession session;
		Nested nested;
		TEST_ASSERT(buildNested(session, nested));
		std::map<QString, QVariantMap> byId;
		for (const QVariant& entry : session.run(QStringLiteral("query.definitions")).data.toList())
			byId[entry.toMap().value("id").toString()] = entry.toMap();
		TEST_COMPARE(byId.size(), size_t(3));
		TEST_COMPARE(byId[nested.a].value("kind").toString(), QString("block"));
		TEST_COMPARE(byId[nested.a].value("name").toString(), QString("Outer"));
		TEST_COMPARE(byId[nested.a].value("instances").toInt(), 2);
		TEST_COMPARE(byId[nested.b].value("instances").toInt(), 1);
		TEST_ASSERT(byId[session.context().project.root.toString(QUuid::WithoutBraces)].value("root").toBool());
		TEST_ASSERT(!byId[nested.a].value("root").toBool());

		const QVariantList sheets = session.run(QStringLiteral("query.sheets"), { { "definition", "Inner" } }).data.toList();
		TEST_COMPARE(sheets.size(), qsizetype(1));
		TEST_COMPARE(sheets.value(0).toMap().value("name").toString(), QString("Main"));
	}
};

TEST_INSTANTIATE(TST_blockCommands);
