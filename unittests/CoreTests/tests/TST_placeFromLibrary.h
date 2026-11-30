// @file TST_placeFromLibrary.h
// @brief Tests of I-060: edit.place takes a standard part by English name or id from the libraries when the project
// lacks it (it is embedded with the instance, one undo step), on a new and on an opened project, an unknown name is
// refused with edit.unknownDefinition, and CircuitSimCli --script runs get the standard libraries too.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <QFile>
#include <QTemporaryDir>

namespace PlaceFromLibraryTestHelpers
{
	using namespace CircuitSimulator;

	const QString kLogicSwitchId = QStringLiteral("ff0191ab-5d91-5938-84e3-b69575d01dce");	// logic-basics.csim
	const QString kIndicatorId = QStringLiteral("e830ec5c-857b-5c97-9599-3bb8ec78a181");	// logic-basics.csim

	inline void addStandardLibraries(ProjectSession& session)
	{
		for (const Project& library : loadStandardLibraries())
			session.addLibrary(library);
	}

	inline int instanceCount(const ProjectSession& session)
	{
		const Definition* root = session.context().project.definition(session.context().project.root);
		return root && !root->sheets().empty() ? int(root->sheets().front().instances().size()) : -1;
	}
}

class TST_placeFromLibrary : public UnitTest::Test
{
	TEST_CLASS(TST_placeFromLibrary)
public:
	TST_placeFromLibrary()
		: Test("TST_placeFromLibrary")
	{
		ADD_TEST(TST_placeFromLibrary::standardLibrariesLoad);
		ADD_TEST(TST_placeFromLibrary::byNameAndIdOnNewProject);
		ADD_TEST(TST_placeFromLibrary::onProjectLackingPart);
		ADD_TEST(TST_placeFromLibrary::unknownNameRefused);
		ADD_TEST(TST_placeFromLibrary::undoRemovesEmbedded);
		ADD_TEST(TST_placeFromLibrary::cliScript);
	}

private:
	// loadStandardLibraries: electrical, then logic, each with its stable id and title.
	TEST_FUNCTION(standardLibrariesLoad)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const std::vector<Project> libraries = loadStandardLibraries();
		TEST_COMPARE(int(libraries.size()), 2);
		TEST_COMPARE(int(standardLibraryPaths().size()), 2);
		TEST_ASSERT(libraries.size() == 2 && libraries[0].properties.title == "Electrical basics" && libraries[1].properties.title == "Logic basics");
		TEST_ASSERT(libraries.size() == 2 && libraries[1].definition(QUuid(PlaceFromLibraryTestHelpers::kLogicSwitchId)));
	}

	// A new project has no parts: a logic switch by English name and an indicator by id are embedded and placed; placing
	// the switch again uses the embedded definition (no second copy).
	TEST_FUNCTION(byNameAndIdOnNewProject)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PlaceFromLibraryTestHelpers;

		ProjectSession session;
		addStandardLibraries(session);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(!session.context().project.definition(QUuid(kLogicSwitchId)));

		const CommandResult byName = session.run(QStringLiteral("edit.place"), { { "definition", "Logic switch" }, { "x", 20 }, { "y", 20 } });
		TEST_ASSERT_M(byName.ok, CommandTestHelpers::firstCode(byName).toStdString());
		const Definition* logicSwitch = session.context().project.definition(QUuid(kLogicSwitchId));
		TEST_ASSERT(logicSwitch && logicSwitch->origin.name == "Logic basics");

		const CommandResult byId = session.run(QStringLiteral("edit.place"), { { "definition", kIndicatorId }, { "x", 40 }, { "y", 20 } });
		TEST_ASSERT_M(byId.ok, CommandTestHelpers::firstCode(byId).toStdString());
		TEST_ASSERT(session.context().project.definition(QUuid(kIndicatorId)));
		TEST_COMPARE(instanceCount(session), 2);

		const std::size_t definitions = session.context().project.definitions().size();
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", "Logic switch" }, { "x", 20 }, { "y", 40 } }).ok);
		TEST_COMPARE(session.context().project.definitions().size(), definitions);
		TEST_COMPARE(instanceCount(session), 3);
	}

	// logic-contactor.csim has no indicator: placing one by name embeds it.
	TEST_FUNCTION(onProjectLackingPart)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PlaceFromLibraryTestHelpers;

		ProjectSession session;
		addStandardLibraries(session);
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", ":/examples/logic-contactor.csim" } }).ok);
		TEST_ASSERT(!session.context().project.definition(QUuid(kIndicatorId)));
		const int before = instanceCount(session);
		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", "Indicator" }, { "x", 60 }, { "y", 60 } });
		TEST_ASSERT_M(placed.ok, CommandTestHelpers::firstCode(placed).toStdString());
		TEST_ASSERT(session.context().project.definition(QUuid(kIndicatorId)));
		TEST_COMPARE(instanceCount(session), before + 1);
	}

	// A name neither the project nor a library has is refused with edit.unknownDefinition (the text); nothing changes.
	TEST_FUNCTION(unknownNameRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PlaceFromLibraryTestHelpers;

		ProjectSession session;
		addStandardLibraries(session);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QByteArray before = writeProject(session.context().project);
		const CommandResult refused = session.run(QStringLiteral("edit.place"), { { "definition", "No such part" }, { "x", 20 }, { "y", 20 } });
		TEST_ASSERT(!refused.ok);
		TEST_COMPARE(CommandTestHelpers::firstCode(refused), QString("edit.unknownDefinition"));
		TEST_ASSERT(!refused.diagnostics.empty() && refused.diagnostics.front().arguments.value(0) == "No such part");
		TEST_ASSERT(writeProject(session.context().project) == before);
	}

	// One undo step takes back the instance and the definition brought in with it, byte for byte; redo brings both back.
	TEST_FUNCTION(undoRemovesEmbedded)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PlaceFromLibraryTestHelpers;

		ProjectSession session;
		addStandardLibraries(session);
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", ":/examples/logic-contactor.csim" } }).ok);
		const QByteArray before = writeProject(session.context().project);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", "Indicator" }, { "x", 60 }, { "y", 60 } }).ok);
		const QByteArray placed = writeProject(session.context().project);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(!session.context().project.definition(QUuid(kIndicatorId)));
		TEST_ASSERT(writeProject(session.context().project) == before);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(writeProject(session.context().project) == placed);
	}

	// CircuitSimCli --script: without a project (a new one), and on a project lacking the part, edit.place by name and by
	// id passes; an unknown name fails with edit.unknownDefinition.
	TEST_FUNCTION(cliScript)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace PlaceFromLibraryTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const auto writeScript = [&dir](const QString& name, const QString& code) {
			QFile file(dir.filePath(name));
			file.open(QIODevice::WriteOnly);
			file.write(code.toUtf8());
			return file.fileName();
		};
		CliOptions options;
		int exitCode = -1;
		options.script = writeScript("place1.js", "edit.place({definition: 'Logic switch', x: 20, y: 20}); log('placed');\n");
		QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(output == "placed\nresult pass\n" && exitCode == 0, output.toStdString());

		options.script = writeScript("place2.js", QStringLiteral("edit.place({definition: '%1', x: 20, y: 20}); log('placed');\n").arg(kIndicatorId));
		output = cliOutput(options, exitCode);
		TEST_ASSERT_M(output == "placed\nresult pass\n" && exitCode == 0, output.toStdString());

		options.project = QStringLiteral(":/examples/logic-contactor.csim");
		options.script = writeScript("place3.js", "edit.place({definition: 'Indicator', x: 60, y: 60}); log('placed');\n");
		output = cliOutput(options, exitCode);
		TEST_ASSERT_M(output == "placed\nresult pass\n" && exitCode == 0, output.toStdString());

		options.script = writeScript("place4.js", "edit.place({definition: 'No such part', x: 60, y: 60});\n");
		output = cliOutput(options, exitCode);
		TEST_COMPARE(exitCode, 1);
		TEST_ASSERT_M(output == "error runtime line 1: edit.place: error edit.unknownDefinition (No such part)\nresult fail\n", output.toStdString());
	}
};

TEST_INSTANTIATE(TST_placeFromLibrary);
