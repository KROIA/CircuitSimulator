// @file ReportPages.h
// @brief Report pages (T-112, H1, D-045 Q5/Q8): the BOM and the wire list as table pages of the document, after the
// sheets, on the project's default sheet format with frame and title block. The tables are the ones the CSV and XLSX
// files hold (bomTable(), wireListTable(), model/Reports.h).
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include "model/Reports.h"
#include "render/PageRenderer.h"
#include <QRectF>
#include <QString>
#include <QStringList>
#include <memory>
#include <utility>
#include <vector>

class QPainter;

namespace CircuitSimulator
{
	// One report laid out as table pages; shared by its DocumentPages (DocumentPage::report). Sizes in mm on the paper.
	struct ReportLayout
	{
		struct Row
		{
			std::vector<QStringList> cells;	// per column: the text broken into lines that fit the column
			double heightMm = 0;
		};

		QString name;						// ReportTable::name ("BOM", "Wire list"; translated): heading and sheet name
		QString format;						// the sheet format of every page (paper, frame, title block)
		QRectF tableMm;						// the table's room on a page: the header row starts at its top
		std::vector<double> columnsMm;		// column widths, together tableMm's width
		std::vector<bool> rightAligned;		// per column: numbers (int cells) are right-aligned
		Row header;							// the header row, bold, repeated on every page
		std::vector<Row> rows;
		std::vector<std::size_t> pageStarts;	// the first row of each page; a page holds the rows up to the next start

		int pageCount() const { return int(pageStarts.size()); }
		// The rows [first, end) of page `page` (0-based).
		std::pair<std::size_t, std::size_t> rowsOf(int page) const;
	};

	// Lays `table` out on the project's default sheet format (settings.defaultSheetFormat; `none` or an unknown text
	// gives A3 landscape, D-045 Q5), always with frame and title block. The table fills the frame's width less 5 mm on
	// each side, from below a heading (the report's name, 5 mm) down to 5 mm above the title block. Columns get their
	// natural width (the widest cell or header, 2.5 mm text) when the table fits, else the wide columns share what the
	// narrow ones leave. A cell's text breaks at spaces into lines that fit its column (a single word too long is
	// elided); a row taller than a page is cut. Rows go onto pages in order, a row never split; every page repeats the
	// header row. A table without rows gives no page (pageCount() 0). Needs a QGuiApplication (font metrics).
	CIRCUIT_SIMULATOR_API std::shared_ptr<const ReportLayout> layoutReport(const Project& project, const ReportTable& table);

	// The report pages of the document (D-045 Q5, Q8): the BOM (grouped by article, as query.bom's default), then the
	// wire list, each laid out with layoutReport() (names in `language`, empty = defaultLanguage()); an empty report gives no
	// page. Each page has no block and sheet, `report` set, and the report's paper in page mode.
	CIRCUIT_SIMULATOR_API std::vector<DocumentPage> reportPages(const Project& project, const QString& language = QString());

	// Draws report page `page` (page.report set) with the painter in mm from the page's top-left corner, in the print
	// theme: the frame and title block of the report's format (as SheetRenderer draws them for a sheet; the title block
	// shows the project's fields and the report's name as sheet name), the heading and the table rows of the page under
	// the header row. The title block's Page cell is "Page pageNumber of pageCount" (T-166), the page in the document as the footer
	// counts it (I-028; EPLAN numbers the pages of a document consecutively); without a page count (0) it is the page
	// of the report's own pages. No footer (paintPage() adds it). Nothing for a page without report.
	CIRCUIT_SIMULATOR_API void paintReportPage(QPainter& painter, const Project& project, const DocumentPage& page,
											   const QString& language = QString(), int pageNumber = 0, int pageCount = 0);
}
