// @file TST_libraryCommands.h
// @brief Tests of the library commands (T-082): export to a temp library file (deterministic, the revision bumped once
// per change), query.libraryDefinitions, embedding from it with an origin, edits inside the embedded definition refused,
// definition.makeLocal then editing works and undo restores, and stable library ids across loads.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_library.h"
#include <QFile>
#include <algorithm>
#include <QTemporaryDir>

namespace LibraryCommandsTestHelpers
{
	using namespace CircuitSimulator;

	inline QByteArray fileBytes(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	inline QString lampId()
	{
		return LibraryTestHelpers::stableId("lamp").toString(QUuid::WithoutBraces);
	}

	inline Project standardLibrary()
	{
		Project library;
		Diagnostic error;
		loadLibrary(LibraryTestHelpers::kLibraryPath, library, error);
		return library;
	}

	// An authoring session: a block "Lamp Unit" with one lamp of the standard library, placed once on the root.
	// Returns the block's id text; empty on failure.
	inline QString authorBlock(ProjectSession& session)
	{
		session.addLibrary(standardLibrary());
		if (!session.run(QStringLiteral("file.new")).ok)
			return {};
		const QString root = session.context().project.root.toString(QUuid::WithoutBraces);
		const QString block = session.run(QStringLiteral("block.new"), { { "name", "Lamp Unit" } }).data.toString();
		if (block.isEmpty() || !session.run(QStringLiteral("view.open"), { { "definition", block } }).ok
			|| !session.run(QStringLiteral("edit.place"), { { "definition", lampId() }, { "x", 14 }, { "y", 14 } }).ok
			|| !session.run(QStringLiteral("view.open"), { { "definition", root } }).ok
			|| !session.run(QStringLiteral("edit.place"), { { "definition", block }, { "x", 10 }, { "y", 10 } }).ok)
			return {};
		return block;
	}

	inline QStringList idsOf(const QVariant& list)
	{
		QStringList ids;
		for (const QVariant& item : list.toList())
			ids.append(item.toMap().value(QStringLiteral("id")).toString());
		return ids;
	}
}

class TST_libraryCommands : public UnitTest::Test
{
	TEST_CLASS(TST_libraryCommands)
public:
	TST_libraryCommands()
		: Test("TST_libraryCommands")
	{
		ADD_TEST(TST_libraryCommands::libraryIdsAreStable);
		ADD_TEST(TST_libraryCommands::exportIsDeterministicAndBumpsOnce);
		ADD_TEST(TST_libraryCommands::embeddedIsReadOnlyUntilMadeLocal);
		ADD_TEST(TST_libraryCommands::refusals);
	}

private:
	// The standard library has its id and title in the file; a library file without them gets the id from its name
	// and its base name as title, the same on every load.
	TEST_FUNCTION(libraryIdsAreStable)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryCommandsTestHelpers;

		const Project first = standardLibrary();
		const Project second = standardLibrary();
		TEST_ASSERT(!first.id.isNull());
		TEST_ASSERT(first.id == second.id);
		TEST_ASSERT(first.id == QUuid(QStringLiteral("472ff9a8-e64c-5b9d-94c9-69bfeb70b119")));
		TEST_ASSERT(first.id == libraryIdOf(LibraryTestHelpers::kLibraryPath));
		TEST_COMPARE(first.properties.title, QString("Electrical basics"));

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("My Parts.csim");
		Project bare = first;
		bare.id = QUuid();
		bare.properties.title.clear();
		Diagnostic error;
		TEST_ASSERT_M(saveProject(path, bare, error), LibraryTestHelpers::describe(error));
		Project a;
		Project b;
		TEST_ASSERT(loadLibrary(path, a, error) && loadLibrary(path, b, error));
		TEST_ASSERT(!a.id.isNull() && a.id == b.id && a.id == libraryIdOf(path));
		TEST_COMPARE(a.properties.title, QString("My Parts"));
	}

	// Export creates the library file with the block and the lamp it places; a second export writes the same bytes;
	// a change replaces the block with the next revision, exactly once.
	TEST_FUNCTION(exportIsDeterministicAndBumpsOnce)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace LibraryCommandsTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString file = dir.filePath("lamps.csim");
		ProjectSession session;
		const QString block = authorBlock(session);
		TEST_ASSERT(!block.isEmpty());

		const CommandResult exported = session.run(QStringLiteral("library.export"), { { "definition", block }, { "file", file } });
		TEST_ASSERT_M(exported.ok, firstCode(exported).toStdString());
		const QVariantMap data = exported.data.toMap();
		QStringList expected{ block, lampId() };
		std::sort(expected.begin(), expected.end());
		TEST_COMPARE(data.value("added").toStringList().join(' '), expected.join(' '));
		TEST_ASSERT(data.value("replaced").toStringList().isEmpty());
		const QByteArray first = fileBytes(file);
		TEST_ASSERT(!first.isEmpty());

