// @file TST_titleBlockLayouts.h
// @brief Tests of the title block layouts (T-218): the geometry and drawing area of none, compact (with and without the
// header strip) and ISO; the sheet's override; zones and the frame rule follow the drawing area; the compact strip and
// the header strip draw their fields and the logo; the new file keys round-trip, older files read as ISO and write
// without them; project.setProperties and sheet.setFields with undo and refusals; file.new gives compact.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_projectSession.h"
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cmath>

namespace TitleBlockLayoutsTestHelpers
{
	using namespace CircuitSimulator;

	inline bool rectIs(const QRectF& a, double x, double y, double width, double height)
	{
		const auto same = [](double p, double q) { return std::abs(p - q) < 1e-6; };
		return same(a.x(), x) && same(a.y(), y) && same(a.width(), width) && same(a.height(), height);
	}

	// A new project (compact, A3 landscape); false when file.new is refused.
	inline bool newProject(ProjectSession& session)
	{
		session.setThreaded(false);
		return session.run(QStringLiteral("file.new")).ok;
	}

	inline const Definition& rootOf(const ProjectSession& session)
	{
		return *session.context().project.definition(session.context().project.root);
	}

	inline const Sheet& sheetOf(const ProjectSession& session)
	{
		return *rootOf(session).sheet(session.context().sheet);
	}

	inline SheetLayout layoutOf(const ProjectSession& session)
	{
		return sheetLayout(session.context().project, sheetOf(session));
	}

	// The SVG of the current sheet's whole paper in page mode.
	inline QString svgOf(const ProjectSession& session)
	{
		return QString::fromUtf8(renderSheetSvg(session.context().project, rootOf(session), session.context().sheet, layoutOf(session).paper, 4, true));
	}

	// A a4 PNG written to `path`.
	inline bool writePng(const QString& path)
	{
		QImage image(16, 8, QImage::Format_RGB32);
		image.fill(QColor(200, 30, 30));
		return image.save(path, "PNG");
	}
}

class TST_titleBlockLayouts : public UnitTest::Test
{
	TEST_CLASS(TST_titleBlockLayouts)
public:
	TST_titleBlockLayouts()
		: Test("TST_titleBlockLayouts")
	{
		ADD_TEST(TST_titleBlockLayouts::geometryPerLayout);
		ADD_TEST(TST_titleBlockLayouts::sheetOverride);
		ADD_TEST(TST_titleBlockLayouts::zonesAndFrameRule);
		ADD_TEST(TST_titleBlockLayouts::fieldsRendered);
		ADD_TEST(TST_titleBlockLayouts::fileRoundTrip);
		ADD_TEST(TST_titleBlockLayouts::olderFilesStayIso);
		ADD_TEST(TST_titleBlockLayouts::commandsAndUndo);
	}

private:
	// A3 landscape at 2.5 mm (frame 4..164 x 4..114.8): none has no title block, the drawing area is the frame; compact
	// is a strip of 20 mm (8 grid) across the frame's bottom, the drawing area ends above it; the header strip adds
	// 10 mm (4 grid) at the top; ISO is the 180 x 40 mm block in the corner, the drawing area the whole frame. The
	// strips are capped at a third of the frame's height.
	TEST_FUNCTION(geometryPerLayout)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TitleBlockLayoutsTestHelpers;

		const SheetLayout none = sheetLayout("A3-landscape", 2.5, TitleBlockStyle::None);
		TEST_ASSERT(none.hasPaper() && rectIs(none.frame, 4, 4, 160, 110.8));
		TEST_ASSERT(none.titleBlock.isEmpty() && none.headerStrip.isEmpty() && none.drawing == none.frame);
		TEST_ASSERT(drawingArea(none) == none.frame && areaAboveTitleBlock(none) == none.frame);
		TEST_ASSERT(sheetLayout("A3-landscape", 2.5, TitleBlockStyle::None, true).headerStrip.isEmpty());	// compact only

		const SheetLayout compact = sheetLayout("A3-landscape", 2.5, TitleBlockStyle::Compact);
		TEST_ASSERT(rectIs(compact.frame, 4, 4, 160, 110.8));
		TEST_ASSERT(rectIs(compact.titleBlock, 4, 106.8, 160, 8) && compact.headerStrip.isEmpty());
		TEST_ASSERT(rectIs(compact.drawing, 4, 4, 160, 102.8));
		TEST_ASSERT(drawingArea(compact) == compact.drawing && areaAboveTitleBlock(compact) == compact.drawing);

