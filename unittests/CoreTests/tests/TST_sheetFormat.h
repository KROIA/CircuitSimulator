// @file TST_sheetFormat.h
// @brief Tests of sheet formats (T-100, D-045 Q2/Q3, D-046): paper sizes in grid units, frame and title block, zones
// and reference texts (also on `none` sheets), title-block fields of sheet 2 of 3, sheet.setFormat and sheet.setFields
// with undo and refusals, and the default format of a new sheet and block.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_projectSession.h"
#include <cmath>

namespace SheetFormatTestHelpers
{
	inline bool approx(double a, double b)
	{
		return std::abs(a - b) < 1e-6;
	}

	inline bool approx(const QRectF& a, double x, double y, double width, double height)
	{
		return approx(a.x(), x) && approx(a.y(), y) && approx(a.width(), width) && approx(a.height(), height);
	}

	inline CircuitSimulator::Zone zone(int column, int row, bool inside = true)
	{
		CircuitSimulator::Zone result;
		result.column = column;
		result.row = row;
		result.inside = inside;
		return result;
	}
}

class TST_sheetFormat : public UnitTest::Test
{
	TEST_CLASS(TST_sheetFormat)
public:
	TST_sheetFormat()
		: Test("TST_sheetFormat")
	{
		ADD_TEST(TST_sheetFormat::paperAndLayout);
		ADD_TEST(TST_sheetFormat::zones);
		ADD_TEST(TST_sheetFormat::titleBlockFieldsOfSheet2Of3);
		ADD_TEST(TST_sheetFormat::sheetCommands);
		ADD_TEST(TST_sheetFormat::defaultFormatOfNewSheets);
	}

private:
	TEST_FUNCTION(paperAndLayout)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SheetFormatTestHelpers;

		TEST_ASSERT(paperSizeMm("A3-landscape") == QSizeF(420, 297));
		TEST_ASSERT(paperSizeMm("A3-portrait") == QSizeF(297, 420));
		TEST_ASSERT(paperSizeMm("A0-portrait") == QSizeF(841, 1189));
		TEST_ASSERT(paperSizeMm("A4-landscape") == QSizeF(297, 210));
		TEST_ASSERT(!paperSizeMm("none") && !paperSizeMm("A5-portrait") && !paperSizeMm("A3"));

		// A3 landscape at 2.5 mm: 168 x 118.8 grid; frame 10 mm on every side (T-218: the left side was 20 mm, x 8);
		// title block 180 x 40 mm. The ISO block sits in the frame's corner, so the drawing area is the whole frame.
		const SheetLayout a3 = sheetLayout("A3-landscape", 2.5);
		TEST_ASSERT(a3.hasPaper());
		TEST_ASSERT(approx(a3.paper, 0, 0, 168, 118.8));
		TEST_ASSERT(approx(a3.frame, 4, 4, 160, 110.8));
		TEST_ASSERT(a3.drawing == a3.frame && a3.headerStrip.isEmpty());
		TEST_ASSERT(approx(a3.titleBlock, 164 - 72, 114.8 - 16, 72, 16));

		// Another grid pitch scales everything; A4 portrait's frame (190 mm) holds the 180 mm title block.
		const SheetLayout a4 = sheetLayout("A4-portrait", 5);
		TEST_ASSERT(approx(a4.paper, 0, 0, 42, 59.4));
		TEST_ASSERT(approx(a4.frame, 2, 2, 38, 55.4));
		TEST_ASSERT(approx(a4.titleBlock, 4, 57.4 - 8, 36, 8));

		// None and bad input: no paper.
		TEST_ASSERT(!sheetLayout("none", 2.5).hasPaper() && sheetLayout("none", 2.5).frame.isEmpty());
		TEST_ASSERT(!sheetLayout("A3-landscape", 0).hasPaper());
		TEST_ASSERT(!sheetLayout("B4-portrait", 2.5).hasPaper());