		// The file: the block authored here (offered), the lamp with its Electrical basics origin (not offered).
		Project library;
		Diagnostic error;
		TEST_ASSERT_M(loadLibrary(file, library, error), LibraryTestHelpers::describe(error));
		TEST_COMPARE(library.properties.title, QString("lamps"));
		TEST_ASSERT(library.id == QUuid(data.value("library").toString()));
		TEST_ASSERT(library.root.isNull());
		const Definition* lamp = library.definition(LibraryTestHelpers::stableId("lamp"));
		TEST_ASSERT(lamp && lamp->origin.library == standardLibrary().id && lamp->origin.name == "Electrical basics");
		TEST_ASSERT(library.definition(QUuid(block)) && library.definition(QUuid(block))->origin.empty());
		const CommandResult offered = session.run(QStringLiteral("query.libraryDefinitions"), { { "file", file } });
		TEST_ASSERT(offered.ok);
		TEST_COMPARE(idsOf(offered.data).join(' '), block);
		const QVariantMap entry = offered.data.toList().value(0).toMap();
		TEST_COMPARE(entry.value("name").toString(), QString("Lamp Unit"));
		TEST_COMPARE(entry.value("kind").toString(), QString("block"));
		TEST_COMPARE(entry.value("revision").toInt(), 1);
		TEST_ASSERT(entry.contains("category"));

		// Twice: the same bytes, nothing added or replaced; the project did not change.
		const QByteArray project = writeProject(session.context().project);
		const CommandResult again = session.run(QStringLiteral("library.export"), { { "definition", "Lamp Unit" }, { "file", file } });
		TEST_ASSERT(again.ok);
		TEST_ASSERT(again.data.toMap().value("added").toStringList().isEmpty() && again.data.toMap().value("replaced").toStringList().isEmpty());
		TEST_ASSERT(fileBytes(file) == first);
		TEST_ASSERT(writeProject(session.context().project) == project);

