// @file PageRenderer.cpp
// @brief Document pages: sheetPage, documentPages, paintPage, renderPages and the PDF, PNG and SVG outputs (T-110);
// the report pages appended (T-112).
#include "render/PageRenderer.h"
#include "CircuitSimulator_info.h"
#include "model/SheetFormat.h"
#include "render/HitTest.h"
#include "render/ReportPages.h"
#include "render/SheetRenderer.h"
#include "render/Theme.h"
#include <QBuffer>
#include <QCollator>
#include <QCoreApplication>
#include <QFont>
#include <QFontMetricsF>
#include <QPageLayout>
#include <QPageSize>
#include <QPagedPaintDevice>
#include <QPainter>
#include <QPdfWriter>
#include <QSvgGenerator>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kMmPerInch = 25.4;
		constexpr double kFitMarginMm = 10.0;		// around the content of a `none` sheet on A3 landscape
		constexpr double kFitContentMargin = 3.0;	// grid units around its content box (tags and texts reach beyond it)
		constexpr double kFooterRightMm = 10.0;		// footer: right end, from the paper's right edge
		constexpr double kFooterBaselineMm = 1.5;	// footer: baseline, from the paper's bottom edge
		constexpr double kFooterSizeMm = 1.8;		// footer: font size (em)
		constexpr int kFooterUnitsPerMm = 10;		// the footer font is drawn in 0.1 mm units (its pixel size is an int)
		constexpr double kSvgUnitsPerMm = 10.0;		// SVG view box units
		constexpr int kPdfResolution = 1200;
		constexpr double kMinFitScale = 0.98;		// a device page smaller than this share of the paper gets the page scaled to fit

		QString languageOr(const QString& language)
		{
			return language.isEmpty() ? defaultLanguage() : language;
		}

		const Definition* blockOf(const Project& project, const QUuid& id)
		{
			const Definition* block = project.definition(id);
			return block && block->kind() == Definition::Kind::Block ? block : nullptr;
		}

		// The blocks placed in `block`, then in those (depth first, each once); a locked block is listed but not entered.
		void collectPlacedBlocks(const Project& project, const Definition& block, std::vector<const Definition*>& blocks)
		{
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
				{
					const Definition* inner = blockOf(project, instance.definition);
					if (!inner || inner->id() == project.root || std::find(blocks.begin(), blocks.end(), inner) != blocks.end())
						continue;
					blocks.push_back(inner);
					if (!inner->locked)
						collectPlacedBlocks(project, *inner, blocks);
				}
		}

		// The page layout of a page: its paper with the orientation, no margins.
		QPageLayout pageLayoutOf(const DocumentPage& page)
		{
			const QSizeF size = page.paperMm;
			const bool landscape = size.width() > size.height();
			const QSizeF portrait = landscape ? size.transposed() : size;
			return QPageLayout(QPageSize(portrait, QPageSize::Millimeter), landscape ? QPageLayout::Landscape : QPageLayout::Portrait,
							   QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
		}

		QString footerText(int pageNumber, int pageCount)
		{
			return QCoreApplication::translate("CircuitSimulator::PageRenderer", "Page %1 of %2").arg(pageNumber).arg(pageCount);
		}
	}

	DocumentPage sheetPage(const Project& project, const QUuid& blockId, Id sheetId)
	{
		DocumentPage page;
		page.block = blockId;
		page.mmPerGrid = project.settings.gridMm;
		const Definition* block = blockOf(project, blockId);
		const Sheet* sheet = block ? block->sheet(sheetId) : nullptr;
		const SheetLayout layout = sheetLayout(project, blockId, sheetId);
		if (sheet && sheet->kind == Sheet::Kind::Schematic)
			page.sheet = sheetId;
		if (page.sheet != 0 && layout.hasPaper())
		{
			page.paperMm = paperSizeMm(sheet->format).value_or(layout.paper.size() * project.settings.gridMm);
			page.area = layout.paper;
			page.pageMode = true;
			return page;
		}
		// No paper (D-045 Q5): onto A3 landscape, fitted.
		page.paperMm = paperSizeMm(QStringLiteral("A3-landscape")).value_or(QSizeF(420, 297));
		const QRectF content = page.sheet != 0 ? contentBounds(project, *block, sheetId) : QRectF();
		if (content.isNull())
			return page;
		page.area = content.adjusted(-kFitContentMargin, -kFitContentMargin, kFitContentMargin, kFitContentMargin);
		const QSizeF room = page.paperMm - QSizeF(2 * kFitMarginMm, 2 * kFitMarginMm);
		page.mmPerGrid = std::min({ project.settings.gridMm, room.width() / page.area.width(), room.height() / page.area.height() });
		const QSizeF drawn = page.area.size() * page.mmPerGrid;
		page.originMm = QPointF((page.paperMm.width() - drawn.width()) / 2, (page.paperMm.height() - drawn.height()) / 2);
		return page;
	}

	std::vector<DocumentPage> documentPages(const Project& project, const QString& language, bool reports)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		std::vector<DocumentPage> pages;
		const Definition* root = blockOf(project, project.root);
		if (!root)
			return pages;
		std::vector<const Definition*> blocks;
		collectPlacedBlocks(project, *root, blocks);
		// The Project panel's order: by name, numeric and case-insensitive (ProjectNavigator).
		QCollator collator;
		collator.setNumericMode(true);
		collator.setCaseSensitivity(Qt::CaseInsensitive);
		const QString shown = languageOr(language);
		std::stable_sort(blocks.begin(), blocks.end(), [&collator, &shown](const Definition* a, const Definition* b) {
			return collator.compare(localized(a->name, shown), localized(b->name, shown)) < 0;
		});
		blocks.insert(blocks.begin(), root);
		for (const Definition* block : blocks)
		{
			if (block->locked)
				continue;	// only its symbol shows (D-045 Q5)
			for (const Sheet& sheet : block->sheets())
				if (sheet.kind == Sheet::Kind::Schematic)
					pages.push_back(sheetPage(project, block->id(), sheet.id()));
		}
		if (reports)
		{
			std::vector<DocumentPage> report = reportPages(project, language);
			pages.insert(pages.end(), std::make_move_iterator(report.begin()), std::make_move_iterator(report.end()));
		}
		return pages;
	}

	void paintPage(QPainter& painter, const Project& project, const DocumentPage& page, double pixelsPerMm, int pageNumber, int pageCount,
				   const QString& language)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		const Theme& theme = Theme::get(Theme::Kind::Print);
		const QRectF paper(QPointF(0, 0), page.paperMm);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setRenderHint(QPainter::TextAntialiasing);
		painter.scale(pixelsPerMm, pixelsPerMm);
		painter.fillRect(paper, theme.bg);
		const Definition* block = blockOf(project, page.block);
		if (page.report)
			paintReportPage(painter, project, page, language, pageNumber, pageCount);
		else if (block && page.sheet != 0 && !page.area.isEmpty())
		{
			painter.save();
			painter.translate(page.originMm);
			painter.scale(page.mmPerGrid, page.mmPerGrid);
			painter.translate(-page.area.topLeft());
			// Everything on the paper is drawn (tags and texts may reach beyond the content box), nothing beyond it.
			const QRectF visible(page.area.topLeft() - page.originMm / page.mmPerGrid, page.paperMm / page.mmPerGrid);
			painter.setClipRect(visible);
			SheetRenderer renderer(project, *block, page.sheet, theme);
			renderer.setPageMode(page.pageMode);
			renderer.setLanguage(languageOr(language));
			renderer.paint(painter, visible);
			painter.restore();
		}
		if (pageCount > 0)
		{
			painter.scale(1.0 / kFooterUnitsPerMm, 1.0 / kFooterUnitsPerMm);
			QFont font(Theme::fontFamily());
			font.setPixelSize(int(std::lround(kFooterSizeMm * kFooterUnitsPerMm)));
			painter.setFont(font);
			painter.setPen(theme.label);
			const QString text = footerText(pageNumber, pageCount);
			const double width = QFontMetricsF(font, painter.device()).horizontalAdvance(text);
			const QPointF baseline((paper.width() - kFooterRightMm) * kFooterUnitsPerMm - width, (paper.height() - kFooterBaselineMm) * kFooterUnitsPerMm);
			painter.drawText(baseline, text);
		}
		painter.restore();
	}

	bool renderPages(QPagedPaintDevice& device, const Project& project, const std::vector<DocumentPage>& pages, const QString& language,
					 int firstNumber, int pageCount)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (pages.empty())
			return false;
		QPainter painter;
		const int count = int(pages.size());
		const int total = pageCount < 0 ? count : pageCount;
		for (int k = 0; k < count; ++k)
		{
			const DocumentPage& page = pages[std::size_t(k)];
			// The layout applies to the page begun next (QPdfEngine reads it at begin and at newPage).
			device.setPageLayout(pageLayoutOf(page));
			if (k == 0 ? !painter.begin(&device) : !device.newPage())
				return false;
			double pixelsPerMm = device.logicalDpiX() / kMmPerInch;
			// A printer may keep another paper than asked for (T-120; a Windows printer takes no new layout once it
			// prints): the page shrinks to fit, centred, turned by 90 degrees when that fits better. The PDF writer takes
			// every size (it rounds to whole points), so its pages stay at 1:1.
			const QSizeF wanted = page.paperMm * pixelsPerMm;
			const double width = device.width();
			const double height = device.height();
			const double fit = wanted.isEmpty() ? 1.0 : std::min(width / wanted.width(), height / wanted.height());
			painter.resetTransform();
			if (fit < kMinFitScale)
			{
				const double turned = std::min(1.0, std::min(width / wanted.height(), height / wanted.width()));
				const double scale = std::max(fit, turned);
				painter.translate(width / 2, height / 2);
				if (turned > fit)
					painter.rotate(90);
				painter.translate(-wanted.width() * scale / 2, -wanted.height() * scale / 2);
				pixelsPerMm *= scale;
			}
			paintPage(painter, project, page, pixelsPerMm, total > 0 ? firstNumber + k : 0, total, language);
		}
		return painter.end();
	}

	QByteArray renderPdf(const Project& project, const std::vector<DocumentPage>& pages, const QString& title, const QString& language)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (pages.empty())
			return QByteArray();
		QBuffer buffer;
		buffer.open(QIODevice::WriteOnly);
		{
			QPdfWriter writer(&buffer);
			writer.setResolution(kPdfResolution);
			writer.setTitle(title);
			writer.setCreator(QString::fromUtf8(LibraryInfo::name));
			if (!renderPages(writer, project, pages, language))
				return QByteArray();
		}
		return buffer.data();
	}

	QImage renderPageImage(const Project& project, const DocumentPage& page, double dpi, int pageNumber, int pageCount, const QString& language)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const double pixelsPerMm = dpi / kMmPerInch;
		const QSize size(int(std::lround(page.paperMm.width() * pixelsPerMm)), int(std::lround(page.paperMm.height() * pixelsPerMm)));
		if (dpi <= 0 || size.isEmpty())
			return QImage();
		QImage image(size, QImage::Format_ARGB32_Premultiplied);
		const int dotsPerMeter = int(std::lround(pixelsPerMm * 1000));
		image.setDotsPerMeterX(dotsPerMeter);
		image.setDotsPerMeterY(dotsPerMeter);
		image.fill(Theme::get(Theme::Kind::Print).bg);
		QPainter painter(&image);
		paintPage(painter, project, page, pixelsPerMm, pageNumber, pageCount, language);
		painter.end();
		return image;
	}

	QByteArray renderPageSvg(const Project& project, const DocumentPage& page, const QString& title, int pageNumber, int pageCount,
							 const QString& language)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const QSize size(int(std::lround(page.paperMm.width() * kSvgUnitsPerMm)), int(std::lround(page.paperMm.height() * kSvgUnitsPerMm)));
		if (size.isEmpty())
			return QByteArray();
		QBuffer buffer;
		buffer.open(QIODevice::WriteOnly);
		QSvgGenerator generator;
		generator.setOutputDevice(&buffer);
		generator.setTitle(title);
		generator.setResolution(int(std::lround(kSvgUnitsPerMm * kMmPerInch)));	// width and height come out in mm
		generator.setSize(size);
		generator.setViewBox(QRect(QPoint(0, 0), size));
		QPainter painter(&generator);
		paintPage(painter, project, page, kSvgUnitsPerMm, pageNumber, pageCount, language);
		painter.end();
		return buffer.data();
	}
}
