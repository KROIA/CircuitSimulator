// @file TST_libraryUpdate.h
// @brief Tests of query.outdatedDefinitions and library.update (T-084): a block "Lamp Unit" exported to a temp library
// and embedded twice gets a revision 2 in the library (a parameter removed, a new part placed, locked, a change note);
// the update replaces it and adds the new part in one undo step, keeps instances, wires and values, flags the orphaned
// value, and undo restores the bytes. Refusals and the up-to-date case.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_library.h"
#include "tests/TST_libraryCommands.h"
#include <QTemporaryDir>

namespace LibraryUpdateTestHelpers
{
	using namespace CircuitSimulator;

	struct Setup
	{
		QString block;			// id text of "Lamp Unit"
		QString file;			// the library file
		Project library;		// revision 1, as loaded
		Id first = 0;			// the root's two instances of the block
		Id second = 0;
	};

	// Authors "Lamp Unit" (a lamp; parameters delay and count) and exports it to `dir`/lamps.csim; then `session` gets
	// the standard library and that library, starts a new project, places the block twice, sets delay = 5 on the first
	// and draws a wire on the root.
	inline bool prepare(ProjectSession& session, const QString& dir, Setup& setup)
	{
		setup.file = dir + QStringLiteral("/lamps.csim");
		{
			ProjectSession author;
			setup.block = LibraryCommandsTestHelpers::authorBlock(author);
			const QVariantList parameters{ QVariantMap{ { "key", "delay" }, { "default", 2.0 } }, QVariantMap{ { "key", "count" }, { "default", 1.0 } } };
			if (setup.block.isEmpty() || !author.run(QStringLiteral("block.setParameters"), { { "definition", setup.block }, { "parameters", parameters } }).ok
				|| !author.run(QStringLiteral("library.export"), { { "definition", setup.block }, { "file", setup.file } }).ok)
				return false;
		}
		Diagnostic error;
		if (!loadLibrary(setup.file, setup.library, error))
			return false;
		session.addLibrary(LibraryCommandsTestHelpers::standardLibrary());
		session.addLibrary(setup.library);
		if (!session.run(QStringLiteral("file.new")).ok)
			return false;
		setup.first = Id(session.run(QStringLiteral("edit.place"), { { "definition", setup.block }, { "x", 10 }, { "y", 10 } }).data.toULongLong());
		setup.second = Id(session.run(QStringLiteral("edit.place"), { { "definition", setup.block }, { "x", 30 }, { "y", 10 } }).data.toULongLong());
		return setup.first != 0 && setup.second != 0
			&& session.run(QStringLiteral("edit.setParameter"), { { "instance", qulonglong(setup.first) }, { "key", "delay" }, { "value", 5.0 } }).ok
			&& session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 60, 40 }, QVariantList{ 60, 46 } } } }).ok;
	}

	// Revision 2 of the block in the library file: delay removed, a supply part placed (added to the library with its
	// standard library origin, as an export would), locked, with a change note. Written and loaded again, so the
	// locked body goes through its protected form.
	inline bool bumpLibrary(const Setup& setup, Project& library)
	{
		library = setup.library;
		const Project standard = LibraryCommandsTestHelpers::standardLibrary();
		Definition supply = *standard.definition(LibraryTestHelpers::stableId("supply"));
		supply.origin = DefinitionOrigin{ standard.id, standard.properties.title, supply.revision, {} };
		library.addDefinition(supply);
		Definition* block = library.definition(QUuid(setup.block));
		if (!block || block->sheets().empty())
			return false;
		block->parameters.erase(block->parameters.begin());	// delay
		Instance placed;
		placed.definition = supply.id();
		placed.position = QPoint(20, 20);
		if (block->addInstance(block->sheets().front().id(), placed) == 0)
			return false;
		block->revision = 2;
		block->locked = true;
		block->changeNotes.push_back(ChangeNote{ 2, { { QStringLiteral("en"), QStringLiteral("Delay removed, supply added") } }, {} });
		Diagnostic error;
		return saveProject(setup.file, library, error, false) && loadLibrary(setup.file, library, error);
	}

	inline const Definition& root(ProjectSession& session)
	{
		return *session.context().project.definition(session.context().project.root);
	}
}

class TST_libraryUpdate : public UnitTest::Test
{
	TEST_CLASS(TST_libraryUpdate)
public:
	TST_libraryUpdate()
		: Test("TST_libraryUpdate")
	{
		ADD_TEST(TST_libraryUpdate::updateKeepsInstancesWiresAndValues);
		ADD_TEST(TST_libraryUpdate::refusalsAndUpToDate);
		ADD_TEST(TST_libraryUpdate::prunesUnplacedOldDependencies);
	}

private:
	TEST_FUNCTION(updateKeepsInstancesWiresAndValues)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace LibraryUpdateTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		Setup setup;
		TEST_ASSERT(prepare(session, dir.path(), setup));
		TEST_ASSERT(session.run(QStringLiteral("query.outdatedDefinitions")).data.toList().isEmpty());

