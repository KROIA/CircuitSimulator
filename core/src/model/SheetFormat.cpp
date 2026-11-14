// @file SheetFormat.cpp
// @brief Paper, frame, zones and title-block fields of a sheet format (T-100).
#include "model/SheetFormat.h"
#include <QDateTime>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	std::optional<QSizeF> paperSizeMm(const QString& format)
	{
		if (format == QLatin1String("none") || !isSheetFormat(format))
			return std::nullopt;
		// ISO 216 A series, portrait (short x long side), indexed by the digit after `A`.
		static constexpr double kSizes[][2] = { { 841, 1189 }, { 594, 841 }, { 420, 594 }, { 297, 420 }, { 210, 297 } };
		const int index = format.at(1).digitValue();
		const double shortSide = kSizes[index][0];
		const double longSide = kSizes[index][1];
		return format.endsWith(QLatin1String("-landscape")) ? QSizeF(longSide, shortSide) : QSizeF(shortSide, longSide);
	}

	SheetLayout sheetLayout(const QString& format, double gridMm)
	{
		SheetLayout layout;
		layout.format = format;
		layout.gridMm = gridMm;
		const std::optional<QSizeF> paper = paperSizeMm(format);
		if (!paper || !ProjectSettings::validGridMm(gridMm))
			return layout;
		using namespace SheetFormatMm;
		const auto grid = [gridMm](double mm) { return mm / gridMm; };
		layout.paper = QRectF(0, 0, grid(paper->width()), grid(paper->height()));
		layout.frame = QRectF(QPointF(grid(kFilingMargin), grid(kMargin)),
							  QPointF(grid(paper->width() - kMargin), grid(paper->height() - kMargin)));
		const double width = std::min(grid(kTitleBlockWidth), layout.frame.width());
		const double height = grid(kTitleBlockHeight);
		layout.titleBlock = QRectF(layout.frame.right() - width, layout.frame.bottom() - height, width, height);
		return layout;
	}

	SheetLayout sheetLayout(const Project& project, const QUuid& block, Id sheet)
	{
		const Definition* definition = project.definition(block);
		const Sheet* found = definition ? definition->sheet(sheet) : nullptr;
		return sheetLayout(found ? found->format : QStringLiteral("none"), project.settings.gridMm);
	}

	Zone zoneOf(const SheetLayout& layout, const QPointF& point)
	{
		Zone zone;
		if (!layout.hasPaper())
		{
			zone.column = std::max(1, int(std::floor(point.x() / kNoneZoneSize)) + 1);
			zone.row = std::clamp(int(std::floor(point.y() / kNoneZoneSize)), 0, kZoneRows - 1);
			return zone;
		}
		const QRectF& frame = layout.frame;
		const double column = std::floor((point.x() - frame.left()) / (frame.width() / kZoneColumns));
		const double row = std::floor((point.y() - frame.top()) / (frame.height() / kZoneRows));
		zone.column = int(std::clamp(column, 0.0, double(kZoneColumns - 1))) + 1;
		zone.row = int(std::clamp(row, 0.0, double(kZoneRows - 1)));
		zone.inside = frame.contains(point);
		return zone;
	}

	QRectF zoneRect(const SheetLayout& layout, int column, int row)
	{
		if (!layout.hasPaper())
			return QRectF((column - 1) * kNoneZoneSize, row * kNoneZoneSize, kNoneZoneSize, kNoneZoneSize);
		const QRectF& frame = layout.frame;
		const double width = frame.width() / kZoneColumns;
		const double height = frame.height() / kZoneRows;
		return QRectF(frame.left() + (column - 1) * width, frame.top() + row * height, width, height);
	}

	QString referenceText(int sheetNumber, const Zone& zone)
	{
		return QStringLiteral("%1.%2").arg(sheetNumber).arg(zone.column);
	}

	int sheetNumberOf(const Definition& block, Id sheet)
	{
		const std::vector<Sheet>& sheets = block.sheets();
		const auto it = std::find_if(sheets.begin(), sheets.end(), [sheet](const Sheet& candidate) { return candidate.id() == sheet; });
		return it == sheets.end() ? 0 : int(it - sheets.begin()) + 1;
	}

	std::map<QString, QString> titleBlockFields(const Project& project, const QUuid& block, Id sheet, const QString& language)
	{
		std::map<QString, QString> fields;
		const Definition* definition = project.definition(block);
		const Sheet* found = definition ? definition->sheet(sheet) : nullptr;
		if (!found)
			return fields;
		const ProjectProperties& properties = project.properties;
		fields[QStringLiteral("title")] = properties.title;
		fields[QStringLiteral("author")] = properties.author;
		fields[QStringLiteral("company")] = properties.company;
		fields[QStringLiteral("customer")] = properties.customer;
		fields[QStringLiteral("drawingNumber")] = properties.drawingNumber;
		fields[QStringLiteral("documentRevision")] = properties.documentRevision;
		fields[QStringLiteral("plant")] = properties.plant;
		fields[QStringLiteral("location")] = properties.location;
		fields[QStringLiteral("checkedBy")] = properties.checkedBy;
		fields[QStringLiteral("date")] = properties.modified.isValid() ? properties.modified.toLocalTime().date().toString(Qt::ISODate) : QString();
		fields[QStringLiteral("definition")] = localized(definition->name, language);
		const QString number = QString::number(sheetNumberOf(*definition, sheet));
		const QString count = QString::number(definition->sheets().size());
		fields[QStringLiteral("sheetName")] = found->name;
		fields[QStringLiteral("sheetNumber")] = number;
		fields[QStringLiteral("sheetCount")] = count;
		fields[QStringLiteral("sheet")] = number + QStringLiteral(" / ") + count;
		fields[QStringLiteral("sheetFunction")] = found->function;
		fields[QStringLiteral("sheetLocation")] = found->location;
		for (const auto& [key, text] : properties.fields)
			fields[QStringLiteral("field.") + key] = text;
		for (const auto& [key, text] : found->fields)
			fields[QStringLiteral("field.") + key] = text;
		return fields;
	}
}
