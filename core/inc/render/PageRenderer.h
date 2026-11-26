// @file PageRenderer.h
// @brief Document pages (T-110; 05-editor-architecture section 7, A15, D-045 Q4/Q5): the sheets of a project as paper
// pages, drawn at 1:1 on paper in the print theme through SheetRenderer, then the report pages (T-112, ReportPages.h),
// onto a paged device (PDF, later the printer), into an image (PNG) or as SVG.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include <QByteArray>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QUuid>
#include <memory>
#include <vector>

class QPagedPaintDevice;
class QPainter;

namespace CircuitSimulator
{
	struct ReportLayout;	// render/ReportPages.h

	// One page: one sheet on its paper, or one page of a report (T-112).
	struct DocumentPage
	{
		QUuid block;
		Id sheet = 0;
		QSizeF paperMm;			// the page as placed, in mm (landscape: wider than high)
		QRectF area;			// the sheet area placed at originMm (the paper, or the fitted content box), grid units; empty: an empty page
		QPointF originMm;		// where area's top-left corner lies on the page, mm from the page's top-left corner
		double mmPerGrid = 2.5;	// the scale: the project's gridMm on a sheet with a format (1:1), less when fitted
		bool pageMode = false;	// paper, frame and title block of the sheet's format (SheetRenderer::setPageMode)
		std::shared_ptr<const ReportLayout> report;	// a report page (T-112): its report's table; block and sheet are empty
		int reportPage = 0;		// a report page: its number within the report, 0-based
	};

	// The page of one sheet. A sheet with a format (sheetLayout() has paper) is its paper at 1:1: area = the paper,
	// mmPerGrid = gridMm, page mode on. A `none` sheet goes onto A3 landscape (D-045 Q5): its content (contentBounds()
	// plus 3 grid) is centred in the paper inside 10 mm margins, at 1:1 or smaller when it does not fit; an empty
	// sheet gives an empty page. A page with no sheet (`sheet` 0) when the block or sheet does not exist or is not a
	// schematic.
	CIRCUIT_SIMULATOR_API DocumentPage sheetPage(const Project& project, const QUuid& block, Id sheet);

	// `language` (all functions here): of the block names and the title block; empty = defaultLanguage().
	// The pages of the whole document (D-045 Q5): the root's sheets, then each block definition placed below the root
	// (directly or nested) once, in the Project panel's order (by name in `language`, numeric and case-insensitive),
	// each with its sheets in order. A locked block is left out (only its symbol shows, where it is placed); so are
	// sheets that are not schematics. With `reports` the report pages follow (reportPages(): BOM, then wire list; T-112).
	CIRCUIT_SIMULATOR_API std::vector<DocumentPage> documentPages(const Project& project, const QString& language = QString(),
																	bool reports = false);

	// Draws `page` with the painter mapping 1 mm to `pixelsPerMm` device units from the page's top-left corner: a white
	// page, the sheet in the print theme (texts in `language`; edit mode: no selection, and always the rest position,
	// D-061 G4: no frame is ever set, so contacts are drawn as at rest, without flow, live colours or live value texts,
	// whatever a simulation does; the document equals the one exported with the simulation stopped), clipped to the
	// page, or the report page (paintReportPage()), and with `pageCount` > 0 the footer "Page n of N" (translated, context CircuitSimulator::PageRenderer),
	// 2.5 mm high, right-aligned 10 mm from the right edge and 2 mm above the bottom edge (in the frame's margin, right
	// of the zone labels). The painter's state is restored.
	CIRCUIT_SIMULATOR_API void paintPage(QPainter& painter, const Project& project, const DocumentPage& page, double pixelsPerMm,
										 int pageNumber = 0, int pageCount = 0, const QString& language = QString());

	// Draws `pages` onto a paged device (QPdfWriter; QPrinter, T-120), one page each with footers "Page n of N": each
	// page's layout (paper size and orientation, no margins) is set before it is begun, so pages of different sizes
	// mix. Vector output: nothing is rasterized. False when there are no pages or the device cannot be painted on.
	// The footers number the pages from `firstNumber` of `pageCount` (-1: the number of `pages`; 0: no footers), so a
	// printed page range keeps its numbers in the document (T-120). A device whose page stays smaller than the paper
	// asked for (a printer without that paper size, or one that keeps the first page's layout) gets the page scaled
	// down to fit, centred, and turned by 90 degrees when that fits better.
	CIRCUIT_SIMULATOR_API bool renderPages(QPagedPaintDevice& device, const Project& project, const std::vector<DocumentPage>& pages,
										   const QString& language = QString(), int firstNumber = 1, int pageCount = -1);

	// The pages as PDF bytes (QPdfWriter at 1200 dpi): title = `title`, creator = the library's name. Empty when there
	// are no pages. A3 landscape gives a MediaBox of 1190.55 x 841.89 pt.
	CIRCUIT_SIMULATOR_API QByteArray renderPdf(const Project& project, const std::vector<DocumentPage>& pages, const QString& title,
											   const QString& language = QString());

	// One page as an opaque image at `dpi` (paper mm / 25.4 * dpi, rounded; A3 at 150 dpi: 2480 x 1754) with its
	// footer when `pageCount` > 0. Null for an empty paper or a dpi <= 0.
	CIRCUIT_SIMULATOR_API QImage renderPageImage(const Project& project, const DocumentPage& page, double dpi, int pageNumber = 0,
												 int pageCount = 0, const QString& language = QString());

	// One page as SVG (QSvgGenerator): width and height in mm, a view box of 10 units per mm, the <title> `title`.
	CIRCUIT_SIMULATOR_API QByteArray renderPageSvg(const Project& project, const DocumentPage& page, const QString& title, int pageNumber = 0,
												   int pageCount = 0, const QString& language = QString());
}
