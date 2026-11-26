// @file TST_reportPages.h
// @brief Tests of the report pages (T-112, H1, D-045 Q5/Q8): the BOM and wire list pages follow the sheets in the
// document and the PDF (on by default, off with `reports: false` and the CLI's --no-reports), the footers count them,
// a BOM row and the title block's sheet name appear in the SVG of the BOM page, and a long list (a generated ladder)
// breaks across pages, every page under the repeated header row, no row lost or split.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_pageExport.h"
#include "../../../apps/CircuitSimCli/BenchGenerators.h"
#include <QTemporaryDir>

namespace ReportPagesTestHelpers
{
	using namespace CircuitSimulator;

	inline QString svgOf(const Project& project, const std::vector<DocumentPage>& pages, std::size_t index)
	{
		return QString::fromUtf8(renderPageSvg(project, pages[index], QStringLiteral("Report"), int(index) + 1, int(pages.size()), QStringLiteral("en")));
	}

	// True when every page of `layout` holds its rows below the header row inside the table's room, and the pages
	// together hold every row once, in order.
	inline bool pagesHoldAllRows(const ReportLayout& layout)
	{
		std::size_t next = 0;
		for (int page = 0; page < layout.pageCount(); ++page)
		{
			const auto [first, end] = layout.rowsOf(page);
			if (first != next || end <= first)
				return false;
			double height = layout.header.heightMm;
			for (std::size_t row = first; row < end; ++row)
				height += layout.rows[row].heightMm;
			if (height > layout.tableMm.height() + 1e-9)
				return false;
			next = end;
		}
		return next == layout.rows.size();
	}
}

