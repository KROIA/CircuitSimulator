// @file TST_definitionIdentity.h
// @brief Tests of the definition identity (T-069): file.save bumps the revision of a changed definition once per save,
// the golden form of revision, change notes and origin, a sheet of an unknown kind that round-trips and refuses edits,
// and the origin embedDefinition sets.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_file.h"
#include "tests/TST_library.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QTemporaryDir>

namespace DefinitionIdentityTestHelpers
{
	using namespace CircuitSimulator;

	const QUuid kBlockId("00000000-0000-0000-0000-000000000001");
	const QUuid kPartId("00000000-0000-0000-0000-000000000002");
	const QUuid kLibraryId("00000000-0000-0000-0000-0000000000aa");

	inline int revisionOf(const CommandContext& context, const QUuid& definition)
	{
		const Definition* found = context.project.definition(definition);
		return found ? found->revision : -1;
	}

	// file.save with `arguments`; on failure `problem` gets the diagnostics, so a failed save says why.
	inline bool saved(ProjectSession& session, const QVariantMap& arguments, std::string& problem)
	{
		const CommandResult result = session.run(QStringLiteral("file.save"), arguments);
		problem.clear();
		for (const Diagnostic& diagnostic : result.diagnostics)
			problem += "file.save: " + diagnostic.code.toStdString() + " " + diagnostic.arguments.join(' ').toStdString() + "\n";
		return result.ok;
	}

	// The revision of every definition of `context` but `except`.
	inline std::map<QUuid, int> revisionsBut(const CommandContext& context, const QUuid& except)
	{
		std::map<QUuid, int> revisions;
		for (const auto& [id, definition] : context.project.definitions())
			if (id != except)
				revisions[id] = definition.revision;
		return revisions;
	}

	// A block at revision 3 with two change notes and a part embedded from a library (origin with an unknown key).
	inline Project identityProject()
	{
		Project project;
		Definition part(Definition::Kind::Part, kPartId);
		part.name = { { "en", "Lamp" } };
		part.behaviour = QStringLiteral("Lamp");
		part.revision = 2;
		part.origin = DefinitionOrigin{ kLibraryId, QStringLiteral("Electrical basics"), 2, {} };
		part.origin.extra.insert(QStringLiteral("futureKey"), 7);
		project.addDefinition(part);

		Definition block(Definition::Kind::Block, kBlockId);
		block.name = { { "en", "Main" } };
		block.revision = 3;
		block.changeNotes.push_back({ 2, { { "de", "Erste Lampe" }, { "en", "First lamp" } }, {} });
		block.changeNotes.push_back({ 3, { { "en", "Second lamp" } }, {} });
		block.addSheet(QStringLiteral("Main"));
		project.addDefinition(block);
		project.root = block.id();
		return project;
	}

