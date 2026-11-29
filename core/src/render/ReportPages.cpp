// @file ReportPages.cpp
// @brief Report pages: layoutReport, reportPages and paintReportPage (T-112).
#include "render/ReportPages.h"
#include "model/SheetFormat.h"
#include "render/SheetRenderer.h"
#include "render/Theme.h"
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPen>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kInsetMm = 5.0;		// table and heading from the frame, table from the title block
		constexpr double kHeadingMm = 5.0;		// heading font size (em)
		constexpr double kHeadingRoomMm = 8.0;	// heading line plus gap above the table
		constexpr double kTextMm = 2.5;			// cell font size (em)
		constexpr double kLineMm = 3.5;			// line pitch in a cell
		constexpr double kPadMm = 1.0;			// cell padding, each side
		constexpr double kFrameLineMm = 0.5;	// table outline and the line under the header row
		constexpr double kThinLineMm = 0.25;	// row and column lines
		constexpr int kUnitsPerMm = 10;			// texts are laid out and drawn in 0.1 mm units (a font's pixel size is an int)

		QString languageOr(const QString& language)
		{
			return language.isEmpty() ? defaultLanguage() : language;
		}

		QFont tableFont(double sizeMm, bool bold)
		{
			QFont font(Theme::fontFamily());
			font.setPixelSize(int(std::lround(sizeMm * kUnitsPerMm)));
			font.setBold(bold);
			return font;
		}

		// The paper of report pages: the project's default sheet format, A3 landscape without one (D-045 Q5).
		QString reportFormat(const Project& project)
		{
			const QString format = project.settings.defaultSheetFormat;
			return paperSizeMm(format) ? format : QStringLiteral("A3-landscape");
		}

		QRectF toMm(const QRectF& grid, double gridMm)
		{
			return QRectF(grid.topLeft() * gridMm, grid.size() * gridMm);
		}

		// `text` broken at spaces (and line breaks) into lines no wider than `width` (0.1 mm units); a word wider than
		// that is elided. At least one line.
		QStringList wrapText(const QString& text, const QFontMetricsF& metrics, double width)
		{
			QStringList lines;
			for (const QString& paragraph : text.split(QLatin1Char('\n')))
			{
				QString line;
				for (const QString& word : paragraph.split(QLatin1Char(' '), Qt::SkipEmptyParts))
				{
					const QString candidate = line.isEmpty() ? word : line + QLatin1Char(' ') + word;
					if (metrics.horizontalAdvance(candidate) <= width)
					{
						line = candidate;
						continue;
					}
					if (!line.isEmpty())
						lines.append(line);
					line = word;
					if (metrics.horizontalAdvance(line) > width)
					{
						lines.append(metrics.elidedText(line, Qt::ElideRight, width));
						line.clear();
					}
				}
				if (!line.isEmpty() || lines.isEmpty())
					lines.append(line);
			}
			return lines;
		}

		// The cells of a row as lines in the columns; cut to `maxLines` lines (the last one ending in an ellipsis).
		ReportLayout::Row layoutRow(const QStringList& texts, const std::vector<double>& columnsMm, const QFontMetricsF& metrics, int maxLines)
		{
			ReportLayout::Row row;
			int lines = 1;
			for (std::size_t column = 0; column < columnsMm.size(); ++column)
			{
				const double width = (columnsMm[column] - 2 * kPadMm) * kUnitsPerMm;
				QStringList cell = wrapText(column < std::size_t(texts.size()) ? texts.at(qsizetype(column)) : QString(), metrics, width);
				if (cell.size() > maxLines)
				{
					cell = cell.mid(0, maxLines);
					cell.last() = metrics.elidedText(cell.last() + QChar(0x2026), Qt::ElideRight, width);
				}
				lines = std::max(lines, int(cell.size()));
				row.cells.push_back(cell);
			}
			row.heightMm = 2 * kPadMm + lines * kLineMm;
			return row;
		}

		// Column widths in mm that add up to `width`: the natural widths (`natural`) when they fit, the spare room shared
		// in their proportion; else the columns narrower than an even share keep their width and the others share the
		// rest in proportion to their natural width.
		std::vector<double> columnWidths(const std::vector<double>& natural, double width)
		{
			const std::size_t count = natural.size();
			std::vector<double> widths(count, 0.0);
			const double total = std::accumulate(natural.begin(), natural.end(), 0.0);
			if (count == 0 || total <= 0)
				return widths;
			if (total <= width)
			{
				for (std::size_t k = 0; k < count; ++k)
					widths[k] = natural[k] * width / total;
				return widths;
			}
			std::vector<bool> fixed(count, false);
			double room = width;
			bool changed = true;
			while (changed)
			{
				changed = false;
				const std::size_t open = std::size_t(std::count(fixed.begin(), fixed.end(), false));
				if (open == 0)
					break;
				const double share = room / double(open);
				for (std::size_t k = 0; k < count; ++k)
					if (!fixed[k] && natural[k] <= share)
					{
						fixed[k] = true;
						widths[k] = natural[k];
						room -= natural[k];
						changed = true;
					}
			}
			double wide = 0;
			for (std::size_t k = 0; k < count; ++k)
				if (!fixed[k])
					wide += natural[k];
			for (std::size_t k = 0; k < count; ++k)
				if (!fixed[k])
					widths[k] = natural[k] * room / wide;
			return widths;
		}

		QPen linePen(const QColor& colour, double widthMm)
		{
			return QPen(colour, widthMm, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
		}

		// Draws the lines of a row's cells; the painter is in 0.1 mm units.
		void drawRowTexts(QPainter& painter, const ReportLayout& layout, const ReportLayout::Row& row, double top)
		{
			double x = layout.tableMm.left();
			for (std::size_t column = 0; column < layout.columnsMm.size() && column < row.cells.size(); ++column)
			{
				const double width = layout.columnsMm[column];
				const int align = (layout.rightAligned[column] ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter | Qt::TextSingleLine;
				const QStringList& lines = row.cells[column];
				for (qsizetype line = 0; line < lines.size(); ++line)
				{
					const QRectF box(x + kPadMm, top + kPadMm + double(line) * kLineMm, width - 2 * kPadMm, kLineMm);
					painter.drawText(QRectF(box.topLeft() * kUnitsPerMm, box.size() * kUnitsPerMm), align, lines.at(line));
				}
				x += width;
			}
		}
	}

	std::pair<std::size_t, std::size_t> ReportLayout::rowsOf(int page) const
	{
		if (page < 0 || page >= pageCount())
			return { 0, 0 };
		const std::size_t first = pageStarts[std::size_t(page)];
		const std::size_t end = page + 1 < pageCount() ? pageStarts[std::size_t(page) + 1] : rows.size();
		return { first, end };
	}

	std::shared_ptr<const ReportLayout> layoutReport(const Project& project, const ReportTable& table)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		auto layout = std::make_shared<ReportLayout>();
		layout->name = table.name;
		layout->format = reportFormat(project);
		const double gridMm = project.settings.gridMm;
		const SheetLayout sheet = sheetLayout(layout->format, gridMm, project.properties.titleBlock, project.properties.headerStrip);
		// Inside the drawing area above the title block (T-218: below a header strip, above the compact strip).
		const QRectF area = toMm(areaAboveTitleBlock(sheet).value_or(sheet.frame), gridMm);
		layout->tableMm = QRectF(QPointF(area.left() + kInsetMm, area.top() + kInsetMm + kHeadingRoomMm),
								 QPointF(area.right() - kInsetMm, area.bottom() - kInsetMm));
		if (table.rows.empty() || table.headers.isEmpty() || layout->tableMm.isEmpty())
			return layout;

		const QFontMetricsF metrics(tableFont(kTextMm, false));
		const QFontMetricsF bold(tableFont(kTextMm, true));
		const std::size_t columns = std::size_t(table.headers.size());
		std::vector<QStringList> texts;	// per row, the cells as text
		texts.reserve(table.rows.size());
		layout->rightAligned.assign(columns, true);
		std::vector<double> natural(columns, 0.0);
		for (std::size_t column = 0; column < columns; ++column)
			natural[column] = bold.horizontalAdvance(table.headers.at(qsizetype(column)));
		for (const QVariantList& cells : table.rows)
		{
			QStringList row;
			for (std::size_t column = 0; column < columns; ++column)
			{
				const QVariant cell = column < std::size_t(cells.size()) ? cells.at(qsizetype(column)) : QVariant();
				if (cell.typeId() != QMetaType::Int)
					layout->rightAligned[column] = false;
				row.append(cell.toString());
				natural[column] = std::max(natural[column], metrics.horizontalAdvance(row.last()));
			}
			texts.push_back(row);
		}
		for (double& width : natural)
			width = width / kUnitsPerMm + 2 * kPadMm + 0.5;	// a little air, so a natural width never wraps
		layout->columnsMm = columnWidths(natural, layout->tableMm.width());

		const int maxHeaderLines = 2;
		layout->header = layoutRow(table.headers, layout->columnsMm, bold, maxHeaderLines);
		const double room = layout->tableMm.height() - layout->header.heightMm;
		const int maxLines = std::max(1, int(std::floor((room - 2 * kPadMm) / kLineMm)));
		double used = 0;
		for (const QStringList& row : texts)
		{
			layout->rows.push_back(layoutRow(row, layout->columnsMm, metrics, maxLines));
			const double height = layout->rows.back().heightMm;
			if (layout->pageStarts.empty() || used + height > room + 1e-9)
			{
				layout->pageStarts.push_back(layout->rows.size() - 1);
				used = 0;
			}
			used += height;
		}
		return layout;
	}

	std::vector<DocumentPage> reportPages(const Project& project, const QString& language)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		std::vector<DocumentPage> pages;
		if (!project.definition(project.root))
			return pages;
		const QString shown = languageOr(language);
		const ReportTable tables[] = { bomTable(billOfMaterials(project, BomGrouping::Article, shown)), wireListTable(wireList(project, shown)) };
		for (const ReportTable& table : tables)
		{
			const std::shared_ptr<const ReportLayout> layout = layoutReport(project, table);
			const QSizeF paper = paperSizeMm(layout->format).value_or(QSizeF(420, 297));
			for (int k = 0; k < layout->pageCount(); ++k)
			{
				DocumentPage page;
				page.paperMm = paper;
				page.mmPerGrid = project.settings.gridMm;
				page.pageMode = true;
				page.report = layout;
				page.reportPage = k;
				pages.push_back(page);
			}
		}
		return pages;
	}

	void paintReportPage(QPainter& painter, const Project& project, const DocumentPage& page, const QString& language, int pageNumber, int pageCount)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		if (!page.report)
			return;
		const ReportLayout& layout = *page.report;
		const Theme& theme = Theme::get(Theme::Kind::Print);
		painter.save();

		// Frame and title block: drawn by SheetRenderer for a stand-in block with one empty sheet named after the
		// report, so the title block shows the project's fields, the report's name and "Page n of N": the page in the
		// document when its number is known (as the footer, I-028, T-166), else the page of the report.
		{
			const bool inDocument = pageCount > 0 && pageNumber >= 1 && pageNumber <= pageCount;
			Project paper;
			paper.properties = project.properties;
			paper.settings = project.settings;
			// A fixed id per report, so SheetRenderer's title block cache finds it again on the next page.
			Definition block(Definition::Kind::Block, QUuid::createUuidV5(QUuid(), QStringLiteral("report:") + layout.name));
			const Id shown = block.addSheet(layout.name);
			block.sheet(shown)->format = layout.format;
			paper.root = block.id();
			paper.addDefinition(block);
			const SheetLayout sheet = sheetLayout(layout.format, project.settings.gridMm, project.properties.titleBlock, project.properties.headerStrip);
			painter.save();
			painter.scale(project.settings.gridMm, project.settings.gridMm);
			SheetRenderer renderer(paper, *paper.definition(paper.root), shown, theme);
			renderer.setPageMode(true);
			renderer.setLanguage(languageOr(language));
			if (inDocument)
				renderer.setDocumentPage(pageNumber, pageCount);
			else
				renderer.setDocumentPage(page.reportPage + 1, layout.pageCount());
			renderer.paint(painter, sheet.paper);
			painter.restore();
		}

		const auto [first, end] = layout.rowsOf(page.reportPage);
		const QRectF& table = layout.tableMm;
		double bottom = table.top() + layout.header.heightMm;
		for (std::size_t row = first; row < end; ++row)
			bottom += layout.rows[row].heightMm;

		// Lines: rows and columns thin, the outline and the line under the header row thick.
		painter.setBrush(Qt::NoBrush);
		painter.setPen(linePen(theme.ink, kThinLineMm));
		double y = table.top() + layout.header.heightMm;
		for (std::size_t row = first; row + 1 < end; ++row)
		{
			y += layout.rows[row].heightMm;
			painter.drawLine(QPointF(table.left(), y), QPointF(table.right(), y));
		}
		double x = table.left();
		for (std::size_t column = 0; column + 1 < layout.columnsMm.size(); ++column)
		{
			x += layout.columnsMm[column];
			painter.drawLine(QPointF(x, table.top()), QPointF(x, bottom));
		}
		painter.setPen(linePen(theme.ink, kFrameLineMm));
		const double headerBottom = table.top() + layout.header.heightMm;
		painter.drawLine(QPointF(table.left(), headerBottom), QPointF(table.right(), headerBottom));
		painter.drawRect(QRectF(QPointF(table.left(), table.top()), QPointF(table.right(), bottom)));

		// Texts, in 0.1 mm units.
		painter.scale(1.0 / kUnitsPerMm, 1.0 / kUnitsPerMm);
		painter.setPen(theme.ink);
		painter.setFont(tableFont(kHeadingMm, true));
		const QRectF heading(table.left(), table.top() - kHeadingRoomMm, table.width(), kHeadingRoomMm - kPadMm);
		painter.drawText(QRectF(heading.topLeft() * kUnitsPerMm, heading.size() * kUnitsPerMm), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
						 layout.name);
		painter.setFont(tableFont(kTextMm, true));
		drawRowTexts(painter, layout, layout.header, table.top());
		painter.setFont(tableFont(kTextMm, false));
		y = table.top() + layout.header.heightMm;
		for (std::size_t row = first; row < end; ++row)
		{
			drawRowTexts(painter, layout, layout.rows[row], y);
			y += layout.rows[row].heightMm;
		}
		painter.restore();
	}
}
