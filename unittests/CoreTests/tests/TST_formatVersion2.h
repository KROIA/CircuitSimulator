// @file TST_formatVersion2.h
// @brief Tests of format version 2 (T-095, D-045 Q10, 04 sections 2 and 4): the v1 fixture migrates to the v2 golden
// byte for byte; version 3 is refused; file.open loadOnly (the default, also of the CLI) never writes and a save over
// the old file needs confirmOlder; migrateAndSave writes v2 with a backup; every documentation key round-trips and is
// omitted at its default; bad values are refused with their JSON pointer; deviceDesignation; device.setArticle,
// device.setAspects and the new project properties and settings; copy and paste keep article and aspects; a part
// whose behaviour the build does not know loads and refuses to compile with compile.unknownBehaviour (I-059, M6 Q15).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_file.h"
#include "tests/TST_projectSession.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace FormatVersion2TestHelpers
{
	using namespace CircuitSimulator;

	inline QString v1Path() { return QStringLiteral(CS_FIXTURES_DIR "/migration/v1.csim"); }
	inline QString v2Path() { return QStringLiteral(CS_FIXTURES_DIR "/migration/v2.csim"); }
	const QString kLatch = QStringLiteral(":/examples/latch.csim");

	inline QByteArray contentOf(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	inline bool writeFile(const QString& path, const QByteArray& bytes)
	{
		QFile file(path);
		return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
	}

	inline int versionOf(const QByteArray& json)
	{
		return QJsonDocument::fromJson(json).object().value(QStringLiteral("formatVersion")).toInt();
	}

	inline std::string describe(const Diagnostic& error)
	{
		return (error.code + " " + error.arguments.join(' ')).toStdString();
	}

	// The sample project of TST_file with every documentation key of version 2 away from its default.
	inline Project documentedProject()
	{
		using namespace FileTestHelpers;
		Project project = sampleProject();
		ProjectProperties& properties = project.properties;
		properties.company = QStringLiteral("ACME");
		properties.customer = QString::fromUtf8("M\xc3\xbcller AG");
		properties.drawingNumber = QStringLiteral("D-0815");
		properties.documentRevision = QStringLiteral("B");
		properties.plant = QStringLiteral("Hall 3");
		properties.location = QStringLiteral("Bern");
		properties.checkedBy = QStringLiteral("BK");
		properties.fields = { { "order", "4711" }, { "project", "Pump" } };
		ProjectSettings& settings = project.settings;
		settings.tags.prefixSign = false;
		settings.tags.aspects = TagAspects::Always;
		settings.defaultSheetFormat = QStringLiteral("A4-portrait");
		settings.erc = { { "erc.unconnectedPin", ErcSeverity::Off }, { "erc.duplicateTag", ErcSeverity::Error } };
		Definition* root = project.definition(kRoot);
		Sheet* control = root->sheet(1);
		control->format = QStringLiteral("A3-landscape");
		control->function = QStringLiteral("A1");
		control->location = QStringLiteral("S2");
		control->fields = { { "approved", "AK" } };
		Device* s1 = root->device(2);
		s1->function = QStringLiteral("B7");
		s1->location = QStringLiteral("S9");
		s1->article.manufacturer = QStringLiteral("Siemens");
		s1->article.orderNumber = QStringLiteral("3SU1100-0AB20-1BA0");
		s1->article.description = QStringLiteral("Pushbutton green");
		s1->article.contacts = { 1, 2, 3, {} };
		return project;
	}
}

class TST_formatVersion2 : public UnitTest::Test
{
	TEST_CLASS(TST_formatVersion2)
public:
	TST_formatVersion2()
		: Test("TST_formatVersion2")
	{
		ADD_TEST(TST_formatVersion2::v1MigratesToGolden);
		ADD_TEST(TST_formatVersion2::versionsRefused);
		ADD_TEST(TST_formatVersion2::migrationStepCases);
		ADD_TEST(TST_formatVersion2::loadOnlyNeedsConfirm);
		ADD_TEST(TST_formatVersion2::migrateAndSaveWrites);
		ADD_TEST(TST_formatVersion2::cliNeverWrites);
		ADD_TEST(TST_formatVersion2::documentationKeysRoundTrip);
		ADD_TEST(TST_formatVersion2::documentationKeysRefused);
		ADD_TEST(TST_formatVersion2::designationTable);
		ADD_TEST(TST_formatVersion2::deviceCommands);
		ADD_TEST(TST_formatVersion2::projectCommands);
		ADD_TEST(TST_formatVersion2::unknownBehaviourRefusesStart);
		ADD_TEST(TST_formatVersion2::copyPasteKeepsArticle);
	}

private:
	// 04 section 4: one golden file per old version; the v1 fixture read and written is the v2 golden byte for byte.
	TEST_FUNCTION(v1MigratesToGolden)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;
		using namespace FormatVersion2TestHelpers;

		const QByteArray v1 = contentOf(v1Path());
		const QByteArray expected = withCurrentVersion(contentOf(v2Path()));
		TEST_ASSERT(!v1.isEmpty() && !expected.isEmpty() && versionOf(v1) == 1);
		Project migrated;
		Diagnostic error;
		int from = -1;
		TEST_ASSERT_M(readProject(v1, migrated, error, &from), describe(error));
		TEST_COMPARE(from, 1);
		TEST_ASSERT(!migrated.settings.tags.prefixSign && migrated.settings.extra.isEmpty());
		const QByteArray written = writeProject(migrated);
		TEST_ASSERT_M(written == expected, firstDifference(written, expected));

		// The golden itself is current: no migration, same bytes. loadProject reports it too.
		Project current;
		TEST_ASSERT_M(readProject(expected, current, error, &from), describe(error));
		TEST_COMPARE(from, 0);
		TEST_ASSERT(writeProject(current) == expected);
		Project loaded;
		TEST_ASSERT(loadProject(v1Path(), loaded, error, &from) && from == 1);
		// Sheets migrated from v1 have no paper (D-045 Q3).
		for (const Sheet& sheet : migrated.definition(kRoot)->sheets())
			TEST_COMPARE(sheet.format, QStringLiteral("none"));
	}

	TEST_FUNCTION(versionsRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;
		using namespace FormatVersion2TestHelpers;

		const QString valid = QString::fromUtf8(contentOf(v2Path()));
		const Diagnostic newer = refusal(QString(valid).replace("\"formatVersion\": 2", "\"formatVersion\": 3").toUtf8());
		TEST_COMPARE(newer.code, QStringLiteral("file.newerVersion"));
		TEST_ASSERT_M(newer.arguments == QStringList({ "/formatVersion", "3", "0.0.0" }), newer.arguments.join(' ').toStdString());
		const Diagnostic zero = refusal(QString(valid).replace("\"formatVersion\": 2", "\"formatVersion\": 0").toUtf8());
		TEST_ASSERT(zero.code == "file.invalid" && zero.arguments.value(0) == "/formatVersion");
		TEST_COMPARE(kFormatVersion, 2);
	}

	// Step 1->2 on the JSON: tagPrefixSign moves into tags (kept beside a v1 extra `tags`), and a refusal after the
	// step names the position in the migrated layout.
	TEST_FUNCTION(migrationStepCases)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;
		using namespace FormatVersion2TestHelpers;

		const QString v1 = QString::fromUtf8(contentOf(v1Path()));
		Project project;
		Diagnostic error;

		// Without settings: nothing to move.
		QString plain = v1;
		plain.replace(QRegularExpression("    \"settings\": \\{[^}]*\\},\n"), QString());
		TEST_ASSERT_M(readProject(plain.toUtf8(), project, error), describe(error));
		TEST_ASSERT(project.settings == ProjectSettings());

		// A v1 extra `tags` object keeps its keys and gets prefixSign; its own prefixSign wins.
		QString withTags = v1;
		withTags.replace("\"tagPrefixSign\": false", "\"tagPrefixSign\": false, \"tags\": { \"aspects\": \"never\", \"x\": 1 }");
		TEST_ASSERT_M(readProject(withTags.toUtf8(), project, error), describe(error));
		TEST_ASSERT(!project.settings.tags.prefixSign && project.settings.tags.aspects == TagAspects::Never);
		TEST_ASSERT(project.settings.tags.extra == QJsonObject({ { "x", 1 } }));
		QString both = v1;
		both.replace("\"tagPrefixSign\": false", "\"tagPrefixSign\": false, \"tags\": { \"prefixSign\": true }");
		TEST_ASSERT_M(readProject(both.toUtf8(), project, error), describe(error));
		TEST_ASSERT(project.settings.tags.prefixSign);

		// A bad prefix sign is refused at its migrated position.
		QString bad = v1;
		bad.replace("\"tagPrefixSign\": false", "\"tagPrefixSign\": 1");
		const Diagnostic refused = refusal(bad.toUtf8());
		TEST_ASSERT_M(refused.code == "file.invalid" && refused.arguments.value(0) == "/settings/tags/prefixSign", describe(refused));

		// In a v2 file tagPrefixSign is no longer known: kept as an extra.
		QString v2 = QString::fromUtf8(contentOf(v2Path()));
		v2.replace("\"gridMm\": 5,", "\"gridMm\": 5, \"tagPrefixSign\": true,");
		TEST_ASSERT_M(readProject(v2.toUtf8(), project, error), describe(error));
		TEST_ASSERT(!project.settings.tags.prefixSign && project.settings.extra == QJsonObject({ { "tagPrefixSign", true } }));
	}

	// file.open without `older` is loadOnly: the v1 file stays; a save over it is refused until confirmed; a save to
	// another file is allowed and that file becomes the project's.
	TEST_FUNCTION(loadOnlyNeedsConfirm)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace FormatVersion2TestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("old.csim");
		const QByteArray v1 = contentOf(v1Path());
		TEST_ASSERT(writeFile(path, v1));

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		TEST_COMPARE(session.context().olderFormat, 1);
		TEST_COMPARE(session.run(QStringLiteral("query.project")).data.toMap().value("olderFormat").toInt(), 1);
		TEST_ASSERT(contentOf(path) == v1 && !QFile::exists(path + ".bak"));

		const CommandResult refused = session.run(QStringLiteral("file.save"));
		TEST_ASSERT(!refused.ok && firstCode(refused) == "file.olderFormatOverwrite");
		TEST_ASSERT(refused.diagnostics.front().source == Diagnostic::Source::File);
		TEST_ASSERT(refused.diagnostics.front().arguments == QStringList({ path, "1" }));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("file.saveAs"), { { "path", path } })), QStringLiteral("file.olderFormatOverwrite"));
		TEST_ASSERT(contentOf(path) == v1);

		// Save as a new file: allowed, it becomes the project's file; the old one stays v1.
		const QString copy = dir.filePath("new.csim");
		TEST_ASSERT(session.run(QStringLiteral("file.saveAs"), { { "path", copy } }).ok);
		TEST_ASSERT(session.context().olderFormat == 0 && session.context().path == copy && versionOf(contentOf(copy)) == 2);
		TEST_ASSERT(session.run(QStringLiteral("file.save")).ok);
		TEST_ASSERT(contentOf(path) == v1);

		// Confirmed: written as v2, the backup keeps the v1 bytes.
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path }, { "older", "loadOnly" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "confirmOlder", true } }).ok);
		TEST_ASSERT(versionOf(contentOf(path)) == 2 && contentOf(path + ".bak") == v1 && session.context().olderFormat == 0);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(session.run(QStringLiteral("file.save")).ok);	// no longer older
	}

	TEST_FUNCTION(migrateAndSaveWrites)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace FileTestHelpers;
		using namespace FormatVersion2TestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("old.csim");
		const QByteArray v1 = contentOf(v1Path());
		TEST_ASSERT(writeFile(path, v1));

		ProjectSession session;
		TEST_COMPARE(firstCode(session.run(QStringLiteral("file.open"), { { "path", path }, { "older", "convert" } })), QStringLiteral("command.badArgument"));
		const CommandResult opened = session.run(QStringLiteral("file.open"), { { "path", path }, { "older", "migrateAndSave" } });
		TEST_ASSERT(opened.ok && opened.diagnostics.empty());
		TEST_ASSERT(session.context().olderFormat == 0 && session.isClean() && !session.isEnabled(QStringLiteral("edit.undo")));
		const QByteArray written = contentOf(path);
		TEST_ASSERT(versionOf(written) == 2 && contentOf(path + ".bak") == v1);
		Project reread;
		Diagnostic error;
		int from = -1;
		TEST_ASSERT(readProject(written, reread, error, &from) && from == 0);
		TEST_ASSERT(!reread.settings.tags.prefixSign);

		// A current file is not written by migrateAndSave.
		QTemporaryDir other;
		const QString current = other.filePath("current.csim");
		TEST_ASSERT(writeFile(current, written));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", current }, { "older", "migrateAndSave" } }).ok);
		TEST_ASSERT(!QFile::exists(current + ".bak") && contentOf(current) == written);
	}

	// The CLI opens without `older` (loadOnly) and never writes the project file.
	TEST_FUNCTION(cliNeverWrites)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace FormatVersion2TestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("old.csim");
		QByteArray v1 = contentOf(kLatch);
		v1.replace("\"formatVersion\": 2,", "\"formatVersion\": 1,");
		TEST_ASSERT(versionOf(v1) == 1 && writeFile(path, v1));
		CliOptions options;
		options.project = path;
		options.time = 0.1;
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.contains("result pass"), output.toStdString());
		TEST_ASSERT(contentOf(path) == v1 && !QFile::exists(path + ".bak"));
	}

	TEST_FUNCTION(documentationKeysRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;
		using namespace FormatVersion2TestHelpers;

		const Project full = documentedProject();
		const QByteArray written = writeProject(full);
		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, read, error), describe(error));
		TEST_ASSERT(read.properties == full.properties && read.settings == full.settings);
		TEST_ASSERT(*read.definition(kRoot) == *full.definition(kRoot));
		const QByteArray again = writeProject(read);
		TEST_ASSERT_M(again == written, firstDifference(again, written));

		// The layout of the new keys (sorted, defaults left out).
		const QByteArray device = "                {\n"
								  "                    \"article\": {\n"
								  "                        \"contacts\": {\n"
								  "                            \"main\": 3,\n"
								  "                            \"nc\": 2,\n"
								  "                            \"no\": 1\n"
								  "                        },\n"
								  "                        \"description\": \"Pushbutton green\",\n"
								  "                        \"manufacturer\": \"Siemens\",\n"
								  "                        \"orderNumber\": \"3SU1100-0AB20-1BA0\"\n"
								  "                    },\n"
								  "                    \"function\": \"B7\",\n"
								  "                    \"id\": 2,\n"
								  "                    \"location\": \"S9\",\n"
								  "                    \"tag\": \"S1\"\n"
								  "                },\n";
		TEST_ASSERT_M(written.contains(device), written.toStdString());
		const QByteArray settings = "    \"settings\": {\n"
									"        \"defaultSheetFormat\": \"A4-portrait\",\n"
									"        \"erc\": {\n"
									"            \"erc.duplicateTag\": \"error\",\n"
									"            \"erc.unconnectedPin\": \"off\"\n"
									"        },\n"
									"        \"tags\": {\n"
									"            \"aspects\": \"always\",\n"
									"            \"prefixSign\": false\n"
									"        }\n"
									"    },\n";
		TEST_ASSERT_M(written.contains(settings), written.right(1200).toStdString());
		const QJsonObject top = QJsonDocument::fromJson(written).object();
		const QJsonObject properties = top.value("properties").toObject();
		TEST_ASSERT(properties.value("checkedBy") == "BK" && properties.value("documentRevision") == "B" && properties.value("drawingNumber") == "D-0815");
		TEST_ASSERT(properties.value("fields").toObject() == QJsonObject({ { "order", "4711" }, { "project", "Pump" } }));
		const QJsonObject control = top.value("definitions").toArray().at(1).toObject().value("sheets").toArray().at(0).toObject();
		TEST_ASSERT(control.value("format") == "A3-landscape" && control.value("function") == "A1" && control.value("location") == "S2");
		TEST_ASSERT(control.value("fields").toObject() == QJsonObject({ { "approved", "AK" } }));
		const QJsonObject power = top.value("definitions").toArray().at(1).toObject().value("sheets").toArray().at(1).toObject();
		TEST_ASSERT(!power.contains("format") && !power.contains("function") && !power.contains("fields"));

		// Every key at its default is omitted: the sample project writes none of them.
		const QByteArray plain = writeProject(sampleProject());
		for (const char* key : { "\"article\"", "\"function\"", "\"location\"", "\"fields\"", "\"format\": \"none\"", "\"format\": \"A", "\"tags\"", "\"erc\"",
								 "\"defaultSheetFormat\"", "\"company\"", "\"checkedBy\"" })
			TEST_ASSERT_M(!plain.contains(key), key);

		// Written at their default, they read as the default and are dropped on write.
		QByteArray explicitDefaults = plain;
		explicitDefaults.replace("\"tag\": \"S1\"", "\"tag\": \"S1\", \"function\": \"\", \"article\": { \"contacts\": { \"no\": 0 }, \"manufacturer\": \"\" }");
		explicitDefaults.replace("\"name\": \"Control\",", "\"name\": \"Control\", \"format\": \"none\", \"fields\": {},");
		explicitDefaults.replace("\"root\":", "\"settings\": { \"tags\": {}, \"defaultSheetFormat\": \"A3-landscape\" }, \"properties\": { \"company\": \"\", \"fields\": {} },\n    \"root\":");
		Project defaults;
		TEST_ASSERT_M(readProject(explicitDefaults, defaults, error), describe(error));
		TEST_ASSERT(writeProject(defaults) == plain);

		// Unknown keys inside the new objects survive (T-022).
		QByteArray extras = written;
		extras.replace("\"main\": 3,", "\"main\": 3, \"spare\": 1,");
		extras.replace("\"description\": \"Pushbutton green\",", "\"description\": \"Pushbutton green\", \"ean\": \"123\",");
		extras.replace("\"aspects\": \"always\",", "\"aspects\": \"always\", \"style\": \"x\",");
		Project kept;
		TEST_ASSERT_M(readProject(extras, kept, error), describe(error));
		TEST_ASSERT(kept.definition(kRoot)->device(2)->article.contacts.extra == QJsonObject({ { "spare", 1 } }));
		TEST_ASSERT(kept.definition(kRoot)->device(2)->article.extra == QJsonObject({ { "ean", "123" } }));
		TEST_ASSERT(kept.settings.tags.extra == QJsonObject({ { "style", "x" } }));
		TEST_ASSERT(writeProject(kept).contains("\"spare\": 1"));
	}

	TEST_FUNCTION(documentationKeysRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;
		using namespace FormatVersion2TestHelpers;

		const QString valid = QString::fromUtf8(writeProject(documentedProject()));
		std::string problems;
		auto expect = [&](const QString& from, const QString& to, const QString& code, const QString& position) {
			if (!valid.contains(from))
				problems += "\n  missing " + from.toStdString();
			const Diagnostic d = refusal(QString(valid).replace(from, to).toUtf8());
			if (d.code != code || d.arguments.value(0) != position)
				problems += "\n  " + to.toStdString() + ": got " + describe(d);
		};
		const QString sheet = "/definitions/1/sheets/0";
		const QString device = "/definitions/1/devices/0";	// S1 (id 2) before H1
		expect("\"format\": \"A3-landscape\"", "\"format\": 3", "file.invalid", sheet + "/format");
		expect("\"format\": \"A3-landscape\"", "\"format\": \"Letter\"", "file.unsupported", sheet + "/format");
		expect("\"format\": \"A3-landscape\"", "\"format\": \"A5-landscape\"", "file.unsupported", sheet + "/format");
		expect("\"function\": \"A1\"", "\"function\": true", "file.invalid", sheet + "/function");
		expect("\"approved\": \"AK\"", "\"approved\": 1", "file.invalid", sheet + "/fields/approved");
		expect("\"approved\": \"AK\"", "\"\": \"AK\"", "file.invalid", sheet + "/fields/");
		expect("\"function\": \"B7\"", "\"function\": []", "file.invalid", device + "/function");
		expect("\"orderNumber\": \"3SU1100-0AB20-1BA0\"", "\"orderNumber\": 42", "file.invalid", device + "/article/orderNumber");
		expect("\"main\": 3,", "\"main\": -1,", "file.invalid", device + "/article/contacts/main");
		expect("\"main\": 3,", "\"main\": 1.5,", "file.invalid", device + "/article/contacts/main");
		expect("\"main\": 3,", "\"main\": 1000,", "file.invalid", device + "/article/contacts/main");
		expect("\"checkedBy\": \"BK\"", "\"checkedBy\": null", "file.invalid", "/properties/checkedBy");
		expect("\"order\": \"4711\"", "\"order\": 4711", "file.invalid", "/properties/fields/order");
		expect("\"aspects\": \"always\"", "\"aspects\": \"sometimes\"", "file.unsupported", "/settings/tags/aspects");
		expect("\"defaultSheetFormat\": \"A4-portrait\"", "\"defaultSheetFormat\": \"none \"", "file.unsupported", "/settings/defaultSheetFormat");
		expect("\"erc.unconnectedPin\": \"off\"", "\"erc.unconnectedPin\": \"fatal\"", "file.unsupported", "/settings/erc/erc.unconnectedPin");
		expect("\"erc.unconnectedPin\": \"off\"", "\"erc.unconnectedPin\": 0", "file.invalid", "/settings/erc/erc.unconnectedPin");
		TEST_ASSERT_M(problems.empty(), "wrong refusal:" + problems);

		// Whole objects of the wrong type.
		const auto refusedAt = [&](const char* insert, const QString& position) {
			QByteArray json = writeProject(FileTestHelpers::sampleProject());
			json.replace("\"root\":", QByteArray(insert) + ",\n    \"root\":");
			const Diagnostic d = refusal(json);
			return d.code == "file.invalid" && d.arguments.value(0) == position;
		};
		TEST_ASSERT(refusedAt("\"settings\": { \"tags\": true }", "/settings/tags"));
		TEST_ASSERT(refusedAt("\"settings\": { \"erc\": [] }", "/settings/erc"));
		TEST_ASSERT(refusedAt("\"properties\": { \"fields\": \"x\" }", "/properties/fields"));
	}

	// deviceDesignation (D-045 Q1): the aspects shown per mode, inherited from the sheet, and the prefix sign.
	TEST_FUNCTION(designationTable)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		Project project = sampleProject();
		Definition* root = project.definition(kRoot);
		Sheet* control = root->sheet(1);
		control->function = QStringLiteral("A1");
		control->location = QStringLiteral("S2");
		Device* s1 = root->device(2);
		const Id power = 10;	// the sheet "Power" of sampleProject()
		TEST_ASSERT(root->sheet(power) && root->sheet(power)->name == "Power");

		struct Row
		{
			TagAspects aspects;
			bool prefixSign;
			const char* function;
			const char* location;
			Id sheet;
			const char* expected;
		};
		const Row rows[] = {
			{ TagAspects::Auto, true, "", "", 1, "-S1" },			// inherits both: nothing shown
			{ TagAspects::Auto, false, "", "", 1, "S1" },
			{ TagAspects::Auto, true, "A1", "S2", 1, "-S1" },		// equal to the sheet's
			{ TagAspects::Auto, true, "B7", "", 1, "=B7-S1" },
			{ TagAspects::Auto, false, "B7", "S9", 1, "=B7+S9-S1" },	// an aspect brings the sign
			{ TagAspects::Auto, true, "", "S9", 1, "+S9-S1" },
			{ TagAspects::Auto, true, "A1", "S2", power, "=A1+S2-S1" },	// the sheet Power has no aspects
			{ TagAspects::Auto, true, "B7", "", 0, "=B7-S1" },			// no sheet
			{ TagAspects::Always, true, "", "", 1, "=A1+S2-S1" },
			{ TagAspects::Always, false, "B7", "", 1, "=B7+S2-S1" },
			{ TagAspects::Always, true, "", "", power, "-S1" },
			{ TagAspects::Never, true, "B7", "S9", 1, "-S1" },
			{ TagAspects::Never, false, "B7", "S9", 1, "S1" },
		};
		std::string problems;
		for (const Row& row : rows)
		{
			project.settings.tags.aspects = row.aspects;
			project.settings.tags.prefixSign = row.prefixSign;
			s1->function = QString::fromLatin1(row.function);
			s1->location = QString::fromLatin1(row.location);
			const QString got = deviceDesignation(project, kRoot, row.sheet, 2);
			if (got != QLatin1String(row.expected))
				problems += std::string("\n  expected ") + row.expected + ", got " + got.toStdString();
		}
		TEST_ASSERT_M(problems.empty(), "designation:" + problems);

		TEST_ASSERT(deviceDesignation(project, kRoot, 1, 99).isEmpty());
		TEST_ASSERT(deviceDesignation(project, kLamp, 1, 2).isEmpty());
		s1->tag.clear();
		project.settings.tags.aspects = TagAspects::Auto;
		s1->function = QStringLiteral("B7");
		s1->location.clear();
		TEST_COMPARE(deviceDesignation(project, kRoot, 1, 2), QStringLiteral("=B7"));
	}

	TEST_FUNCTION(deviceCommands)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectSessionTestHelpers;
		using namespace FormatVersion2TestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatch } }).ok);
		const QByteArray initial = bytesOf(session);
		auto k1 = [&session]() {
			const Definition* root = session.context().project.definition(session.context().block);
			for (const Device& device : root->devices())
				if (device.tag == "K1")
					return device;
			return Device();
		};
		TEST_ASSERT(k1().id() != 0);

		TEST_ASSERT(session.run(QStringLiteral("device.setArticle"), { { "device", "-k1" }, { "manufacturer", "Siemens" }, { "orderNumber", "3RT2015" }, { "contactsNo", 1 }, { "contactsMain", 3 } }).ok);
		TEST_ASSERT(k1().article.manufacturer == "Siemens" && k1().article.orderNumber == "3RT2015" && k1().article.contacts.no == 1
					&& k1().article.contacts.nc == 0 && k1().article.contacts.main == 3);
		const QByteArray articled = bytesOf(session);
		// Partial: only the given values change.
		TEST_ASSERT(session.run(QStringLiteral("device.setArticle"), { { "device", qulonglong(k1().id()) }, { "description", "Contactor" }, { "contactsNc", 1 } }).ok);
		TEST_ASSERT(k1().article.manufacturer == "Siemens" && k1().article.description == "Contactor" && k1().article.contacts.nc == 1);
		TEST_ASSERT(session.run(QStringLiteral("device.setAspects"), { { "device", "K1" }, { "function", "A2" }, { "location", "S3" } }).ok);
		TEST_ASSERT(k1().function == "A2" && k1().location == "S3");
		TEST_COMPARE(deviceDesignation(session.context().project, session.context().block, session.context().sheet, k1().id()), QStringLiteral("=A2+S3-K1"));
		TEST_ASSERT(session.run(QStringLiteral("device.setAspects"), { { "device", "K1" }, { "location", "" } }).ok);
		TEST_ASSERT(k1().function == "A2" && k1().location.isEmpty());

		// One undo step each; the same values again give no step.
		TEST_ASSERT(session.run(QStringLiteral("device.setAspects"), { { "device", "K1" }, { "function", "A2" } }).ok);
		for (int k = 0; k < 3; ++k)
			TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == articled);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == initial && !session.isEnabled(QStringLiteral("edit.undo")));

		// Refusals change nothing.
		auto refused = [&](const char* command, const QVariantMap& args, const QString& argument) {
			const CommandResult result = session.run(QString::fromLatin1(command), args);
			return !result.ok && CommandTestHelpers::firstCode(result) == "command.badArgument" && result.diagnostics.front().arguments.value(1) == argument;
		};
		TEST_ASSERT(refused("device.setArticle", { { "device", "Z9" }, { "manufacturer", "x" } }, "device"));
		TEST_ASSERT(refused("device.setArticle", { { "device", qulonglong(9999) }, { "manufacturer", "x" } }, "device"));
		TEST_ASSERT(refused("device.setArticle", { { "device", "K1" }, { "manufacturer", "two\nlines" } }, "manufacturer"));
		TEST_ASSERT(refused("device.setArticle", { { "device", "K1" }, { "contactsNo", -1 } }, "contactsNo"));
		TEST_ASSERT(refused("device.setArticle", { { "device", "K1" }, { "contactsNc", 1.5 } }, "contactsNc"));
		TEST_ASSERT(refused("device.setArticle", { { "device", "K1" }, { "contactsMain", 1000 } }, "contactsMain"));
		TEST_ASSERT(refused("device.setAspects", { { "device", "K1" }, { "function", "=A1" } }, "function"));
		TEST_ASSERT(refused("device.setAspects", { { "device", "K1" }, { "location", "S1+S2" } }, "location"));
		TEST_ASSERT(refused("device.setAspects", { { "device", "K1" }, { "function", "A-1" } }, "function"));
		TEST_ASSERT(bytesOf(session) == initial);
		for (const char* id : { "device.setArticle", "device.setAspects" })
		{
			const CommandInfo* info = session.registry().info(QString::fromLatin1(id));
			TEST_ASSERT(info && !info->title.isEmpty() && !info->description.isEmpty() && (info->flags & CommandFlag::ChangesDocument));
		}
	}

	TEST_FUNCTION(projectCommands)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectSessionTestHelpers;
		using namespace FormatVersion2TestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatch } }).ok);
		const QByteArray initial = bytesOf(session);
		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"),
								{ { "company", "ACME" }, { "customer", "Kunde" }, { "drawingNumber", "D-1" }, { "documentRevision", "A" }, { "plant", "P" },
								  { "location", "L" }, { "checkedBy", "BK" },
								  { "fields", QVariantList{ QVariantMap{ { "key", "order" }, { "text", "4711" } } } } })
						.ok);
		const ProjectProperties& properties = session.context().project.properties;
		TEST_ASSERT(properties.company == "ACME" && properties.customer == "Kunde" && properties.drawingNumber == "D-1" && properties.documentRevision == "A"
					&& properties.plant == "P" && properties.location == "L" && properties.checkedBy == "BK");
		TEST_ASSERT(properties.fields == (std::map<QString, QString>{ { "order", "4711" } }));
		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"),
								{ { "tagAspects", "never" }, { "defaultSheetFormat", "A4-landscape" },
								  { "erc", QVariantList{ QVariantMap{ { "code", "erc.danglingWireEnd" }, { "severity", "off" } } } } })
						.ok);
		const ProjectSettings& settings = session.context().project.settings;
		TEST_ASSERT(settings.tags.aspects == TagAspects::Never && settings.defaultSheetFormat == "A4-landscape");
		TEST_ASSERT(settings.erc == (std::map<QString, ErcSeverity>{ { "erc.danglingWireEnd", ErcSeverity::Off } }));

		const QVariantMap info = session.run(QStringLiteral("query.project")).data.toMap();
		const QVariantMap shownProperties = info.value("properties").toMap();
		const QVariantMap shownSettings = info.value("settings").toMap();
		TEST_ASSERT(shownProperties.value("checkedBy") == "BK" && shownProperties.value("fields").toMap().value("order") == "4711");
		TEST_ASSERT(shownSettings.value("tagAspects") == "never" && shownSettings.value("defaultSheetFormat") == "A4-landscape");
		TEST_ASSERT(shownSettings.value("erc").toMap().value("erc.danglingWireEnd") == "off" && info.value("olderFormat").toInt() == 0);

		// Refusals.
		auto refused = [&](const char* command, const QVariantMap& args, const QString& argument) {
			const CommandResult result = session.run(QString::fromLatin1(command), args);
			return !result.ok && CommandTestHelpers::firstCode(result) == "command.badArgument" && result.diagnostics.front().arguments.value(1) == argument;
		};
		const QByteArray set = bytesOf(session);
		TEST_ASSERT(refused("project.setProperties", { { "plant", "a\tb\nc" } }, "plant"));
		TEST_ASSERT(refused("project.setProperties", { { "fields", QVariantList{ QVariantMap{ { "key", "" }, { "text", "x" } } } } }, "fields"));
		TEST_ASSERT(refused("project.setProperties",
							{ { "fields", QVariantList{ QVariantMap{ { "key", "a" }, { "text", "1" } }, QVariantMap{ { "key", "a" }, { "text", "2" } } } } }, "fields"));
		TEST_ASSERT(refused("project.setSettings", { { "tagAspects", "sometimes" } }, "tagAspects"));
		TEST_ASSERT(refused("project.setSettings", { { "defaultSheetFormat", "A5-portrait" } }, "defaultSheetFormat"));
		TEST_ASSERT(refused("project.setSettings", { { "erc", QVariantList{ QVariantMap{ { "code", "erc.x" }, { "severity", "fatal" } } } } }, "erc"));
		TEST_ASSERT(bytesOf(session) == set);

		// Undo: two steps back to the start.
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == initial);
	}

	// I-059 (M6 plan Q15): the format stays at version 2, so a build that does not know a behaviour (0.5.x opening a 0.6.0
	// file with logic parts) is not stopped by the version check; the behaviour is. Simulated here with the 0.6.0 logic
	// example whose behaviours are renamed to ones this build does not know: the file reads (no file error), keeps the
	// unknown keys on write, and compile refuses with compile.unknownBehaviour at every instance of such a part, with no
	// model (the start is refused).
	TEST_FUNCTION(unknownBehaviourRefusesStart)
	{
		TEST_START;
		using namespace CircuitSimulator;

		QFile example(QStringLiteral(":/examples/logic-gates.csim"));
		TEST_ASSERT(example.open(QIODevice::ReadOnly));
		QByteArray bytes = example.readAll();
		TEST_ASSERT(bytes.contains("\"formatVersion\": 2"));
		const QStringList logic{ QStringLiteral("Gate"), QStringLiteral("LogicSwitch"), QStringLiteral("Indicator") };
		for (const QString& behaviour : logic)
		{
			const QByteArray known = "\"behaviour\": \"" + behaviour.toUtf8() + "\"";
			TEST_ASSERT_M(bytes.contains(known), behaviour.toStdString());
			bytes.replace(known, "\"behaviour\": \"Future" + behaviour.toUtf8() + "\"");
		}

		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(bytes, project, error), (error.code + QLatin1Char(' ') + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(writeProject(project).contains("\"behaviour\": \"FutureGate\""));

		// The instances of a part with an unknown behaviour, in every block.
		std::size_t unknown = 0;
		for (const auto& [id, definition] : project.definitions())
			for (const Sheet& sheet : definition.sheets())
				for (const Instance& instance : sheet.instances())
					if (const Definition* part = project.definition(instance.definition))
						unknown += part->kind() == Definition::Kind::Part && part->behaviour.startsWith(QLatin1String("Future")) ? 1 : 0;
		TEST_ASSERT(unknown > 0);

		const CompileResult result = compile(project, project.root);
		TEST_ASSERT(result.model == nullptr);
		std::size_t refused = 0;
		QStringList other;
		for (const Diagnostic& diagnostic : result.diagnostics)
			if (diagnostic.code == QLatin1String("compile.unknownBehaviour"))
			{
				++refused;
				TEST_ASSERT(diagnostic.severity == Diagnostic::Severity::Error && diagnostic.arguments.size() == 1
							&& diagnostic.arguments.front().startsWith(QLatin1String("Future")) && !diagnostic.locations.empty());
			}
			else if (diagnostic.severity == Diagnostic::Severity::Error)
				other.append(diagnostic.code);
		TEST_COMPARE(refused, unknown);
		TEST_ASSERT_M(other.isEmpty(), other.join(' ').toStdString());

		// The session refuses the start the same way.
		ProjectSession session;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath(QStringLiteral("future.csim"));
		QFile file(path);
		TEST_ASSERT(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size());
		file.close();
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		const CommandResult start = session.run(QStringLiteral("sim.start"));
		TEST_ASSERT(!start.ok && !session.context().simulating());
		TEST_ASSERT(std::any_of(start.diagnostics.begin(), start.diagnostics.end(),
								[](const Diagnostic& d) { return d.code == QLatin1String("compile.unknownBehaviour"); }));
		TEST_ASSERT(session.run(QStringLiteral("file.close")).ok);
	}

	// Fragment (T-095): copy carries the device's aspects and article; paste gives the new device the same.
	TEST_FUNCTION(copyPasteKeepsArticle)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectSessionTestHelpers;
		using namespace FormatVersion2TestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatch } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("device.setArticle"), { { "device", "K1" }, { "manufacturer", "Siemens" }, { "contactsNo", 2 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("device.setAspects"), { { "device", "K1" }, { "function", "A2" } }).ok);
		const qulonglong coil = partWithTag(session, QStringLiteral("K1"));
		TEST_ASSERT(coil != 0);

		const Project fragment = makeFragment(session.context().project, session.context().block, { Id(coil) });
		const Definition* carrier = fragment.definition(fragment.root);
		TEST_ASSERT(carrier && carrier->devices().size() == 1);
		const Device& copied = carrier->devices().front();
		TEST_ASSERT(copied.tag == "K1" && copied.function == "A2" && copied.article.manufacturer == "Siemens" && copied.article.contacts.no == 2);

		const CommandResult copy = session.run(QStringLiteral("edit.copy"), { { "elements", QVariantList{ coil } } });
		TEST_ASSERT(copy.ok);
		const CommandResult paste = session.run(QStringLiteral("edit.paste"), { { "at", QVariantList{ 60, 60 } } });
		TEST_ASSERT(paste.ok);
		const Definition* root = session.context().project.definition(session.context().block);
		int withArticle = 0;
		for (const Device& device : root->devices())
			if (device.article.manufacturer == "Siemens" && device.function == "A2" && device.article.contacts.no == 2)
				++withArticle;
		TEST_COMPARE(withArticle, 2);	// K1 and the pasted coil's new device
	}
};

TEST_INSTANTIATE(TST_formatVersion2);