		const SheetLayout header = sheetLayout("A3-landscape", 2.5, TitleBlockStyle::Compact, true);
		TEST_ASSERT(rectIs(header.headerStrip, 4, 4, 160, 4) && rectIs(header.titleBlock, 4, 106.8, 160, 8));
		TEST_ASSERT(rectIs(header.drawing, 4, 8, 160, 98.8));

		const SheetLayout iso = sheetLayout("A3-landscape", 2.5, TitleBlockStyle::Iso, true);
		TEST_ASSERT(rectIs(iso.titleBlock, 92, 98.8, 72, 16) && iso.headerStrip.isEmpty() && iso.drawing == iso.frame);
		TEST_ASSERT(areaAboveTitleBlock(iso).has_value() && std::abs(areaAboveTitleBlock(iso)->bottom() - 98.8) < 1e-6);
		TEST_ASSERT(sheetLayout("A3-landscape", 2.5).style == TitleBlockStyle::Iso);	// the format-only default

		// A4 portrait at 5 mm: frame 2..40 x 2..57.4; the strip is 4 grid high, the header strip 2.
		const SheetLayout a4 = sheetLayout("A4-portrait", 5, TitleBlockStyle::Compact, true);
		TEST_ASSERT(rectIs(a4.frame, 2, 2, 38, 55.4));
		TEST_ASSERT(rectIs(a4.titleBlock, 2, 53.4, 38, 4) && rectIs(a4.headerStrip, 2, 2, 38, 2) && rectIs(a4.drawing, 2, 4, 38, 49.4));