	// The written form of identityProject(). "writtenBy" is replaced by the running version before comparing.
	inline QByteArray identityGolden()
	{
		static const char text[] = R"GOLDEN({
    "definitions": [
        {
            "actions": [
            ],
            "category": "",
            "categoryName": {
            },
            "changeNotes": [
                {
                    "revision": 2,
                    "text": {
                        "de": "Erste Lampe",
                        "en": "First lamp"
                    }
                },
                {
                    "revision": 3,
                    "text": {
                        "en": "Second lamp"
                    }
                }
            ],
            "description": {
            },
            "devices": [
            ],
            "id": "00000000-0000-0000-0000-000000000001",
            "kind": "block",
            "name": {
                "en": "Main"
            },
            "nextId": 2,
            "parameters": [
            ],
            "revision": 3,
            "sheets": [
                {
                    "id": 1,
                    "instances": [
                    ],
                    "name": "Main",
                    "wires": [
                    ]
                }
            ],
            "tagLetter": ""
        },
        {
            "actions": [
            ],
            "behaviour": "Lamp",
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "drives": "",
            "id": "00000000-0000-0000-0000-000000000002",
            "kind": "part",
            "name": {
                "en": "Lamp"
            },
            "nextId": 1,
            "origin": {
                "futureKey": 7,
                "library": "00000000-0000-0000-0000-0000000000aa",
                "name": "Electrical basics",
                "revision": 2
            },
            "parameters": [
            ],
            "pins": [
            ],
            "revision": 2,
            "tagLetter": ""
        }
    ],
    "format": "CircuitSimulator",
    "formatVersion": 2,
    "root": "00000000-0000-0000-0000-000000000001",
    "writtenBy": "0.0.0"
}
)GOLDEN";
		return QByteArray(text);
	}

	// The sample project with a second sheet of the unknown kind "operatorPanel" in its root, in the writer's form.
	inline QByteArray withUnknownSheet(Id& sheetId)
	{
		QJsonObject file = QJsonDocument::fromJson(writeProject(FileTestHelpers::sampleProject())).object();
		QJsonArray definitions = file.value(QStringLiteral("definitions")).toArray();
		const QString root = file.value(QStringLiteral("root")).toString();
		for (qsizetype k = 0; k < definitions.size(); ++k)
		{
			QJsonObject definition = definitions[k].toObject();
			if (definition.value(QStringLiteral("id")).toString() != root)
				continue;
			sheetId = Id(definition.value(QStringLiteral("nextId")).toInteger());
			QJsonArray sheets = definition.value(QStringLiteral("sheets")).toArray();
			sheets.append(QJsonObject{ { "id", qint64(sheetId) },
									   { "kind", "operatorPanel" },
									   { "name", "Panel" },
									   { "widgets", QJsonArray{ QJsonObject{ { "type", "lamp" }, { "x", 3 } } } } });
			definition["sheets"] = sheets;
			definition["nextId"] = qint64(sheetId + 1);
			definitions[k] = definition;
		}
		file["definitions"] = definitions;
		return QJsonDocument(file).toJson(QJsonDocument::Indented);
	}
}

