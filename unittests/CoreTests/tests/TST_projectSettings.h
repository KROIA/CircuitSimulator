// @file TST_projectSettings.h
// @brief Tests of the project id, properties and settings (T-039): the id stays across save and load and is assigned
// on load when missing; deterministic read and write (defaults not written); sim.start takes simulationStepMs;
// project.setProperties and project.setSettings are partial, validated and undoable; query.project.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_file.h"
#include "tests/TST_projectSession.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cmath>
#include <limits>

namespace ProjectSettingsTestHelpers
{
	using namespace CircuitSimulator;

	const QUuid kProjectId("5e77a000-0000-4000-8000-000000000039");

	inline QVariantMap projectInfo(ProjectSession& session)
	{
		return session.run(QStringLiteral("query.project")).data.toMap();
	}

	inline QString idOf(ProjectSession& session)
	{
		return projectInfo(session).value(QStringLiteral("id")).toString();
	}

	// The sample project of TST_file with every property and setting away from its default.
	inline Project fullProject()
	{
		Project project = FileTestHelpers::sampleProject();
		project.id = kProjectId;
		project.properties.title = QString::fromUtf8("Stern-Dreieck \xc3\xa4");
		project.properties.author = QStringLiteral("A. Krieg");
		project.properties.modified = QDateTime::fromString(QStringLiteral("2026-11-12T10:30:00Z"), Qt::ISODate);
		project.settings.symbolStandard = QStringLiteral("ANSI");
		project.settings.gridMm = 5;
		project.settings.simulationStepMs = 0.5;
		project.settings.tags.prefixSign = false;
		return project;
	}

	inline QJsonObject topLevel(const QByteArray& json)
	{
		return QJsonDocument::fromJson(json).object();
	}
}

class TST_projectSettings : public UnitTest::Test
{
	TEST_CLASS(TST_projectSettings)
public:
	TST_projectSettings()
		: Test("TST_projectSettings")
	{
		ADD_TEST(TST_projectSettings::idStableAndAssignedOnLoad);
		ADD_TEST(TST_projectSettings::readWriteDeterministic);
		ADD_TEST(TST_projectSettings::refusedValuesInFile);
		ADD_TEST(TST_projectSettings::simStartUsesStep);
		ADD_TEST(TST_projectSettings::undoRedo);
		ADD_TEST(TST_projectSettings::validationRefusals);
		ADD_TEST(TST_projectSettings::transactionRollsBack);
	}

private:
	TEST_FUNCTION(idStableAndAssignedOnLoad)
	{
		TEST_START;
		using namespace ProjectSettingsTestHelpers;
		using namespace ProjectSessionTestHelpers;

		// The example has no id: each load assigns a new one.
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QString first = idOf(session);
		TEST_ASSERT(!QUuid(first).isNull());
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QString assigned = idOf(session);
		TEST_ASSERT(!QUuid(assigned).isNull() && assigned != first);

		// Saved, it keeps that id through save, load and save again.
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("latch.csim");
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", path } }).ok);
		TEST_COMPARE(idOf(session), assigned);
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		TEST_COMPARE(idOf(session), assigned);
		TEST_ASSERT(session.run(QStringLiteral("file.save")).ok);
		Project reloaded;
		Diagnostic error;
		TEST_ASSERT(loadProject(path, reloaded, error));
		TEST_COMPARE(reloaded.id.toString(QUuid::WithoutBraces), assigned);

		// A project without an id (never loaded) gets one on its first save.
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(context.project.id.isNull());
		TEST_ASSERT(registry.run(QStringLiteral("file.save"), context, { { "path", dir.filePath("new.csim") } }).ok);
		TEST_ASSERT(!context.project.id.isNull());
		Project saved;
		TEST_ASSERT(loadProject(dir.filePath("new.csim"), saved, error));
		TEST_ASSERT(saved.id == context.project.id);

		// file.save stamps the modified date (UTC, whole seconds), within the save.
		const QDateTime modified = context.project.properties.modified;
		TEST_ASSERT(modified.isValid() && modified.offsetFromUtc() == 0 && modified.time().msec() == 0);
		TEST_ASSERT(saved.properties.modified == modified);
		TEST_ASSERT(std::abs(modified.secsTo(QDateTime::currentDateTimeUtc())) < 3600);

		// A failed save keeps id and date as they were.
		CommandContext unsaved;
		const CommandResult failed = registry.run(QStringLiteral("file.save"), unsaved, { { "path", dir.filePath("missing/dir/x.csim") } });
		TEST_ASSERT(!failed.ok && unsaved.project.id.isNull() && !unsaved.project.properties.modified.isValid());
	}