		// From the project: the sheet's format and the project's grid pitch.
		Project project;
		Definition root(Definition::Kind::Block);
		const Id sheet = root.addSheet("Main");
		root.sheet(sheet)->format = "A2-landscape";
		project.root = root.id();
		project.addDefinition(root);
		project.settings.gridMm = 2;
		TEST_ASSERT(approx(sheetLayout(project, project.root, sheet).paper, 0, 0, 297, 210));
		TEST_ASSERT(!sheetLayout(project, project.root, 999).hasPaper());
	}

	TEST_FUNCTION(zones)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SheetFormatTestHelpers;

		// A3 landscape: frame 4..164 x 4..114.8 (T-218: left at 4, was 8), columns 16 wide, rows 110.8 / 6 high.
		const SheetLayout a3 = sheetLayout("A3-landscape", 2.5);
		TEST_ASSERT(zoneOf(a3, QPointF(4, 4)) == zone(1, 0));
		TEST_ASSERT(zoneOf(a3, QPointF(4 + 3 * 16 + 1, 42)) == zone(4, 2));
		TEST_ASSERT(zoneOf(a3, QPointF(164, 114.8)) == zone(10, 5));		// the far corner is the last zone
		TEST_ASSERT(zoneOf(a3, QPointF(0, 0)) == zone(1, 0, false));		// outside: nearest zone
		TEST_ASSERT(zoneOf(a3, QPointF(200, 200)) == zone(10, 5, false));
		TEST_COMPARE(zoneOf(a3, QPointF(60, 100)).rowLetter(), QChar('F'));
		for (int column = 1; column <= kZoneColumns; ++column)
			for (int row = 0; row < kZoneRows; ++row)
				TEST_ASSERT(zoneOf(a3, zoneRect(a3, column, row).center()) == zone(column, row));
		TEST_ASSERT(approx(zoneRect(a3, 10, 5).bottomRight().x(), 164) && approx(zoneRect(a3, 10, 5).bottom(), 114.8));

		// Reference text: sheet.column, no row letter (Q2).
		TEST_COMPARE(referenceText(2, zone(4, 3)), QString("2.4"));
		TEST_COMPARE(referenceText(12, zone(10, 0)), QString("12.10"));

		// None: kNoneZoneSize squares from (0, 0), columns unbounded to the right, rows clamped to A..F.
		const SheetLayout none = sheetLayout("none", 2.5);
		TEST_ASSERT(zoneOf(none, QPointF(0, 0)) == zone(1, 0));
		TEST_ASSERT(zoneOf(none, QPointF(33, 20)) == zone(3, 1));
		TEST_ASSERT(zoneOf(none, QPointF(-5, -5)) == zone(1, 0));
		TEST_ASSERT(zoneOf(none, QPointF(500, 500)) == zone(32, 5));
		TEST_ASSERT(zoneRect(none, 3, 1) == QRectF(32, 16, 16, 16));
		TEST_COMPARE(referenceText(1, zoneOf(none, QPointF(33, 20))), QString("1.3"));
	}

	TEST_FUNCTION(titleBlockFieldsOfSheet2Of3)
	{
		TEST_START;
		using namespace CircuitSimulator;

		Project project;
		Definition root(Definition::Kind::Block);
		root.name = { { "en", "Pump station" }, { "de", "Pumpstation" } };
		root.addSheet("Power");
		const Id control = root.addSheet("Control");
		root.addSheet("Lamps");
		Sheet* sheet = root.sheet(control);
		sheet->function = "A1";
		sheet->location = "S2";
		sheet->fields = { { "approved", "AK" }, { "order", "sheet order" } };
		sheet->circuit = "0 - 9";
		project.root = root.id();
		project.addDefinition(root);
		ProjectProperties& properties = project.properties;
		properties.title = "Star-delta";
		properties.author = "AK";
		properties.company = "ACME";
		properties.customer = "Customer";
		properties.drawingNumber = "D-0815";
		properties.documentRevision = "B";
		properties.plant = "Hall 3";
		properties.location = "Bern";
		properties.checkedBy = "BK";
		properties.fields = { { "order", "4711" }, { "project", "Pump" } };
		properties.modified = QDateTime::fromString(QStringLiteral("2026-11-14T12:00:00Z"), Qt::ISODate);
		// T-218: the compact layout's fields; the custom field "project" stays apart from the property.
		properties.address = "Main street 1";
		properties.plantSection = "Pumps";
		properties.project = "P-7";
		properties.topic = "Power";
		properties.subject = "Drawing";
		properties.revisions[0] = { "A", "2026-11-01", "AK" };

		std::map<QString, QString> fields = titleBlockFields(project, project.root, control);
		const std::map<QString, QString> expected = {
			{ "title", "Star-delta" }, { "author", "AK" }, { "company", "ACME" }, { "customer", "Customer" },
			{ "drawingNumber", "D-0815" }, { "documentRevision", "B" }, { "plant", "Hall 3" }, { "location", "Bern" },
			{ "checkedBy", "BK" }, { "date", properties.modified.toLocalTime().date().toString(Qt::ISODate) },
			{ "definition", "Pump station" }, { "sheetName", "Control" }, { "sheetNumber", "2" }, { "sheetCount", "3" },
			{ "sheet", "2 / 3" }, { "sheetFunction", "A1" }, { "sheetLocation", "S2" },
			{ "field.approved", "AK" }, { "field.order", "sheet order" }, { "field.project", "Pump" },
			{ "address", "Main street 1" }, { "plantSection", "Pumps" }, { "project", "P-7" }, { "topic", "Power" }, { "subject", "Drawing" },
			{ "revision1.index", "A" }, { "revision1.date", "2026-11-01" }, { "revision1.name", "AK" },
			{ "revision2.index", "" }, { "revision2.date", "" }, { "revision2.name", "" },
			{ "revision3.index", "" }, { "revision3.date", "" }, { "revision3.name", "" }, { "circuit", "0 - 9" } };
		TEST_ASSERT(fields == expected);
		TEST_COMPARE(fields.at("date"), QString("2026-11-14"));	// noon UTC is that day in every time zone within 11 h
		TEST_COMPARE(titleBlockFields(project, project.root, control, "de").at("definition"), QString("Pumpstation"));
		TEST_COMPARE(sheetNumberOf(*project.definition(project.root), control), 2);
		TEST_COMPARE(sheetNumberOf(*project.definition(project.root), 999), 0);

		// Never saved: empty date; every key is still there. Unknown sheet or block: nothing.
		project.properties = ProjectProperties();
		fields = titleBlockFields(project, project.root, control);
		TEST_ASSERT(fields.at("date").isEmpty() && fields.at("title").isEmpty() && fields.at("sheet") == "2 / 3");
		TEST_COMPARE(fields.size(), std::size_t(34));	// T-218: 19 + address, plantSection, project, topic, subject, 9 revision cells, circuit
		TEST_ASSERT(titleBlockFields(project, project.root, 999).empty());
		TEST_ASSERT(titleBlockFields(project, QUuid::createUuid(), control).empty());
	}

	TEST_FUNCTION(sheetCommands)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const Id mainSheet = session.context().sheet;
		const QByteArray initial = bytesOf(session);
		auto sheet = [&session, mainSheet]() { return *session.context().project.definition(session.context().block)->sheet(mainSheet); };
		TEST_COMPARE(sheet().format, QString("A3-landscape"));	// D-046: file.new takes settings.defaultSheetFormat

		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(mainSheet) }, { "format", "A4-portrait" } }).ok);
		TEST_COMPARE(sheet().format, QString("A4-portrait"));
		const QByteArray formatted = bytesOf(session);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFields"),
								{ { "sheet", qulonglong(mainSheet) }, { "function", "A1" }, { "location", "S2" },
								  { "fields", QVariantList{ QVariantMap{ { "key", "approved" }, { "text", "AK" } } } } })
						.ok);
		TEST_ASSERT(sheet().function == "A1" && sheet().location == "S2" && sheet().fields == (std::map<QString, QString>{ { "approved", "AK" } }));
		// Partial: only the given values change; fields replace all.
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFields"), { { "sheet", qulonglong(mainSheet) }, { "location", "" }, { "fields", QVariantList() } }).ok);
		TEST_ASSERT(sheet().function == "A1" && sheet().location.isEmpty() && sheet().fields.empty());
		TEST_COMPARE(session.undoStack().count(), 3);

		// The same value again gives no step; one undo step each.
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(mainSheet) }, { "format", "A4-portrait" } }).ok);
		TEST_COMPARE(session.undoStack().count(), 3);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == formatted);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == initial && !session.isEnabled(QStringLiteral("edit.undo")));

		// Refusals change nothing.
		auto refused = [&](const char* command, const QVariantMap& args, const QString& argument) {
			const CommandResult result = session.run(QString::fromLatin1(command), args);
			return !result.ok && CommandTestHelpers::firstCode(result) == "command.badArgument" && result.diagnostics.front().arguments.value(1) == argument;
		};
		TEST_ASSERT(refused("sheet.setFormat", { { "sheet", qulonglong(mainSheet) }, { "format", "A5-portrait" } }, "format"));
		TEST_ASSERT(refused("sheet.setFormat", { { "sheet", qulonglong(mainSheet) }, { "format", "a3-landscape" } }, "format"));
		TEST_ASSERT(refused("sheet.setFields", { { "sheet", qulonglong(mainSheet) }, { "function", "=A1" } }, "function"));
		TEST_ASSERT(refused("sheet.setFields", { { "sheet", qulonglong(mainSheet) }, { "location", "S1-2" } }, "location"));
		TEST_ASSERT(refused("sheet.setFields", { { "sheet", qulonglong(mainSheet) }, { "fields", QVariantList{ QVariantMap{ { "key", "" }, { "text", "x" } } } } }, "fields"));
		TEST_ASSERT(refused("sheet.setFields", { { "sheet", qulonglong(mainSheet) }, { "fields", QVariantList{ QVariantMap{ { "key", "a" }, { "text", "two\nlines" } } } } }, "fields"));
		TEST_ASSERT(refused("sheet.setFields", { { "sheet", qulonglong(mainSheet) },
												 { "fields", QVariantList{ QVariantMap{ { "key", "a" }, { "text", "1" } }, QVariantMap{ { "key", "a" }, { "text", "2" } } } } },
							"fields"));
		const CommandResult unknown = session.run(QStringLiteral("sheet.setFormat"), { { "sheet", 999 }, { "format", "A3-landscape" } });
		TEST_ASSERT(!unknown.ok && CommandTestHelpers::firstCode(unknown) == "edit.unknownElement" && unknown.diagnostics.front().arguments == QStringList{ "999" });
		TEST_ASSERT(bytesOf(session) == initial);
		for (const char* id : { "sheet.setFormat", "sheet.setFields" })
		{
			const CommandInfo* info = session.registry().info(QString::fromLatin1(id));
			TEST_ASSERT(info && !info->title.isEmpty() && !info->description.isEmpty() && (info->flags & CommandFlag::ChangesDocument));
		}
	}

	TEST_FUNCTION(defaultFormatOfNewSheets)
	{
		TEST_START;
		using namespace CircuitSimulator;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		auto formatOf = [&session](const QUuid& block, Id sheet) { return session.context().project.definition(block)->sheet(sheet)->format; };
		const QUuid root = session.context().block;

		const CommandResult added = session.run(QStringLiteral("sheet.add"));
		TEST_ASSERT(added.ok);
		TEST_COMPARE(formatOf(root, Id(added.data.toULongLong())), QString("A3-landscape"));

		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"), { { "defaultSheetFormat", "A4-portrait" } }).ok);
		const CommandResult second = session.run(QStringLiteral("sheet.add"));
		TEST_COMPARE(formatOf(root, Id(second.data.toULongLong())), QString("A4-portrait"));
		const CommandResult block = session.run(QStringLiteral("block.new"), { { "name", "Motor" } });
		TEST_ASSERT(block.ok);
		const Definition* created = session.context().project.definition(QUuid::fromString(block.data.toString()));
		TEST_ASSERT(created && created->sheets().size() == 1);
		TEST_COMPARE(created->sheets().front().format, QString("A4-portrait"));

		// Default none: a new sheet without paper; existing sheets keep their format.
		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"), { { "defaultSheetFormat", "none" } }).ok);
		const CommandResult plain = session.run(QStringLiteral("sheet.add"));
		TEST_COMPARE(formatOf(root, Id(plain.data.toULongLong())), QString("none"));
		TEST_COMPARE(formatOf(root, Id(added.data.toULongLong())), QString("A3-landscape"));
	}
};

TEST_INSTANTIATE(TST_sheetFormat);