		Project library;
		TEST_ASSERT(bumpLibrary(setup, library));
		session.setLibraries({ LibraryCommandsTestHelpers::standardLibrary(), library });

		// Listed with both revisions and the change note.
		const QVariantList outdated = session.run(QStringLiteral("query.outdatedDefinitions")).data.toList();
		TEST_COMPARE(outdated.size(), qsizetype(1));
		const QVariantMap entry = outdated.value(0).toMap();
		TEST_COMPARE(entry.value("id").toString(), setup.block);
		TEST_COMPARE(entry.value("name").toString(), QString("Lamp Unit"));
		TEST_COMPARE(entry.value("library").toString(), library.id.toString(QUuid::WithoutBraces));
		TEST_COMPARE(entry.value("libraryName").toString(), QString("lamps"));
		TEST_COMPARE(entry.value("revision").toInt(), 1);
		TEST_COMPARE(entry.value("offered").toInt(), 2);
		const QVariantList notes = entry.value("notes").toList();
		TEST_COMPARE(notes.size(), qsizetype(1));
		TEST_COMPARE(notes.value(0).toMap().value("revision").toInt(), 2);
		TEST_COMPARE(notes.value(0).toMap().value("text").toMap().value("en").toString(), QString("Delay removed, supply added"));

		const QByteArray before = writeProject(session.context().project);
		const std::vector<Wire> wires = root(session).sheets().front().wires();
		const std::vector<Instance> instances = root(session).sheets().front().instances();
		const int steps = session.undoStack().count();
		const CommandResult updated = session.run(QStringLiteral("library.update"));
		TEST_ASSERT_M(updated.ok, firstCode(updated).toStdString());
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		QStringList expected{ setup.block, LibraryTestHelpers::stableId("supply").toString(QUuid::WithoutBraces) };
		expected.sort();
		TEST_COMPARE(updated.data.toStringList().join(' '), expected.join(' '));

		// The block is the library's revision 2, locked, with its body; the supply came along with its own origin.
		const Project& project = session.context().project;
		const Definition* block = project.definition(QUuid(setup.block));
		TEST_ASSERT(block && block->revision == 2 && block->origin.revision == 2 && block->origin.library == library.id && block->locked);
		TEST_ASSERT(block && !block->parameter(QStringLiteral("delay")) && block->parameter(QStringLiteral("count")));
		TEST_ASSERT(block && block->sheets().front().instances().size() == 2);
		const Definition* supply = project.definition(LibraryTestHelpers::stableId("supply"));
		TEST_ASSERT(supply && supply->origin.name == QStringLiteral("Electrical basics"));

		// Instances, wires and values are unchanged; the delay value is an orphan now.
		TEST_ASSERT(root(session).sheets().front().wires() == wires);
		TEST_ASSERT(root(session).sheets().front().instances() == instances);
		TEST_ASSERT(root(session).instance(setup.first)->parameters.at(QStringLiteral("delay")) == ParameterValue(5.0));
		std::vector<Diagnostic> orphans;
		for (const Diagnostic& finding : session.run(QStringLiteral("erc.run")).diagnostics)
			if (finding.code == QStringLiteral("erc.orphanedParameterValue"))
				orphans.push_back(finding);
		TEST_COMPARE(orphans.size(), std::size_t(1));
		TEST_ASSERT(!orphans.empty() && orphans.front().arguments.value(1) == QStringLiteral("delay")
					&& orphans.front().locations.front().element == setup.first);
		TEST_ASSERT(session.run(QStringLiteral("query.outdatedDefinitions")).data.toList().isEmpty());