	TEST_FUNCTION(readWriteDeterministic)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;
		using namespace ProjectSettingsTestHelpers;

		// Same project, same bytes; write, read, write gives the same bytes and the same values.
		const Project full = fullProject();
		const QByteArray written = writeProject(full);
		TEST_ASSERT(written == writeProject(fullProject()));
		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, read, error), (error.code + " " + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(read.id == kProjectId && read.properties == full.properties && read.settings == full.settings);
		const QByteArray again = writeProject(read);
		TEST_ASSERT_M(again == written, firstDifference(again, written));

		// The layout: id, properties and settings at the top level, keys sorted.
		const QByteArray expected = "    \"id\": \"5e77a000-0000-4000-8000-000000000039\",\n"
									"    \"properties\": {\n"
									"        \"author\": \"A. Krieg\",\n"
									"        \"modified\": \"2026-11-12T10:30:00Z\",\n"
									"        \"title\": \"Stern-Dreieck \xc3\xa4\"\n"
									"    },\n"
									"    \"root\": \"9a1e0000-0000-4000-8000-000000000001\",\n"
									"    \"settings\": {\n"
									"        \"gridMm\": 5,\n"
									"        \"simulationStepMs\": 0.5,\n"
									"        \"symbolStandard\": \"ANSI\",\n"
									"        \"tags\": {\n"
									"            \"prefixSign\": false\n"
									"        }\n"
									"    },\n";
		TEST_ASSERT_M(written.contains(expected), written.right(700).toStdString());

		// Defaults are not written: a project without id, properties and settings has none of the keys.
		const QJsonObject plain = topLevel(writeProject(sampleProject()));
		TEST_ASSERT(!plain.contains("id") && !plain.contains("properties") && !plain.contains("settings"));
		Project partial = sampleProject();
		partial.properties.title = QStringLiteral("Latch");
		partial.settings.gridMm = 5;
		const QJsonObject some = topLevel(writeProject(partial));
		TEST_ASSERT(some.value("properties").toObject() == QJsonObject({ { "title", "Latch" } }));
		TEST_ASSERT(some.value("settings").toObject() == QJsonObject({ { "gridMm", 5 } }));

		// Settings written at their default value read as the default and are dropped on write.
		QByteArray explicitDefaults = writeProject(sampleProject());
		explicitDefaults.replace("\"root\":", "\"settings\": { \"gridMm\": 2.5, \"symbolStandard\": \"IEC\", \"simulationStepMs\": 1, \"tags\": { \"prefixSign\": true, \"aspects\": \"auto\" }, \"defaultSheetFormat\": \"A3-landscape\", \"erc\": {} },\n    \"root\":");
		Project defaults;
		TEST_ASSERT_M(readProject(explicitDefaults, defaults, error), (error.code + " " + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(defaults.settings == ProjectSettings());
		TEST_ASSERT(writeProject(defaults) == writeProject(sampleProject()));

		// A date with an offset reads as UTC.
		QByteArray offset = writeProject(sampleProject());
		offset.replace("\"root\":", "\"properties\": { \"modified\": \"2026-11-12T11:30:00+01:00\" },\n    \"root\":");
		Project dated;
		TEST_ASSERT(readProject(offset, dated, error));
		TEST_ASSERT(dated.properties.modified == full.properties.modified);
		TEST_ASSERT(topLevel(writeProject(dated)).value("properties").toObject().value("modified") == "2026-11-12T10:30:00Z");

		// readProject keeps a missing id null (the text round-trips); loadProject assigns one.
		Project noId;
		TEST_ASSERT(readProject(writeProject(sampleProject()), noId, error));
		TEST_ASSERT(noId.id.isNull());
	}

	TEST_FUNCTION(refusedValuesInFile)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		const QByteArray valid = writeProject(sampleProject());
		std::string problems;
		auto expect = [&](const char* insert, const QString& position)
		{
			QByteArray json = valid;
			json.replace("\"root\":", QByteArray(insert) + ",\n    \"root\":");
			const Diagnostic d = refusal(json);
			if (d.code != "file.invalid" || d.arguments.value(0) != position)
				problems += std::string("\n  ") + insert + ": got " + (d.code + " " + d.arguments.join(' ')).toStdString();
		};
		expect("\"id\": \"not-a-uuid\"", "/id");
		expect("\"properties\": []", "/properties");
		expect("\"properties\": { \"title\": 5 }", "/properties/title");
		expect("\"properties\": { \"modified\": \"yesterday\" }", "/properties/modified");
		expect("\"settings\": { \"gridMm\": 0 }", "/settings/gridMm");
		expect("\"settings\": { \"gridMm\": 101 }", "/settings/gridMm");
		expect("\"settings\": { \"simulationStepMs\": \"1\" }", "/settings/simulationStepMs");
		expect("\"settings\": { \"simulationStepMs\": -1 }", "/settings/simulationStepMs");
		expect("\"settings\": { \"symbolStandard\": \"\" }", "/settings/symbolStandard");
		expect("\"settings\": { \"tags\": { \"prefixSign\": 1 } }", "/settings/tags/prefixSign");
		TEST_ASSERT_M(problems.empty(), "wrong refusal:" + problems);
	}

	TEST_FUNCTION(simStartUsesStep)
	{
		TEST_START;
		using namespace ProjectSettingsTestHelpers;
		using namespace CommandTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		auto oneStep = [&](const QVariantMap& start)
		{
			if (!registry.run(QStringLiteral("sim.start"), context, start).ok)
				return -1.0;
			const double time = registry.run(QStringLiteral("sim.step"), context).data.toDouble();
			registry.run(QStringLiteral("sim.stop"), context);
			return time;
		};
		TEST_ASSERT(std::abs(oneStep({}) - 0.001) < 1e-12);	// default 1 ms
		TEST_ASSERT(registry.run(QStringLiteral("project.setSettings"), context, { { "simulationStepMs", 10 } }).ok);
		TEST_ASSERT(std::abs(oneStep({}) - 0.010) < 1e-12);
		TEST_ASSERT(std::abs(oneStep({ { "stepMs", 2 } }) - 0.002) < 1e-12);	// the caller's step wins
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.start"), context, { { "stepMs", 0 } })), QString("command.badArgument"));
		TEST_ASSERT(!context.simulating());
	}

	TEST_FUNCTION(undoRedo)
	{
		TEST_START;
		using namespace ProjectSettingsTestHelpers;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QByteArray initial = bytesOf(session);
		TEST_ASSERT(!session.isEnabled(QStringLiteral("edit.undo")));

		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "title", "Latch" }, { "author", "AK" } }).ok);
		const QByteArray titled = bytesOf(session);
		TEST_ASSERT(titled != initial && session.isEnabled(QStringLiteral("edit.undo")) && !session.isClean());

		// Partial: only the given values change.
		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "author", "BK" } }).ok);
		const QByteArray authored = bytesOf(session);
		const QVariantMap properties = projectInfo(session).value("properties").toMap();
		TEST_ASSERT(properties.value("title") == "Latch" && properties.value("author") == "BK");

		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"), { { "gridMm", 5 }, { "tagPrefixSign", false } }).ok);
		const QByteArray set = bytesOf(session);
		const QVariantMap settings = projectInfo(session).value("settings").toMap();
		TEST_ASSERT(settings.value("gridMm").toDouble() == 5 && !settings.value("tagPrefixSign").toBool());
		TEST_ASSERT(settings.value("symbolStandard") == "IEC" && settings.value("simulationStepMs").toDouble() == 1);

		// The same values again change nothing: no undo step.
		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"), { { "gridMm", 5 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == authored);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == titled);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == initial);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == set);

		// Undo after a save keeps the modified date of that save.
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", dir.filePath("latch.csim") } }).ok);
		const QDateTime saved = session.context().project.properties.modified;
		TEST_ASSERT(saved.isValid());
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.context().project.properties.title == "Latch" && session.context().project.properties.author == "AK");
		TEST_ASSERT(session.context().project.properties.modified == saved);
		TEST_ASSERT(session.context().project.settings == ProjectSettings());
	}

	TEST_FUNCTION(validationRefusals)
	{
		TEST_START;
		using namespace ProjectSettingsTestHelpers;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QByteArray before = bytesOf(session);
		auto refused = [&](const char* command, const QVariantMap& args, const QString& code, const QString& argument)
		{
			const CommandResult result = session.run(QString::fromLatin1(command), args);
			return !result.ok && firstCode(result) == code && result.diagnostics.front().arguments.value(1) == argument;
		};
		const QString bad = QStringLiteral("command.badArgument");
		TEST_ASSERT(refused("project.setSettings", { { "gridMm", 0 } }, bad, "gridMm"));
		TEST_ASSERT(refused("project.setSettings", { { "gridMm", -2.5 } }, bad, "gridMm"));
		TEST_ASSERT(refused("project.setSettings", { { "gridMm", 100.5 } }, bad, "gridMm"));
		TEST_ASSERT(refused("project.setSettings", { { "gridMm", std::numeric_limits<double>::quiet_NaN() } }, bad, "gridMm"));
		TEST_ASSERT(refused("project.setSettings", { { "simulationStepMs", 0 } }, bad, "simulationStepMs"));
		TEST_ASSERT(refused("project.setSettings", { { "simulationStepMs", 1001 } }, bad, "simulationStepMs"));
		TEST_ASSERT(refused("project.setSettings", { { "symbolStandard", "" } }, bad, "symbolStandard"));
		TEST_ASSERT(refused("project.setSettings", { { "symbolStandard", 5 } }, bad, "symbolStandard"));
		TEST_ASSERT(refused("project.setSettings", { { "tagPrefixSign", "yes" } }, bad, "tagPrefixSign"));
		TEST_ASSERT(refused("project.setSettings", { { "colour", "dark" } }, "command.unknownArgument", "colour"));
		TEST_ASSERT(refused("project.setProperties", { { "title", "two\nlines" } }, bad, "title"));
		TEST_ASSERT(refused("project.setProperties", { { "author", 7 } }, bad, "author"));
		// A refused update changes nothing, also not the valid values given with it.
		TEST_ASSERT(refused("project.setSettings", { { "gridMm", 5 }, { "simulationStepMs", -1 } }, bad, "simulationStepMs"));
		TEST_ASSERT(bytesOf(session) == before && !session.isEnabled(QStringLiteral("edit.undo")));

		// Edit-mode commands: refused while simulating; query.project works in both modes.
		TEST_ASSERT(session.run(QStringLiteral("sim.start"), { { "threaded", false } }).ok);
		TEST_ASSERT(refused("project.setSettings", { { "gridMm", 5 } }, "command.disabled", QString()));
		TEST_ASSERT(refused("project.setProperties", { { "title", "x" } }, "command.disabled", QString()));
		TEST_ASSERT(session.run(QStringLiteral("query.project")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);

		// Title and help like the other commands.
		for (const char* id : { "project.setSettings", "project.setProperties", "query.project" })
		{
			const CommandInfo* info = session.registry().info(QString::fromLatin1(id));
			TEST_ASSERT(info && !info->title.isEmpty() && !info->description.isEmpty());
		}
		TEST_ASSERT(session.registry().info("query.project")->flags & CommandFlag::Query);
	}

	TEST_FUNCTION(transactionRollsBack)
	{
		TEST_START;
		using namespace ProjectSettingsTestHelpers;

		Project project = fullProject();
		{
			Transaction t(project, QStringLiteral("test"));
			t.editSettings().gridMm = 10;
			t.editProperties().title = QStringLiteral("changed");
		}	// destroyed open: rolled back
		TEST_ASSERT(project.settings == fullProject().settings && project.properties == fullProject().properties);

		Transaction t(project, QStringLiteral("test"));
		t.editSettings().gridMm = 10;
		const CommitResult commit = t.commit();
		TEST_ASSERT(commit.project.settings && !commit.project.properties);
		TEST_ASSERT(commit.project.settings->before.gridMm == 5 && commit.project.settings->after.gridMm == 10);
	}
};

TEST_INSTANTIATE(TST_projectSettings);