class TST_reportPages : public UnitTest::Test
{
	TEST_CLASS(TST_reportPages)
public:
	TST_reportPages()
		: Test("TST_reportPages")
	{
		ADD_TEST(TST_reportPages::pageCountWithReports);
		ADD_TEST(TST_reportPages::bomRowInSvg);
		ADD_TEST(TST_reportPages::longListBreaksAndRepeatsHeader);
		ADD_TEST(TST_reportPages::titleBlockSheetMatchesFooter);
	}

private:
	// nested.csim: 3 sheets, then the BOM and the wire list (one page each); the PDF has them by default, the footer
	// counts them; reports: false and --no-reports leave them out.
	TEST_FUNCTION(pageCountWithReports)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace PageExportTestHelpers;
		using namespace ReportPagesTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kNested } }).ok);
		const Project& project = session.context().project;
		const std::vector<DocumentPage> reports = reportPages(project, QStringLiteral("en"));
		TEST_COMPARE(int(reports.size()), 2);
		if (reports.size() != 2)
			return;
		TEST_ASSERT(reports[0].report && reports[0].report->name == "BOM" && reports[0].reportPage == 0);
		TEST_ASSERT(reports[1].report && reports[1].report->name == "Wire list");
		TEST_ASSERT(reports[0].sheet == 0 && reports[0].block.isNull() && reports[0].pageMode);
		TEST_ASSERT(sameSize(reports[0].paperMm, 420, 297));	// the default sheet format: A3 landscape
		TEST_COMPARE(int(documentPages(project, QStringLiteral("en")).size()), 3);
		const std::vector<DocumentPage> document = documentPages(project, QStringLiteral("en"), true);
		TEST_COMPARE(int(document.size()), 5);
		TEST_ASSERT(document.size() == 5 && document[3].report && document[3].report->name == "BOM" && document[4].report
					&& document[4].report->name == "Wire list");

		// The default sheet format sets the paper: A4 portrait.
		Project portrait = project;
		portrait.settings.defaultSheetFormat = QStringLiteral("A4-portrait");
		TEST_ASSERT(sameSize(reportPages(portrait).front().paperMm, 210, 297));
		portrait.settings.defaultSheetFormat = QStringLiteral("none");	// no paper: A3 landscape
		TEST_ASSERT(sameSize(reportPages(portrait).front().paperMm, 420, 297));

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("nested.pdf");
		const CommandResult exported = session.run(QStringLiteral("file.exportPdf"), { { "file", path } });
		TEST_ASSERT(exported.ok);
		TEST_COMPARE(exported.data.toMap().value("pages").toInt(), 5);
		const QByteArray pdf = contentOf(path);
		TEST_COMPARE(pdfPageCount(pdf), 5);
		TEST_ASSERT(!hasRasterImage(pdf));	// the tables are vector too
		TEST_ASSERT(session.run(QStringLiteral("file.exportPdf"), { { "file", path }, { "reports", false } }).ok);
		TEST_COMPARE(pdfPageCount(contentOf(path)), 3);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("file.exportPdf"), { { "file", path }, { "reports", "yes" } })), QString("command.badArgument"));

		// The footers count the report pages; a single sheet's SVG too, so it matches the PDF.
		TEST_ASSERT(svgOf(project, document, 4).contains("Page 5 of 5"));
		const QString sheetSvg = dir.filePath("main.svg");
		TEST_ASSERT(session.run(QStringLiteral("file.exportSvg"), { { "file", sheetSvg } }).ok);
		TEST_ASSERT(QString::fromUtf8(contentOf(sheetSvg)).contains("Page 1 of 5"));
		const CommandResult svgs = session.run(QStringLiteral("file.exportSvg"), { { "file", dir.filePath("all.svg") }, { "scope", "all" } });
		TEST_COMPARE(svgs.data.toMap().value("pages").toInt(), 5);
		TEST_ASSERT_M(QString::fromUtf8(contentOf(dir.filePath("all-4.svg"))).contains("<title>Two delayed lights (nested blocks) - BOM</title>"),
					  QString::fromUtf8(contentOf(dir.filePath("all-4.svg"))).left(400).toStdString());

		// The CLI: reports by default, --no-reports leaves them out.
		CliOptions options;
		options.project = kNested;
		options.exportPdf = dir.filePath("cli.pdf");
		int exitCode = -1;
		QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.contains("export pdf 5 pages"), output.toStdString());
		TEST_COMPARE(pdfPageCount(contentOf(options.exportPdf)), 5);
		options.reports = false;
		output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.contains("export pdf 3 pages"), output.toStdString());
	}

	// stardelta.csim: the BOM page shows the coil row (part, quantity, tags), the header row, the heading, and the
	// title block with the report's name as sheet name and the project's drawing fields.
	TEST_FUNCTION(bomRowInSvg)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PageExportTestHelpers;
		using namespace ReportPagesTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kStarDelta } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("project.setProperties"), { { "drawingNumber", "D-4711" } }).ok);
		const Project& project = session.context().project;
		const std::vector<DocumentPage> pages = reportPages(project, QStringLiteral("en"));
		TEST_ASSERT(!pages.empty() && pages.front().report && pages.front().report->name == "BOM");
		if (pages.empty())
			return;
		const ReportLayout& bom = *pages.front().report;
		TEST_COMPARE(bom.pageCount(), 1);
		TEST_COMPARE(int(bom.rows.size()), 8);	// as query.bom (article grouping, no articles: by part)
		TEST_ASSERT(bom.rightAligned.size() == 6 && bom.rightAligned[0] && !bom.rightAligned[1]);	// Quantity is a number

		const QString svg = svgOf(project, pages, 0);
		for (const char* text : { "Quantity", "Device tags", "Part", "Manufacturer", "Order number", "Description" })
			TEST_ASSERT_M(svg.contains(QStringLiteral(">%1<").arg(QLatin1String(text))), text);
		TEST_ASSERT(svg.contains(">Contactor / relay coil<"));
		TEST_ASSERT(svg.contains(">-K1, -K2, -K3<"));
		TEST_ASSERT(svg.contains(">BOM<"));		// heading and title block's sheet name
		TEST_COMPARE(int(svg.count(QStringLiteral(">Page 1 of %1<").arg(pages.size()))), 2);	// title block (T-166) and footer: page 1 of the pages rendered (I-028)
		TEST_ASSERT(svg.contains(">D-4711<"));	// the project's drawing number
		TEST_ASSERT(svg.contains("Page 1 of"));
	}

	// A generated ladder of 120 rungs: the wire list runs over several pages, each with the header row; with an order
	// number per device the BOM does too. The coil row of the BOM grouped by part wraps its tags over several lines.
	TEST_FUNCTION(longListBreaksAndRepeatsHeader)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReportPagesTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(Bench::generateLadder(120, project, error));
		const ReportTable wires = wireListTable(wireList(project));
		TEST_ASSERT(wires.rows.size() > 300);
		const std::shared_ptr<const ReportLayout> wireLayout = layoutReport(project, wires);
		TEST_ASSERT(wireLayout->pageCount() >= 3);
		TEST_COMPARE(wireLayout->rows.size(), wires.rows.size());
		TEST_ASSERT(pagesHoldAllRows(*wireLayout));
		// A page is full: the next page's first row would not have fitted.
		{
			const auto [first, end] = wireLayout->rowsOf(0);
			double height = wireLayout->header.heightMm;
			for (std::size_t row = first; row <= end; ++row)
				height += wireLayout->rows[row].heightMm;
			TEST_ASSERT(height > wireLayout->tableMm.height());
		}

		// Every page of the document's wire list shows the header row and its own first row.
		const std::vector<DocumentPage> pages = reportPages(project, QStringLiteral("en"));
		std::vector<std::size_t> wirePages;
		for (std::size_t k = 0; k < pages.size(); ++k)
			if (pages[k].report && pages[k].report->name == "Wire list")
				wirePages.push_back(k);
		TEST_COMPARE(int(wirePages.size()), wireLayout->pageCount());
		for (std::size_t k = 0; k < wirePages.size(); ++k)
		{
			const DocumentPage& page = pages[wirePages[k]];
			TEST_COMPARE(page.reportPage, int(k));
			const QString svg = svgOf(project, pages, wirePages[k]);
			for (const char* header : { ">From<", ">From location<", ">To<", ">To location<", ">Net<" })
				TEST_ASSERT_M(svg.contains(QLatin1String(header)), (QString(header) + " on wire list page " + QString::number(k + 1)).toStdString());
			const ReportLayout::Row& first = page.report->rows[page.report->rowsOf(page.reportPage).first];
			TEST_ASSERT(svg.contains(QLatin1Char('>') + first.cells[2].front() + QLatin1Char('<')));
			TEST_COMPARE(int(svg.count(QStringLiteral(">Page %1 of %2<").arg(wirePages[k] + 1).arg(pages.size()))), 2);	// title block and footer: page n of m in the pages (I-028, T-166)
		}

		// The BOM (no articles, so grouped by part name): the coil row lists 120 tags, broken into lines that fit its column.
		const std::shared_ptr<const ReportLayout> bom = layoutReport(project, bomTable(billOfMaterials(project, BomGrouping::Article)));
		TEST_COMPARE(bom->pageCount(), 1);
		bool wrapped = false;
		for (const ReportLayout::Row& row : bom->rows)
			wrapped = wrapped || (row.cells[1].size() > 1 && row.cells[1].front().startsWith("-"));
		TEST_ASSERT(wrapped);

		// One article per device: one row each, over several pages.
		Definition& root = *project.definition(project.root);
		std::vector<Id> devices;
		for (const Device& device : root.devices())
			devices.push_back(device.id());
		for (const Id id : devices)
			root.device(id)->article.orderNumber = QStringLiteral("ON-%1").arg(id);
		const ReportTable articles = bomTable(billOfMaterials(project, BomGrouping::Article));
		TEST_ASSERT(articles.rows.size() > 300);
		const std::shared_ptr<const ReportLayout> bomPages = layoutReport(project, articles);
		TEST_ASSERT(bomPages->pageCount() >= 3);
		TEST_ASSERT(pagesHoldAllRows(*bomPages));

		// An empty report gives no page; an empty project none at all.
		TEST_COMPARE(layoutReport(project, ReportTable{ QStringLiteral("Empty"), { QStringLiteral("A") }, {} })->pageCount(), 0);
		TEST_ASSERT(reportPages(Project()).empty());
	}

	// I-028, T-166: in the stardelta-doc document (3 sheets, the BOM, the wire list over 2 pages: 6 pages) every report
	// page's title block shows its page in the document, "Page n of 6", as its footer does (the text twice; not
	// "Page 1 of 1" of the BOM's own pages); without a page count (no footer) the title block counts the report's own
	// pages.
	TEST_FUNCTION(titleBlockSheetMatchesFooter)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReportPagesTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/stardelta-doc.csim") } }).ok);
		const Project& project = session.context().project;
		const std::vector<DocumentPage> pages = documentPages(project, QStringLiteral("en"), true);
		TEST_COMPARE(int(pages.size()), 6);
		int reports = 0;
		for (std::size_t k = 0; k < pages.size(); ++k)
		{
			if (!pages[k].report)
				continue;
			++reports;
			const QString svg = svgOf(project, pages, k);
			const QString where = pages[k].report->name + QStringLiteral(" on page %1").arg(k + 1);
			TEST_ASSERT_M(svg.count(QStringLiteral(">Page %1 of %2<").arg(k + 1).arg(pages.size())) == 2, where.toStdString());
			TEST_ASSERT_M(!svg.contains(QStringLiteral(">%1 / %2<").arg(k + 1).arg(pages.size())), where.toStdString());
		}
		TEST_COMPARE(reports, 3);
		TEST_ASSERT(pages.size() == 6 && pages[3].report && pages[3].report->name == "BOM");
		if (pages.size() != 6 || !pages[3].report)
			return;
		TEST_ASSERT(!svgOf(project, pages, 3).contains(">Page 1 of 1<"));
		// Without a page count (no footer): the report's own pages, in the title block only.
		const QString alone = QString::fromUtf8(renderPageSvg(project, pages[3], QStringLiteral("BOM"), 0, 0, QStringLiteral("en")));
		TEST_COMPARE(int(alone.count(QStringLiteral(">Page 1 of 1<"))), 1);
		TEST_ASSERT(!alone.contains(" of 6<"));
	}
};

TEST_INSTANTIATE(TST_reportPages);