		// One undo step back to the bytes before; redo again.
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(writeProject(session.context().project) == before);
		TEST_ASSERT(session.context().project.definition(LibraryTestHelpers::stableId("supply")) == nullptr);
		TEST_COMPARE(session.run(QStringLiteral("query.outdatedDefinitions")).data.toList().size(), qsizetype(1));
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(session.context().project.definition(QUuid(setup.block))->revision == 2);
	}

	// Unknown names and up-to-date definitions are refused; with nothing outdated the update is no step. A name works.
	TEST_FUNCTION(refusalsAndUpToDate)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace LibraryUpdateTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		Setup setup;
		TEST_ASSERT(prepare(session, dir.path(), setup));
		const int steps = session.undoStack().count();
		const CommandResult nothing = session.run(QStringLiteral("library.update"));
		TEST_ASSERT(nothing.ok && nothing.data.toStringList().isEmpty());
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("library.update"), { { "definitions", "Nothing" } })), QString("edit.unknownDefinition"));
		const CommandResult current = session.run(QStringLiteral("library.update"), { { "definitions", "Lamp Unit" } });
		TEST_COMPARE(firstCode(current), QString("library.upToDate"));
		TEST_ASSERT(!current.diagnostics.empty() && current.diagnostics.front().arguments.value(0) == setup.block
					&& current.diagnostics.front().arguments.value(1) == QStringLiteral("Lamp Unit"));

		Project library;
		TEST_ASSERT(bumpLibrary(setup, library));
		session.setLibraries({ LibraryCommandsTestHelpers::standardLibrary(), library });
		// The lamp is embedded from the standard library and not outdated.
		const QString lamp = LibraryTestHelpers::stableId("lamp").toString(QUuid::WithoutBraces);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("library.update"), { { "definitions", "Lamp Unit;" + lamp } })), QString("library.upToDate"));
		TEST_COMPARE(session.undoStack().count(), steps);
		const CommandResult named = session.run(QStringLiteral("library.update"), { { "definitions", " Lamp Unit " } });
		TEST_ASSERT_M(named.ok, firstCode(named).toStdString());
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(session.context().project.definition(QUuid(setup.block))->revision == 2);
	}

	// T-096: "Lamp Unit" revision 1 places two blocks of its library, Helper A and Helper B; the root also places Helper
	// B. Revision 2 places neither: the update removes Helper A (nothing places it any more) and keeps Helper B and the
	// lamp; undo restores the bytes, Helper A included.
	TEST_FUNCTION(prunesUnplacedOldDependencies)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString file = dir.path() + QStringLiteral("/units.csim");
		QString unit;
		QString helperA;
		QString helperB;
		{
			ProjectSession author;
			unit = LibraryCommandsTestHelpers::authorBlock(author);
			helperA = author.run(QStringLiteral("block.new"), { { "name", "Helper A" } }).data.toString();
			helperB = author.run(QStringLiteral("block.new"), { { "name", "Helper B" } }).data.toString();
			TEST_ASSERT(!unit.isEmpty() && !helperA.isEmpty() && !helperB.isEmpty());
			TEST_ASSERT(author.run(QStringLiteral("view.open"), { { "definition", unit } }).ok);
			TEST_ASSERT(author.run(QStringLiteral("edit.place"), { { "definition", helperA }, { "x", 20 }, { "y", 4 } }).ok);
			TEST_ASSERT(author.run(QStringLiteral("edit.place"), { { "definition", helperB }, { "x", 30 }, { "y", 4 } }).ok);
			const CommandResult exported = author.run(QStringLiteral("library.export"), { { "definition", unit }, { "file", file } });
			TEST_ASSERT_M(exported.ok, firstCode(exported).toStdString());
		}
		Project library;
		Diagnostic error;
		TEST_ASSERT(loadLibrary(file, library, error));

		ProjectSession session;
		session.addLibrary(LibraryCommandsTestHelpers::standardLibrary());
		session.addLibrary(library);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", unit }, { "x", 10 }, { "y", 10 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", helperB }, { "x", 30 }, { "y", 10 } }).ok);
		const Project& project = session.context().project;
		const Definition* embeddedA = project.definition(QUuid(helperA));
		TEST_ASSERT(embeddedA && embeddedA->origin.library == library.id && project.definition(QUuid(helperB)));

		// Revision 2: the helpers' instances removed.
		Project bumped = library;
		Definition* block = bumped.definition(QUuid(unit));
		TEST_ASSERT(block && !block->sheets().empty());
		if (!block || block->sheets().empty())
			return;
		std::vector<Id> helpers;
		for (const Instance& instance : block->sheets().front().instances())
			if (instance.definition == QUuid(helperA) || instance.definition == QUuid(helperB))
				helpers.push_back(instance.id());
		TEST_COMPARE(helpers.size(), std::size_t(2));
		for (const Id id : helpers)
			TEST_ASSERT(block->remove(id));
		block->revision = 2;
		TEST_ASSERT(saveProject(file, bumped, error, false) && loadLibrary(file, bumped, error));
		session.setLibraries({ LibraryCommandsTestHelpers::standardLibrary(), bumped });

		const QByteArray before = writeProject(project);
		const int steps = session.undoStack().count();
		const CommandResult updated = session.run(QStringLiteral("library.update"));
		TEST_ASSERT_M(updated.ok, firstCode(updated).toStdString());
		TEST_COMPARE(updated.data.toStringList(), QStringList{ unit });
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(project.definition(QUuid(unit)) && project.definition(QUuid(unit))->revision == 2);
		TEST_ASSERT(project.definition(QUuid(helperA)) == nullptr);
		TEST_ASSERT(project.definition(QUuid(helperB)) != nullptr);
		TEST_ASSERT(project.definition(LibraryTestHelpers::stableId("lamp")) != nullptr);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(writeProject(project) == before);
		TEST_ASSERT(project.definition(QUuid(helperA)) != nullptr);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(project.definition(QUuid(helperA)) == nullptr);
	}
};

TEST_INSTANTIATE(TST_libraryUpdate);
