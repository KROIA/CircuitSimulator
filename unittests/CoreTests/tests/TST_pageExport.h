// @file TST_pageExport.h
// @brief Tests of the page export (T-110, A15, D-045 Q4/Q5): the document's pages (root, then the placed blocks in
// Project panel order, locked blocks left out), the PDF page count and MediaBoxes (A3 landscape, mixed sizes), vector
// output (no image XObject), the SVG title and size, the A3 PNG at 150 dpi, a `none` sheet fitted onto A3 landscape,
// one file per page for SVG and PNG, refused arguments, the CLI --export-pdf/-svg/-png run, and the write retry while
// the old file is held (I-015).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_pageRender.h"
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>

namespace PageExportTestHelpers
{
	using namespace CircuitSimulator;

	const QString kNested = QStringLiteral(":/examples/nested.csim");
	const QString kStarDelta = QStringLiteral(":/examples/stardelta.csim");

	inline QByteArray contentOf(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	// The page objects of a PDF ("/Type /Page", not "/Pages").
	inline int pdfPageCount(const QByteArray& pdf)
	{
		static const QRegularExpression page(QStringLiteral("/Type\\s*/Page(?![a-zA-Z])"));
		return int(QString::fromLatin1(pdf).count(page));
	}

	// The MediaBox sizes of a PDF's pages in points, in file order.
	inline std::vector<QSizeF> pdfMediaBoxes(const QByteArray& pdf)
	{
		static const QRegularExpression box(QStringLiteral("/MediaBox\\s*\\[\\s*0\\s+0\\s+([0-9.]+)\\s+([0-9.]+)\\s*\\]"));
		std::vector<QSizeF> sizes;
		for (QRegularExpressionMatchIterator it = box.globalMatch(QString::fromLatin1(pdf)); it.hasNext();)
		{
			const QRegularExpressionMatch match = it.next();
			sizes.emplace_back(match.captured(1).toDouble(), match.captured(2).toDouble());
		}
		return sizes;
	}

	// Within half a point: QPdfWriter writes the MediaBox in whole points (QPageLayout::fullRectPoints()).
	inline bool sameSize(const QSizeF& points, double width, double height)
	{
		return std::abs(points.width() - width) <= 0.5 && std::abs(points.height() - height) <= 0.5;
	}

	inline bool hasRasterImage(const QByteArray& pdf)
	{
		return QString::fromLatin1(pdf).contains(QRegularExpression(QStringLiteral("/Subtype\\s*/Image")));
	}

	// A command context on the page-render fixture (sheet 2 "Control" is A3 landscape), showing `sheet`.
	struct Context
	{
		CommandRegistry registry;
		CommandContext context;

		explicit Context(const Project& project, Id sheet)
		{
			addStandardCommands(registry);
			context.project = project;
			context.block = project.root;
			context.sheet = sheet;
		}

		CommandResult run(const QString& id, const QVariantMap& args) { return registry.run(id, context, args); }
	};
}

class TST_pageExport : public UnitTest::Test
{
	TEST_CLASS(TST_pageExport)
public:
	TST_pageExport()
		: Test("TST_pageExport")
	{
		ADD_TEST(TST_pageExport::documentPagesInOrder);
		ADD_TEST(TST_pageExport::pdfPagesAndMediaBox);
		ADD_TEST(TST_pageExport::pdfIsVectorOnly);
		ADD_TEST(TST_pageExport::svgHasTitle);
		ADD_TEST(TST_pageExport::pngA3At150Dpi);
		ADD_TEST(TST_pageExport::noneSheetFitsOntoA3);
		ADD_TEST(TST_pageExport::onePerPageAndRefusals);
		ADD_TEST(TST_pageExport::cliExportsPages);
		ADD_TEST(TST_pageExport::writeRetriesWhileHeld);
	}

private:
	// Root first, then the placed blocks by name; a locked block (and what is only placed inside it) is left out.
	TEST_FUNCTION(documentPagesInOrder)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageExportTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kNested } }).ok);
		const Project& project = session.context().project;
		const auto names = [&project]() {
			QStringList list;
			for (const DocumentPage& page : documentPages(project, QStringLiteral("en")))
				list.append(localized(project.definition(page.block)->name, QStringLiteral("en")) + "/" + project.definition(page.block)->sheet(page.sheet)->name);
			return list.join(", ");
		};
		TEST_COMPARE(names(), QString("Two delayed lights (nested blocks)/Main, Delayed light/Delayed light, Timer stage/Timer stage"));
		for (const DocumentPage& page : documentPages(project))
		{
			TEST_ASSERT(!page.pageMode && sameSize(page.paperMm, 420, 297));	// `none` sheets go onto A3 landscape
			TEST_ASSERT(!page.area.isEmpty() && page.mmPerGrid <= project.settings.gridMm);
		}

		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", "Timer stage" } }).ok);
		TEST_COMPARE(names(), QString("Two delayed lights (nested blocks)/Main, Delayed light/Delayed light"));
		TEST_ASSERT(session.run(QStringLiteral("block.unlock"), { { "definition", "Timer stage" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", "Delayed light" } }).ok);
		TEST_COMPARE(names(), QString("Two delayed lights (nested blocks)/Main"));
	}

	// One PDF page per sheet; A3 landscape is 1190.55 x 841.89 pt (written in whole points), A4 portrait mixes in.
	TEST_FUNCTION(pdfPagesAndMediaBox)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageExportTestHelpers;

		PageRenderTestHelpers::Fixture fixture;
		Context run(fixture.project, fixture.control);
		const Id lamps = fixture.root().sheets().back().id();
		run.context.sheet = lamps;
		TEST_ASSERT(run.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(lamps) }, { "format", "A4-portrait" } }).ok);

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("document.pdf");
		const CommandResult exported = run.run(QStringLiteral("file.exportPdf"), { { "file", path } });
		TEST_ASSERT(exported.ok);
		TEST_COMPARE(exported.data.toMap().value("pages").toInt(), 3);
		TEST_COMPARE(exported.data.toMap().value("files").toStringList(), QStringList({ path }));
		const QByteArray pdf = contentOf(path);
		TEST_ASSERT(pdf.startsWith("%PDF-"));
		TEST_COMPARE(pdfPageCount(pdf), 3);
		const std::vector<QSizeF> boxes = pdfMediaBoxes(pdf);
		TEST_COMPARE(int(boxes.size()), 3);
		if (boxes.size() != 3)
			return;
		TEST_ASSERT(sameSize(boxes[0], 1190.55, 841.89));	// Power: `none`, onto A3 landscape
		TEST_ASSERT_M(sameSize(boxes[1], 1190.55, 841.89), QString("%1 x %2").arg(boxes[1].width()).arg(boxes[1].height()).toStdString());	// Control: A3 landscape
		TEST_ASSERT_M(sameSize(boxes[2], 595.28, 841.89), QString("%1 x %2").arg(boxes[2].width()).arg(boxes[2].height()).toStdString());	// Lamps: A4 portrait

		// The shown sheet only.
		const CommandResult one = run.run(QStringLiteral("file.exportPdf"), { { "file", path }, { "scope", "sheet" } });
		TEST_ASSERT(one.ok);
		TEST_COMPARE(pdfPageCount(contentOf(path)), 1);
		TEST_ASSERT(sameSize(pdfMediaBoxes(contentOf(path)).front(), 595.28, 841.89));
	}

	// Nothing is rasterized: no image XObject. The check itself finds one in a PDF that draws an image.
	TEST_FUNCTION(pdfIsVectorOnly)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageExportTestHelpers;

		PageRenderTestHelpers::Fixture fixture;
		const QByteArray pdf = renderPdf(fixture.project, { sheetPage(fixture.project, fixture.project.root, fixture.control) }, QStringLiteral("Plain"));
		TEST_ASSERT(pdf.startsWith("%PDF-"));
		TEST_ASSERT(!hasRasterImage(pdf));

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kStarDelta } }).ok);
		const Project& starDelta = session.context().project;
		const QByteArray schematic = renderPdf(starDelta, documentPages(starDelta), QStringLiteral("Star-delta"));
		TEST_ASSERT(!schematic.isEmpty() && !hasRasterImage(schematic));

		QBuffer buffer;
		buffer.open(QIODevice::WriteOnly);
		{
			QPdfWriter writer(&buffer);
			QPainter painter(&writer);
			QImage image(8, 8, QImage::Format_RGB32);
			image.fill(Qt::red);
			painter.drawImage(QPointF(100, 100), image);
		}
		TEST_ASSERT(hasRasterImage(buffer.data()));
	}

	// The SVG carries the document title and the sheet name as <title>, and its paper in mm.
	TEST_FUNCTION(svgHasTitle)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageExportTestHelpers;

		PageRenderTestHelpers::Fixture fixture;
		Context run(fixture.project, fixture.control);
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("control.svg");
		const CommandResult exported = run.run(QStringLiteral("file.exportSvg"), { { "file", path } });
		TEST_ASSERT(exported.ok);
		TEST_COMPARE(exported.data.toMap().value("pages").toInt(), 1);
		const QString svg = QString::fromUtf8(contentOf(path));
		TEST_ASSERT_M(svg.contains("<title>Star-delta starter - Control</title>"), svg.left(600).toStdString());
		TEST_ASSERT(svg.contains("width=\"420mm\"") && svg.contains("height=\"297mm\""));
		TEST_ASSERT(svg.contains("viewBox=\"0 0 4200 2970\""));
		TEST_ASSERT(svg.contains("D-0815"));	// the title block's drawing number
		TEST_ASSERT(svg.contains("Page 2 of 3"));	// its place in the document
	}

	// A3 landscape at 150 dpi: 2480 x 1754 pixels, white paper, the frame line drawn.
	TEST_FUNCTION(pngA3At150Dpi)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageExportTestHelpers;

		PageRenderTestHelpers::Fixture fixture;
		Context run(fixture.project, fixture.control);
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("control.png");
		TEST_ASSERT(run.run(QStringLiteral("file.exportPng"), { { "file", path } }).ok);
		const QImage image(path);
		TEST_COMPARE(image.size(), QSize(2480, 1754));
		TEST_COMPARE(image.pixelColor(5, 5), QColor(Qt::white));
		// The frame's left line at 10 mm (T-218: 20 mm before), half way down: ink, not paper.
		const int frameX = int(std::lround(10.0 / 25.4 * 150));
		bool inked = false;
		for (int x = frameX - 2; x <= frameX + 2; ++x)
			inked = inked || image.pixelColor(x, 877) != QColor(Qt::white);
		TEST_ASSERT(inked);
		TEST_ASSERT(run.run(QStringLiteral("file.exportPng"), { { "file", path }, { "dpi", 75 } }).ok);
		TEST_COMPARE(QImage(path).size(), QSize(1240, 877));
	}

	// A `none` sheet is centred on A3 landscape inside the margins, at 1:1 when it fits.
	TEST_FUNCTION(noneSheetFitsOntoA3)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageExportTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kStarDelta } }).ok);
		const Project& project = session.context().project;
		const DocumentPage page = sheetPage(project, project.root, session.context().sheet);
		TEST_ASSERT(page.sheet == session.context().sheet && !page.pageMode);
		TEST_ASSERT(sameSize(page.paperMm, 420, 297));
		const QRectF drawn(page.originMm, page.area.size() * page.mmPerGrid);
		TEST_ASSERT(QRectF(10, 10, 400, 277).adjusted(-1e-6, -1e-6, 1e-6, 1e-6).contains(drawn));
		TEST_ASSERT(std::abs(drawn.center().x() - 210) < 1e-6 && std::abs(drawn.center().y() - 148.5) < 1e-6);
		TEST_ASSERT(page.mmPerGrid <= project.settings.gridMm + 1e-9);
		TEST_ASSERT(page.area.contains(contentBounds(project, *project.definition(project.root), page.sheet)));

		// Something is drawn inside, nothing outside the content box.
		const QImage image = renderPageImage(project, page, 50);
		int inked = 0;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
				if (image.pixelColor(x, y) != QColor(Qt::white))
					++inked;
		TEST_ASSERT(inked > 100);

		// An unknown sheet gives no page.
		TEST_COMPARE(sheetPage(project, project.root, 9999).sheet, Id(0));
	}

	// SVG and PNG of all pages: one file per page, <base>-<n>; refused arguments.
	TEST_FUNCTION(onePerPageAndRefusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace PageExportTestHelpers;

		PageRenderTestHelpers::Fixture fixture;
		Context run(fixture.project, fixture.control);
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const CommandResult svgs = run.run(QStringLiteral("file.exportSvg"), { { "file", dir.filePath("sheet.svg") }, { "scope", "all" } });
		TEST_ASSERT(svgs.ok);
		TEST_COMPARE(svgs.data.toMap().value("files").toStringList(), QStringList({ dir.filePath("sheet-1.svg"), dir.filePath("sheet-2.svg"), dir.filePath("sheet-3.svg") }));
		TEST_ASSERT(QString::fromUtf8(contentOf(dir.filePath("sheet-3.svg"))).contains("Page 3 of 3"));
		TEST_ASSERT(!QFile::exists(dir.filePath("sheet.svg")));
		const CommandResult pngs = run.run(QStringLiteral("file.exportPng"), { { "file", dir.filePath("sheet.png") }, { "scope", "all" }, { "dpi", 30 } });
		TEST_ASSERT(pngs.ok);
		TEST_COMPARE(pngs.data.toMap().value("pages").toInt(), 3);
		TEST_ASSERT(!QImage(dir.filePath("sheet-2.png")).isNull());

		const auto refusal = [&run](const QString& id, const QVariantMap& args) {
			const CommandResult result = run.run(id, args);
			return result.ok || result.diagnostics.empty() ? QString() : result.diagnostics.front().code + " " + result.diagnostics.front().arguments.value(1);
		};
		TEST_COMPARE(refusal("file.exportPdf", { { "file", dir.filePath("x.svg") } }), QString("command.badArgument file"));
		TEST_COMPARE(refusal("file.exportSvg", { { "file", dir.filePath("x.svg") }, { "scope", "page" } }), QString("command.badArgument scope"));
		TEST_COMPARE(refusal("file.exportPng", { { "file", dir.filePath("x.png") }, { "dpi", 5000 } }), QString("command.badArgument dpi"));
		TEST_COMPARE(firstCode(run.run(QStringLiteral("file.exportPdf"), { { "file", dir.filePath("missing/x.pdf") } })), QString("file.writeFailed"));
		run.context.sheet = 9999;
		TEST_COMPARE(refusal("file.exportSvg", { { "file", dir.filePath("x.svg") } }), QString("command.badArgument scope"));
		CommandContext empty;
		TEST_COMPARE(firstCode(run.registry.run(QStringLiteral("file.exportPdf"), empty, { { "file", dir.filePath("x.pdf") } })), QString("command.disabled"));
	}

	// CircuitSimCli --export-pdf/-svg/-png: exit 0, the files written, then result pass.
	TEST_FUNCTION(cliExportsPages)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace PageExportTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		CliOptions options;
		options.project = kNested;
		options.exportPdf = dir.filePath("nested.pdf");
		options.exportSvg = dir.filePath("nested.svg");
		options.exportPng = dir.filePath("nested.png");
		options.reports = false;	// --no-reports: the sheets only (the report pages: TST_reportPages)
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.contains("export pdf 3 pages") && output.contains("export svg 3 pages") && output.contains("export png 3 pages")
						  && output.endsWith("result pass\n"),
					  output.toStdString());
		TEST_COMPARE(pdfPageCount(contentOf(options.exportPdf)), 3);
		TEST_ASSERT(QFile::exists(dir.filePath("nested-3.svg")) && QFile::exists(dir.filePath("nested-1.png")));

		options.exportPdf = dir.filePath("nested.txt");
		options.exportSvg.clear();
		options.exportPng.clear();
		const QString refused = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 1 && refused.contains("command.badArgument") && refused.endsWith("result fail\n"), refused.toStdString());
	}

	// I-015: a file held open (no delete sharing) when the write starts is replaced once it is released.
	TEST_FUNCTION(writeRetriesWhileHeld)
	{
		TEST_START;
		using namespace CircuitSimulator;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("held.csv");
		Diagnostic error;
		TEST_ASSERT(writeFileBytes(path, "old", error));
		// The holder opens the file (Qt shares read and write, not delete, so it cannot be replaced), and closes it
		// about 20 ms after the write started: the first attempt fails, a later one replaces the file.
		enum : int
		{
			Opening,
			Held,
			OpenFailed
		};
		std::atomic<int> state{ Opening };
		std::atomic<bool> release{ false };
		std::thread holder([&path, &state, &release]() {
			QFile file(path);
			state = file.open(QIODevice::ReadOnly) ? Held : OpenFailed;
			while (state == Held && !release)
				std::this_thread::yield();
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			file.close();
		});
		while (state == Opening)
			std::this_thread::yield();
		release = true;
		const bool written = writeFileBytes(path, "new", error);
		holder.join();
		TEST_COMPARE(int(state), int(Held));
		TEST_ASSERT_M(written, error.arguments.join(' ').toStdString());
		TEST_COMPARE(PageExportTestHelpers::contentOf(path), QByteArray("new"));

		// A folder that does not exist fails at once.
		TEST_ASSERT(!writeFileBytes(dir.filePath("missing/x.csv"), "x", error));
		TEST_COMPARE(error.code, QString("file.writeFailed"));
	}
};

TEST_INSTANTIATE(TST_pageExport);