		TEST_ASSERT(!sheetLayout("none", 2.5, TitleBlockStyle::Compact, true).hasPaper());
		TEST_COMPARE(titleBlockStyleName(TitleBlockStyle::Compact), QString("compact"));
		TEST_ASSERT(titleBlockStyleOf("iso") == TitleBlockStyle::Iso && titleBlockStyleOf("none") == TitleBlockStyle::None);
		TEST_ASSERT(!titleBlockStyleOf("project") && !titleBlockStyleOf("ISO") && !titleBlockStyleOf(""));
	}

	// The sheet's own layout wins over the project's; without one the sheet follows the project.
	TEST_FUNCTION(sheetOverride)
	{
		TEST_START;
		using namespace CircuitSimulator;

		Project project;
		Definition root(Definition::Kind::Block);
		const Id first = root.addSheet("Power");
		const Id second = root.addSheet("Control");
		root.sheet(first)->format = "A3-landscape";
		root.sheet(second)->format = "A3-landscape";
		root.sheet(second)->titleBlock = TitleBlockStyle::None;
		project.root = root.id();
		project.addDefinition(root);
		project.properties.titleBlock = TitleBlockStyle::Compact;
		project.properties.headerStrip = true;

		const Definition& block = *project.definition(project.root);
		TEST_ASSERT(titleBlockStyle(project, *block.sheet(first)) == TitleBlockStyle::Compact);
		TEST_ASSERT(titleBlockStyle(project, *block.sheet(second)) == TitleBlockStyle::None);
		TEST_ASSERT(sheetLayout(project, project.root, first).style == TitleBlockStyle::Compact);
		TEST_ASSERT(!sheetLayout(project, project.root, first).headerStrip.isEmpty());
		const SheetLayout overridden = sheetLayout(project, project.root, second);
		TEST_ASSERT(overridden.titleBlock.isEmpty() && overridden.headerStrip.isEmpty() && overridden.drawing == overridden.frame);
		TEST_ASSERT(drawingArea(project, project.root, first) == sheetLayout(project, project.root, first).drawing);
		TEST_ASSERT(drawingArea(project, project.root, second) == overridden.frame);
	}

	// Zones divide the drawing area: in compact the rows end at the strip, a point in the strip is not inside. The frame
	// rule refuses a part in the strip (allowed with ISO, where the drawing area is the whole frame) and one in the
	// header strip.
	TEST_FUNCTION(zonesAndFrameRule)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TitleBlockLayoutsTestHelpers;

		const SheetLayout compact = sheetLayout("A3-landscape", 2.5, TitleBlockStyle::Compact);
		TEST_ASSERT(zoneOf(compact, QPointF(20, 50)).inside);
		TEST_COMPARE(zoneOf(compact, QPointF(20, 106.7)).row, 5);
		TEST_ASSERT(!zoneOf(compact, QPointF(20, 110)).inside);
		TEST_ASSERT(std::abs(zoneRect(compact, 1, 5).bottom() - 106.8) < 1e-6);
		TEST_ASSERT(zoneOf(sheetLayout("A3-landscape", 2.5, TitleBlockStyle::Iso), QPointF(20, 110)).inside);

		// The latch example (it has the Lamp; its content lies at x <= 30) on A3 landscape with the compact layout.
		ProjectSession session;
		session.setThreaded(false);
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "A3-landscape" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "titleBlock", "compact" } }).ok);
		TEST_ASSERT(layoutOf(session).style == TitleBlockStyle::Compact);
		const auto place = [&](int x, int y) {
			return session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", x }, { "y", y } });
		};
		const CommandResult inStrip = place(80, 108);	// pins at y = 106 and 110: X2 in the strip
		TEST_ASSERT(!inStrip.ok);
		TEST_COMPARE(CommandTestHelpers::firstCode(inStrip), QString("edit.outsideFrame"));
		TEST_ASSERT(place(80, 104).ok);	// X2 at y = 106, above the strip

		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "headerStrip", true } }).ok);
		TEST_COMPARE(CommandTestHelpers::firstCode(place(60, 8)), QString("edit.outsideFrame"));	// X1 at y = 6, in the header
		TEST_ASSERT(place(60, 10).ok);

		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "titleBlock", "iso" } }).ok);
		TEST_ASSERT(place(40, 112).ok);	// ISO: the frame is the drawing area (left of the ISO block)
	}

	// The compact strip draws the company, address, title, revision rows, plant / plant section / project, drawing
	// number, circuit and the sheet name; the header strip the topic, the subject and the logo; ISO none of the compact
	// fields; none no title texts, but the frame.
	TEST_FUNCTION(fieldsRendered)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TitleBlockLayoutsTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString png = dir.filePath(QStringLiteral("logo.png"));
		TEST_ASSERT(writePng(png));

		ProjectSession session;
		TEST_ASSERT(newProject(session));
		const QVariantList revisions = { QVariantMap{ { "index", "A" }, { "date", "2026-11-01" }, { "name", "AK" } },
										 QVariantMap{ { "index", "B" }, { "date", "2026-11-20" }, { "name", "BK" } } };
		const CommandResult set = session.run(QStringLiteral("project.setProperties"),
											  { { "company", "ACME Ltd" }, { "address", "Main street 1" }, { "title", "Pump station" },
												{ "plant", "Hall 3" }, { "plantSection", "Pumps" }, { "project", "P-7" }, { "drawingNumber", "D-0815" },
												{ "topic", "Power supply" }, { "subject", "Wiring" }, { "revisions", revisions } });
		TEST_ASSERT_M(set.ok, CommandTestHelpers::firstCode(set).toStdString());
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFields"), { { "sheet", qulonglong(session.context().sheet) }, { "circuit", "0 - 9" } }).ok);

		const QString compact = svgOf(session);
		for (const char* text : { "ACME Ltd", "Main street 1", "Pump station", "Hall 3", "Pumps", "P-7", "D-0815", "0 - 9", "2026-11-01", "BK" })
			TEST_ASSERT_M(compact.contains(QLatin1String(text)), text);
		TEST_ASSERT(!compact.contains(QLatin1String("Power supply")) && !compact.contains(QLatin1String("<image")));

		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "headerStrip", true }, { "logo", png } }).ok);
		TEST_ASSERT(!session.context().project.properties.logo.data.isEmpty());
		const QString header = svgOf(session);
		TEST_ASSERT(header.contains(QLatin1String("Power supply")) && header.contains(QLatin1String("Wiring")));
		TEST_ASSERT(header.contains(QLatin1String("<image")));

		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "titleBlock", "iso" } }).ok);
		const QString iso = svgOf(session);
		TEST_ASSERT(iso.contains(QLatin1String("Pump station")) && iso.contains(QLatin1String("D-0815")));
		TEST_ASSERT(!iso.contains(QLatin1String("Main street 1")) && !iso.contains(QLatin1String("Power supply")) && !iso.contains(QLatin1String("<image")));

		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "titleBlock", "none" } }).ok);
		const QString none = svgOf(session);
		TEST_ASSERT(!none.contains(QLatin1String("Pump station")) && !none.contains(QLatin1String("D-0815")));
		TEST_ASSERT(none.size() < iso.size());
	}

	// Every new key is written when set and reads back the same; load -> save is byte-identical.
	TEST_FUNCTION(fileRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TitleBlockLayoutsTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString png = dir.filePath(QStringLiteral("logo.png"));
		TEST_ASSERT(writePng(png));
		ProjectSession session;
		TEST_ASSERT(newProject(session));
		const QVariantList revisions = { QVariantMap{ { "index", "A" }, { "date", "2026-11-01" }, { "name", "AK" } }, QVariantMap{ { "date", "2026-11-20" } } };
		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"),
								{ { "headerStrip", true }, { "address", "Main street 1" }, { "plantSection", "Pumps" }, { "project", "P-7" },
								  { "topic", "Power" }, { "subject", "Wiring" }, { "revisions", revisions }, { "logo", png } })
						.ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFields"),
								{ { "sheet", qulonglong(session.context().sheet) }, { "circuit", "0 - 9" }, { "titleBlock", "none" } })
						.ok);

		const QByteArray written = ProjectSessionTestHelpers::bytesOf(session);
		const QJsonObject top = QJsonDocument::fromJson(written).object();
		const QJsonObject properties = top.value("properties").toObject();
		TEST_COMPARE(properties.value("titleBlock").toString(), QString("compact"));
		TEST_ASSERT(properties.value("headerStrip").toBool());
		TEST_COMPARE(properties.value("address").toString(), QString("Main street 1"));
		TEST_COMPARE(properties.value("revisions").toArray().size(), qsizetype(2));	// the empty third row is not written
		TEST_ASSERT(properties.value("revisions").toArray().at(1).toObject() == QJsonObject({ { "date", "2026-11-20" } }));
		TEST_ASSERT(properties.value("logo").toObject().value("type").toString().contains(QLatin1String("png")));
		TEST_ASSERT(written.contains("\"circuit\": \"0 - 9\"") && written.contains("\"titleBlock\": \"none\""));

		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, read, error), (error.code + " " + error.arguments.join(' ')).toStdString());
		const ProjectProperties& expected = session.context().project.properties;
		TEST_ASSERT(read.properties.titleBlock == TitleBlockStyle::Compact && read.properties.headerStrip);
		TEST_ASSERT(read.properties.address == expected.address && read.properties.plantSection == expected.plantSection);
		TEST_ASSERT(read.properties.project == expected.project && read.properties.topic == expected.topic && read.properties.subject == expected.subject);
		TEST_ASSERT(read.properties.revisions == expected.revisions && read.properties.revisions[1].date == QStringLiteral("2026-11-20"));
		TEST_ASSERT(read.properties.logo.data == expected.logo.data && read.properties.logo.type == expected.logo.type);
		const Sheet& sheet = *read.definition(read.root)->sheet(session.context().sheet);
		TEST_ASSERT(sheet.titleBlock == TitleBlockStyle::None && sheet.circuit == QStringLiteral("0 - 9"));
		TEST_ASSERT(writeProject(read) == written);

		// Refused: an unknown layout name, more than three revision rows.
		QByteArray unknown = written;
		unknown.replace("\"titleBlock\": \"compact\"", "\"titleBlock\": \"fancy\"");
		Project refused;
		TEST_ASSERT(!readProject(unknown, refused, error));
		TEST_COMPARE(error.code, QString("file.unsupported"));
		QByteArray rows = written;
		rows.replace("\"revisions\": [", "\"revisions\": [ {}, {},");
		TEST_ASSERT(!readProject(rows, refused, error));
		TEST_COMPARE(error.code, QString("file.invalid"));
	}

	// A file without the keys (every file before T-218) reads as ISO with no sheet override and writes without them,
	// byte for byte; the default properties write nothing new. The star-delta documentation example without its
	// titleBlock key (T-236 gave every example the compact layout) stands for such a file.
	TEST_FUNCTION(olderFilesStayIso)
	{
		TEST_START;
		using namespace CircuitSimulator;

		QFile file(QStringLiteral(":/examples/stardelta-doc.csim"));
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		QJsonObject document = QJsonDocument::fromJson(file.readAll()).object();
		QJsonObject documentProperties = document.value(QStringLiteral("properties")).toObject();
		TEST_COMPARE(documentProperties.value(QStringLiteral("titleBlock")).toString(), QString("compact"));
		documentProperties.remove(QStringLiteral("titleBlock"));
		document.insert(QStringLiteral("properties"), documentProperties);
		const QByteArray original = QJsonDocument(document).toJson();
		TEST_ASSERT(!original.contains("\"titleBlock\"") && !original.contains("\"headerStrip\""));
		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(original, project, error), (error.code + " " + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(project.properties.titleBlock == TitleBlockStyle::Iso && !project.properties.headerStrip);
		TEST_ASSERT(project.properties.logo.data.isEmpty() && project.properties.revisions[0].empty());
		for (const Sheet& sheet : project.definition(project.root)->sheets())
			TEST_ASSERT(!sheet.titleBlock && sheet.circuit.isEmpty());
		const QByteArray saved = writeProject(project);
		for (const char* key : { "\"titleBlock\"", "\"headerStrip\"", "\"revisions\"", "\"logo\"", "\"circuit\"", "\"plantSection\"", "\"topic\"" })
			TEST_ASSERT_M(!saved.contains(key), key);
		Project again;
		TEST_ASSERT(readProject(saved, again, error));
		TEST_ASSERT(writeProject(again) == saved);
	}

	// file.new gives compact; project.setProperties and sheet.setFields change the layouts, one undo step each, undo
	// restores the bytes; bad values are refused and change nothing; query.sheets reports the sheet's layout.
	TEST_FUNCTION(commandsAndUndo)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TitleBlockLayoutsTestHelpers;
		using ProjectSessionTestHelpers::bytesOf;
		using CommandTestHelpers::firstCode;

		ProjectSession session;
		TEST_ASSERT(newProject(session));
		TEST_ASSERT(session.context().project.properties.titleBlock == TitleBlockStyle::Compact);
		const QByteArray initial = bytesOf(session);
		const int steps = session.undoStack().count();
		const qulonglong sheet = qulonglong(session.context().sheet);

		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "titleBlock", "iso" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFields"), { { "sheet", sheet }, { "titleBlock", "compact" }, { "circuit", "1 - 4" } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		TEST_ASSERT(layoutOf(session).style == TitleBlockStyle::Compact);
		const QVariantMap shown = session.run(QStringLiteral("query.sheets")).data.toList().front().toMap();
		TEST_COMPARE(shown.value("titleBlock").toString(), QString("compact"));
		TEST_COMPARE(shown.value("circuit").toString(), QString("1 - 4"));

		TEST_ASSERT(session.run(QStringLiteral("sheet.setFields"), { { "sheet", sheet }, { "titleBlock", "project" } }).ok);
		TEST_ASSERT(!sheetOf(session).titleBlock.has_value() && layoutOf(session).style == TitleBlockStyle::Iso);
		TEST_COMPARE(session.run(QStringLiteral("query.sheets")).data.toList().front().toMap().value("titleBlock").toString(), QString("project"));

		const QByteArray before = bytesOf(session);
		const int now = session.undoStack().count();
		TEST_COMPARE(firstCode(session.run(QStringLiteral("project.setProperties"), { { "titleBlock", "fancy" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sheet.setFields"), { { "sheet", sheet }, { "titleBlock", "fancy" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sheet.setFields"), { { "sheet", sheet }, { "circuit", "two\nlines" } })), QString("command.badArgument"));
		const QVariantList four = { QVariantMap{ { "index", "A" } }, QVariantMap{ { "index", "B" } }, QVariantMap{ { "index", "C" } }, QVariantMap{ { "index", "D" } } };
		TEST_COMPARE(firstCode(session.run(QStringLiteral("project.setProperties"), { { "revisions", four } })), QString("command.badArgument"));
		TEST_ASSERT(!session.run(QStringLiteral("project.setProperties"), { { "logo", QStringLiteral("C:/no/such/logo.png") } }).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_COMPARE(session.undoStack().count(), now);

		for (int k = 0; k < 3; ++k)
			TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == initial);
	}
};

TEST_INSTANTIATE(TST_titleBlockLayouts);