class TST_definitionIdentity : public UnitTest::Test
{
	TEST_CLASS(TST_definitionIdentity)
public:
	TST_definitionIdentity()
		: Test("TST_definitionIdentity")
	{
		ADD_TEST(TST_definitionIdentity::saveTwiceKeepsRevision);
		ADD_TEST(TST_definitionIdentity::editThenSaveBumpsOnce);
		ADD_TEST(TST_definitionIdentity::identityGoldenRoundTrip);
		ADD_TEST(TST_definitionIdentity::unknownSheetKindSurvives);
		ADD_TEST(TST_definitionIdentity::unknownSheetKindRefusesEdits);
		ADD_TEST(TST_definitionIdentity::embedSetsOrigin);
	}

private:
	// Saving an unchanged project twice keeps every revision, and so does an edit that changes nothing.
	TEST_FUNCTION(saveTwiceKeepsRevision)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DefinitionIdentityTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("latch.csim");
		ProjectSession session;
		std::string problem;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kLatchPath } }).ok);
		const QUuid root = session.context().project.root;
		const std::map<QUuid, int> before = revisionsBut(session.context(), QUuid());
		TEST_ASSERT_M(saved(session, { { "path", path } }, problem), problem);
		TEST_ASSERT_M(saved(session, {}, problem), problem);
		TEST_ASSERT(revisionsBut(session.context(), QUuid()) == before);
		TEST_COMPARE(revisionOf(session.context(), root), 1);

		// Renaming a sheet to its own name touches the block but changes nothing: no step, no bump.
		const Definition& block = *session.context().project.definition(root);
		const Id sheet = block.sheets().front().id();
		const quint64 stamp = block.stamp();
		TEST_ASSERT(session.run(QStringLiteral("sheet.rename"), { { "sheet", qulonglong(sheet) }, { "name", block.sheets().front().name } }).ok);
		TEST_COMPARE(session.context().project.definition(root)->stamp(), stamp);
		TEST_ASSERT_M(saved(session, {}, problem), problem);
		TEST_COMPARE(revisionOf(session.context(), root), 1);

		Project reloaded;
		Diagnostic error;
		TEST_ASSERT(loadProject(path, reloaded, error));
		TEST_COMPARE(reloaded.definition(root)->revision, 1);
	}

	// An edit then a save bumps the edited definition by exactly one, however many edits; the others keep theirs. A
	// public-field edit (block rename) counts. Undo after a save is a change too: the revision never goes back.
	TEST_FUNCTION(editThenSaveBumpsOnce)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DefinitionIdentityTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("latch.csim");
		ProjectSession session;
		std::string problem;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kLatchPath } }).ok);
		const QUuid root = session.context().project.root;
		const QString rootText = root.toString(QUuid::WithoutBraces);
		const std::map<QUuid, int> others = revisionsBut(session.context(), root);
		TEST_ASSERT_M(saved(session, { { "path", path } }, problem), problem);

		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 60, 8 }, QVariantList{ 60, 4 } } } }).ok);
		TEST_ASSERT_M(saved(session, {}, problem), problem);
		TEST_COMPARE(revisionOf(session.context(), root), 2);
		TEST_ASSERT_M(saved(session, {}, problem), problem);
		TEST_COMPARE(revisionOf(session.context(), root), 2);

		// Two edits, one of them only a public field: one step.
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 64, 8 }, QVariantList{ 64, 4 } } } }).ok);
		const quint64 stamp = session.context().project.definition(root)->stamp();
		TEST_ASSERT(session.run(QStringLiteral("block.rename"), { { "definition", rootText }, { "name", "Renamed" } }).ok);
		TEST_ASSERT(session.context().project.definition(root)->stamp() != stamp);
		TEST_ASSERT_M(saved(session, {}, problem), problem);
		TEST_COMPARE(revisionOf(session.context(), root), 3);
		TEST_ASSERT(revisionsBut(session.context(), root) == others);

		// Undo both: the content of revision 2 again, but the next save gives 4.
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT_M(saved(session, {}, problem), problem);
		TEST_COMPARE(revisionOf(session.context(), root), 4);

		Project reloaded;
		Diagnostic error;
		TEST_ASSERT(loadProject(path, reloaded, error));
		TEST_COMPARE(reloaded.definition(root)->revision, 4);

		// A failed save keeps the revision.
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(!session.run(QStringLiteral("file.save"), { { "path", dir.filePath("missing/folder/x.csim") } }).ok);
		TEST_COMPARE(revisionOf(session.context(), root), 4);
	}

	// Revision, change notes and origin: the written form is the golden text (notes sorted by revision), and reading
	// it gives the same project and the same bytes again. Files without them write none of the keys.
	TEST_FUNCTION(identityGoldenRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DefinitionIdentityTestHelpers;
		using namespace FileTestHelpers;

		const Project built = identityProject();
		const QByteArray expected = withCurrentVersion(identityGolden());
		const QByteArray written = writeProject(built);
		TEST_ASSERT_M(written == expected, firstDifference(written, expected) + "\n--- written ---\n" + written.toStdString());
		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, read, error), error.code.toStdString() + " " + error.arguments.join(' ').toStdString());
		TEST_ASSERT(read.definition(kBlockId) && *read.definition(kBlockId) == *built.definition(kBlockId));
		TEST_ASSERT(read.definition(kPartId) && *read.definition(kPartId) == *built.definition(kPartId));
		TEST_ASSERT(writeProject(read) == expected);

		// Notes in any order write sorted.
		Project reversed = identityProject();
		std::reverse(reversed.definition(kBlockId)->changeNotes.begin(), reversed.definition(kBlockId)->changeNotes.end());
		TEST_ASSERT(writeProject(reversed) == expected);

		// Defaults write nothing.
		const QByteArray plain = writeProject(sampleProject());
		TEST_ASSERT(!plain.contains("\"revision\"") && !plain.contains("\"changeNotes\"") && !plain.contains("\"origin\""));

		// Revision 0, a note twice for one revision, a bad library id: refused with the position.
		const QString text = QString::fromUtf8(identityGolden());
		Diagnostic zero = refusal(QString(text).replace("\"revision\": 3,\n            \"sheets\"", "\"revision\": 0,\n            \"sheets\"").toUtf8());
		TEST_ASSERT(zero.code == QLatin1String("file.invalid") && !zero.arguments.isEmpty() && zero.arguments[0] == "/definitions/0/revision");
		Diagnostic twice = refusal(QString(text).replace("\"revision\": 3,\n                    \"text\"", "\"revision\": 2,\n                    \"text\"").toUtf8());
		TEST_ASSERT(twice.code == QLatin1String("file.invalid") && !twice.arguments.isEmpty() && twice.arguments[0] == "/definitions/0/changeNotes/1/revision");
		Diagnostic library = refusal(QString(text).replace("0000000000aa", "zz").toUtf8());
		TEST_ASSERT(library.code == QLatin1String("file.invalid") && !library.arguments.isEmpty() && library.arguments[0] == "/definitions/1/origin/library");
	}

	// A sheet of an unknown kind is kept as raw JSON: read, written back byte for byte, without content, and the
	// renderer draws it as an empty sheet.
	TEST_FUNCTION(unknownSheetKindSurvives)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DefinitionIdentityTestHelpers;
		using namespace FileTestHelpers;

		Id sheetId = 0;
		const QByteArray file = withUnknownSheet(sheetId);
		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(file, project, error), error.code.toStdString() + " " + error.arguments.join(' ').toStdString());
		const Definition& root = *project.definition(project.root);
		const Sheet* sheet = root.sheet(sheetId);
		TEST_ASSERT(sheet && sheet->kind == Sheet::Kind::Unknown && sheet->unknownKind() == "operatorPanel" && sheet->name == "Panel");
		TEST_ASSERT(sheet && sheet->instances().empty() && sheet->wires().empty());
		TEST_ASSERT(root.sheets().front().kind == Sheet::Kind::Schematic);
		const QByteArray written = writeProject(project);
		TEST_ASSERT_M(written == file, firstDifference(written, file));
		TEST_ASSERT(!writeProject(sampleProject()).contains("\"kind\": \"schematic\""));

		// The model refuses content on it.
		Definition copy = root;
		TEST_COMPARE(copy.addWire(sheetId, ModelTestHelpers::wireThrough({ QPoint(0, 0), QPoint(0, 4) })), Id(0));
		TEST_COMPARE(copy.addInstance(sheetId, ModelTestHelpers::instanceOf(root.sheets().front().instances().front().definition, 2, 2)), Id(0));

		// Drawn like an empty sheet.
		QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::transparent);
		SheetRenderer renderer(project, root, sheetId, Theme::get(Theme::Kind::Light));
		QPainter painter(&image);
		renderer.paint(painter, QRectF(0, 0, 10, 10));
		painter.end();
		TEST_ASSERT(junctionDots(project, root, sheetId)->empty());
	}

	// Edits on a sheet of an unknown kind are refused with edit.unsupportedSheet (sheet id, kind); deleting it works.
	TEST_FUNCTION(unknownSheetKindRefusesEdits)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace DefinitionIdentityTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("panel.csim");
		Id sheetId = 0;
		const QByteArray file = withUnknownSheet(sheetId);
		{
			QFile out(path);
			TEST_ASSERT(out.open(QIODevice::WriteOnly) && out.write(file) == file.size());
		}
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		const Definition& root = *session.context().project.definition(session.context().project.root);
		const QUuid part = root.sheets().front().instances().front().definition;
		const QByteArray before = writeProject(session.context().project);

		const CommandResult placed = session.run(QStringLiteral("edit.place"),
												 { { "definition", part.toString(QUuid::WithoutBraces) }, { "x", 4 }, { "y", 4 }, { "sheet", qulonglong(sheetId) } });
		TEST_COMPARE(firstCode(placed), QString("edit.unsupportedSheet"));
		TEST_ASSERT(!placed.diagnostics.empty() && placed.diagnostics.front().arguments == QStringList({ QString::number(sheetId), "operatorPanel" }));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.addWire"),
										   { { "points", QVariantList{ QVariantList{ 0, 0 }, QVariantList{ 0, 4 } } }, { "sheet", qulonglong(sheetId) } })),
					 QString("edit.unsupportedSheet"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sheet.rename"), { { "sheet", qulonglong(sheetId) }, { "name", "Other" } })),
					 QString("edit.unsupportedSheet"));
		TEST_ASSERT(writeProject(session.context().project) == before);
		TEST_COMPARE(session.undoStack().count(), 0);

		// Paste into it.
		session.setLocation(session.context().project.root, root.sheets().front().id());
		session.setSelection({ root.sheets().front().instances().front().id() });
		TEST_ASSERT(session.run(QStringLiteral("edit.copy")).ok);
		session.setLocation(session.context().project.root, sheetId);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.paste"))), QString("edit.unsupportedSheet"));
		TEST_ASSERT(writeProject(session.context().project) == before);

		// The whole sheet can go, and comes back unchanged with undo.
		TEST_ASSERT(session.run(QStringLiteral("sheet.delete"), { { "sheet", qulonglong(sheetId) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(writeProject(session.context().project) == before);
	}

	// Placing a library part embeds it with the library's id and title and its revision as origin; a pasted
	// definition gets none; a definition with an origin is never bumped by a save.
	TEST_FUNCTION(embedSetsOrigin)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DefinitionIdentityTestHelpers;

		Project library = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath);
		library.id = kLibraryId;
		library.properties.title = QStringLiteral("Electrical basics");
		const QUuid lamp = LibraryTestHelpers::stableId("lamp");
		TEST_ASSERT(library.definition(lamp) != nullptr);
		library.definition(lamp)->revision = 5;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		std::string problem;
		session.addLibrary(library);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", lamp.toString(QUuid::WithoutBraces) }, { "x", 14 }, { "y", 14 } }).ok);
		const Definition* embedded = session.context().project.definition(lamp);
		TEST_ASSERT(embedded != nullptr);
		TEST_ASSERT(embedded && embedded->origin == (DefinitionOrigin{ kLibraryId, QStringLiteral("Electrical basics"), 5, {} }));
		TEST_ASSERT(embedded && embedded->revision == 5);

		// Direct: an already embedded definition is left as it is.
		{
			Project project;
			Transaction t(project, QStringLiteral("embed"));
			TEST_ASSERT(embedDefinition(t, library, lamp));
			TEST_ASSERT(project.definition(lamp) && project.definition(lamp)->origin.library == kLibraryId);
			project.definition(lamp)->origin = {};
			TEST_ASSERT(embedDefinition(t, library, lamp));
			TEST_ASSERT(project.definition(lamp) && project.definition(lamp)->origin.empty());
		}

		// Saved and reloaded, the origin is kept; a save does not bump a definition with an origin.
		const QString path = dir.filePath("placed.csim");
		TEST_ASSERT_M(saved(session, { { "path", path } }, problem), problem);
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		TEST_ASSERT(session.context().project.definition(lamp) && session.context().project.definition(lamp)->origin.name == "Electrical basics");

		// Copied and pasted into a new project: embedded from the clipboard without an origin.
		const Definition& root = *session.context().project.definition(session.context().project.root);
		session.setSelection({ root.sheets().front().instances().front().id() });
		TEST_ASSERT(session.run(QStringLiteral("edit.copy")).ok);
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		Project clipboard;
		Diagnostic error;
		TEST_ASSERT(readFragment(session.context().clipboard, clipboard, error));
		clipboard.definition(lamp)->origin = {};
		const QString fragment = QString::fromUtf8(writeProject(clipboard));
		TEST_ASSERT(session.run(QStringLiteral("edit.paste"), { { "fragment", fragment }, { "at", QVariantList{ 14, 14 } } }).ok);
		TEST_ASSERT(session.context().project.definition(lamp) && session.context().project.definition(lamp)->origin.empty());
	}
};

TEST_INSTANTIATE(TST_definitionIdentity);