		// A change inside the block: replaced with revision 2; exported again it stays at 2 with the same bytes.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", block } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", lampId() }, { "x", 18 }, { "y", 14 } }).ok);
		const CommandResult changed = session.run(QStringLiteral("library.export"), { { "definition", block }, { "file", file } });
		TEST_ASSERT(changed.ok);
		TEST_COMPARE(changed.data.toMap().value("replaced").toStringList().join(' '), block);
		TEST_ASSERT(changed.data.toMap().value("added").toStringList().isEmpty());
		const QByteArray bumped = fileBytes(file);
		TEST_ASSERT(bumped != first);
		TEST_ASSERT(session.run(QStringLiteral("library.export"), { { "definition", block }, { "file", file } }).ok);
		TEST_ASSERT(fileBytes(file) == bumped);
		const CommandResult listed = session.run(QStringLiteral("query.libraryDefinitions"), { { "file", file } });
		TEST_COMPARE(listed.data.toList().value(0).toMap().value("revision").toInt(), 2);
		// The library keeps its id over exports.
		Project reloaded;
		TEST_ASSERT(loadLibrary(file, reloaded, error) && reloaded.id == library.id);
	}

	// Embedded from the exported library, the block has an origin and refuses edits inside it; placing it again is
	// allowed. definition.makeLocal gives an editable copy in one step that undo takes back byte for byte.
	TEST_FUNCTION(embeddedIsReadOnlyUntilMadeLocal)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace LibraryCommandsTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString file = dir.filePath("lamps.csim");
		QString block;
		{
			ProjectSession author;
			block = authorBlock(author);
			TEST_ASSERT(!block.isEmpty());
			TEST_ASSERT(author.run(QStringLiteral("library.export"), { { "definition", block }, { "file", file } }).ok);
		}
		Project library;
		Diagnostic error;
		TEST_ASSERT_M(loadLibrary(file, library, error), LibraryTestHelpers::describe(error));

		ProjectSession session;
		session.addLibrary(library);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QString root = session.context().project.root.toString(QUuid::WithoutBraces);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", block }, { "x", 10 }, { "y", 10 } }).ok);
		const Definition* embedded = session.context().project.definition(QUuid(block));
		TEST_ASSERT(embedded && embedded->readOnly());
		TEST_ASSERT(embedded && embedded->origin == (DefinitionOrigin{ library.id, QStringLiteral("lamps"), 1, {} }));
		const Definition* lamp = session.context().project.definition(LibraryTestHelpers::stableId("lamp"));
		TEST_ASSERT(lamp && lamp->origin.name == "Electrical basics");	// embedded in the library: keeps its own origin

		// Edits inside it are refused and change nothing.
		const QByteArray before = writeProject(session.context().project);
		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", block } }).ok);
		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", lampId() }, { "x", 18 }, { "y", 14 } });
		TEST_ASSERT(!placed.ok);
		TEST_COMPARE(firstCode(placed), QString("edit.readOnlyDefinition"));
		TEST_ASSERT(!placed.diagnostics.empty() && placed.diagnostics.front().arguments.value(0) == block
					&& placed.diagnostics.front().arguments.value(1) == "Lamp Unit" && placed.diagnostics.front().arguments.value(2) == "lamps");
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sheet.add"), { { "name", "Second" } })), QString("edit.readOnlyDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.rename"), { { "definition", block }, { "name", "Mine" } })), QString("edit.readOnlyDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.setAppearance"), { { "definition", block }, { "title", "Mine" } })),
					 QString("edit.readOnlyDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.delete"), { { "element", QVariantList{ qulonglong(embedded->sheets().front().instances().front().id()) } } })),
					 QString("edit.readOnlyDefinition"));
		TEST_ASSERT(writeProject(session.context().project) == before);
		TEST_COMPARE(session.undoStack().count(), steps);

		// Placing another instance of it elsewhere is allowed.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", root } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", block }, { "x", 20 }, { "y", 10 } }).ok);

		// Saved and reopened, the origin names the same library.
		const QString saved = dir.filePath("consumer.csim");
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", saved } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", saved } }).ok);
		TEST_ASSERT(session.context().project.definition(QUuid(block))
					&& session.context().project.definition(QUuid(block))->origin.library == library.id);

		// Make a local copy while viewing the library block: new id, no origin, both instances re-pointed, one step.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", block } }).ok);
		const QByteArray beforeLocal = writeProject(session.context().project);
		const int stepsBefore = session.undoStack().count();
		const CommandResult local = session.run(QStringLiteral("definition.makeLocal"), { { "definition", block } });
		TEST_ASSERT_M(local.ok, firstCode(local).toStdString());
		const QUuid copy(local.data.toString());
		TEST_ASSERT(!copy.isNull() && copy != QUuid(block));
		TEST_COMPARE(session.undoStack().count(), stepsBefore + 1);
		const Project& project = session.context().project;
		TEST_ASSERT(project.definition(QUuid(block)) == nullptr);
		TEST_ASSERT(project.definition(copy) && !project.definition(copy)->readOnly());
		TEST_ASSERT(project.definition(copy) && localized(project.definition(copy)->name, "en") == "Lamp Unit");
		TEST_ASSERT(session.context().block == copy);
		int pointing = 0;
		for (const Instance& instance : project.definition(project.root)->sheets().front().instances())
			if (instance.definition == copy)
				++pointing;
		TEST_COMPARE(pointing, 2);
		// The lamp inside stays a read-only library part.
		TEST_ASSERT(project.definition(LibraryTestHelpers::stableId("lamp")) && project.definition(LibraryTestHelpers::stableId("lamp"))->readOnly());

		// The copy is editable.
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", lampId() }, { "x", 18 }, { "y", 14 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("block.rename"), { { "definition", copy.toString(QUuid::WithoutBraces) }, { "name", "My Lamp Unit" } }).ok);

		// Undo three times: back to the bytes before the local copy, the library block current again.
		for (int i = 0; i < 3; ++i)
			TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(writeProject(session.context().project) == beforeLocal);
		TEST_ASSERT(session.context().block == QUuid(block));
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(session.context().project.definition(copy) && !session.context().project.definition(QUuid(block)));
	}

	// makeLocal of a definition without origin, export of one from another library, export over the project's own
	// file, unknown definitions and unreadable library files.
	TEST_FUNCTION(refusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace LibraryCommandsTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		const QString block = authorBlock(session);
		TEST_ASSERT(!block.isEmpty());
		TEST_COMPARE(firstCode(session.run(QStringLiteral("definition.makeLocal"), { { "definition", block } })), QString("edit.notLibraryDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("definition.makeLocal"), { { "definition", "Nothing" } })), QString("edit.unknownDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("library.export"), { { "definition", "Nothing" }, { "file", dir.filePath("x.csim") } })),
					 QString("edit.unknownDefinition"));
		const CommandResult foreign = session.run(QStringLiteral("library.export"), { { "definition", lampId() }, { "file", dir.filePath("x.csim") } });
		TEST_COMPARE(firstCode(foreign), QString("library.foreignDefinition"));
		TEST_ASSERT(!foreign.diagnostics.empty() && foreign.diagnostics.front().arguments.value(1) == "Electrical basics");
		TEST_ASSERT(!QFile::exists(dir.filePath("x.csim")));

		const QString own = dir.filePath("own.csim");
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", own } }).ok);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("library.export"), { { "definition", block }, { "file", own } })), QString("library.projectFile"));

		TEST_COMPARE(firstCode(session.run(QStringLiteral("query.libraryDefinitions"), { { "file", dir.filePath("missing.csim") } })), QString("file.readFailed"));
		// The standard library offers all its parts.
		const CommandResult standard = session.run(QStringLiteral("query.libraryDefinitions"), { { "file", LibraryTestHelpers::kLibraryPath } });
		TEST_ASSERT(standard.ok);
		TEST_COMPARE(standard.data.toList().size(), qsizetype(119));	// 51 parts (Motor 1~: T-189; signal source: T-219), 18 contact variants (T-162, T-164, T-165, T-171, T-175, T-178, T-179) and 23 + 27 setting-range variants (I-040, I-049)
	}
};

TEST_INSTANTIATE(TST_libraryCommands);
