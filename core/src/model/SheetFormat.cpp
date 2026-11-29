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

	SheetLayout sheetLayout(const QString& format, double gridMm, TitleBlockStyle style, bool headerStrip)
	{
		SheetLayout layout;
		layout.format = format;
		layout.gridMm = gridMm;
		layout.style = style;
		const std::optional<QSizeF> paper = paperSizeMm(format);
		if (!paper || !ProjectSettings::validGridMm(gridMm))
			return layout;
		using namespace SheetFormatMm;
		const auto grid = [gridMm](double mm) { return mm / gridMm; };
		layout.paper = QRectF(0, 0, grid(paper->width()), grid(paper->height()));
		layout.frame = QRectF(QPointF(grid(kMargin), grid(kMargin)), QPointF(grid(paper->width() - kMargin), grid(paper->height() - kMargin)));
		layout.drawing = layout.frame;
		const QRectF& frame = layout.frame;
		switch (style)
		{
		case TitleBlockStyle::None:
			break;
		case TitleBlockStyle::Compact:
		{
			// The strips take at most a third of the frame's height each, so a drawing area always remains.
			const double strip = std::min(grid(kStripHeight), frame.height() / 3);
			layout.titleBlock = QRectF(frame.left(), frame.bottom() - strip, frame.width(), strip);
			layout.drawing.setBottom(layout.titleBlock.top());
			if (headerStrip)
			{
				const double header = std::min(grid(kHeaderStripHeight), frame.height() / 3);
				layout.headerStrip = QRectF(frame.left(), frame.top(), frame.width(), header);
				layout.drawing.setTop(layout.headerStrip.bottom());
			}
			break;
		}
		case TitleBlockStyle::Iso:
		{
			const double width = std::min(grid(kTitleBlockWidth), frame.width());
			const double height = grid(kTitleBlockHeight);
			layout.titleBlock = QRectF(frame.right() - width, frame.bottom() - height, width, height);
			break;
		}
		}
		return layout;
	}

	TitleBlockStyle titleBlockStyle(const Project& project, const Sheet& sheet)
	{
		return sheet.titleBlock.value_or(project.properties.titleBlock);
	}

	SheetLayout sheetLayout(const Project& project, const Sheet& sheet)
	{
		return sheetLayout(sheet.format, project.settings.gridMm, titleBlockStyle(project, sheet), project.properties.headerStrip);
	}

	SheetLayout sheetLayout(const Project& project, const QUuid& block, Id sheet)
	{
		const Definition* definition = project.definition(block);
		const Sheet* found = definition ? definition->sheet(sheet) : nullptr;
		return found ? sheetLayout(project, *found) : sheetLayout(QStringLiteral("none"), project.settings.gridMm);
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
		const QRectF& area = layout.drawing;
		const double column = std::floor((point.x() - area.left()) / (area.width() / kZoneColumns));
		const double row = std::floor((point.y() - area.top()) / (area.height() / kZoneRows));
		zone.column = int(std::clamp(column, 0.0, double(kZoneColumns - 1))) + 1;
		zone.row = int(std::clamp(row, 0.0, double(kZoneRows - 1)));
		zone.inside = area.contains(point);
		return zone;
	}

	std::optional<QRectF> drawingArea(const SheetLayout& layout)
	{
		if (!layout.hasPaper())
			return std::nullopt;
		return layout.drawing;
	}

	std::optional<QRectF> drawingArea(const Project& project, const QUuid& block, Id sheet)
	{
		const Definition* definition = project.definition(block);
		const Sheet* found = definition ? definition->sheet(sheet) : nullptr;
		if (!found || found->kind != Sheet::Kind::Schematic)
			return std::nullopt;
		return drawingArea(sheetLayout(project, *found));
	}

	std::optional<QRectF> areaAboveTitleBlock(const SheetLayout& layout)
	{
		if (!layout.hasPaper())
			return std::nullopt;
		QRectF area = layout.drawing;
		if (!layout.titleBlock.isEmpty())
			area.setBottom(std::clamp(layout.titleBlock.top(), area.top(), area.bottom()));
		return area;
	}

	QPoint clampToArea(const QRectF& area, const QPoint& point)
	{
		const int left = int(std::ceil(area.left()));
		const int top = int(std::ceil(area.top()));
		const int right = std::max(left, int(std::floor(area.right())));
		const int bottom = std::max(top, int(std::floor(area.bottom())));
		return QPoint(std::clamp(point.x(), left, right), std::clamp(point.y(), top, bottom));
	}

	namespace
	{
		void addShapePoints(const SymbolShape& shape, std::vector<QPointF>& points)
		{
			points.insert(points.end(), shape.points.begin(), shape.points.end());
			if (shape.type == SymbolShape::Type::Circle || shape.type == SymbolShape::Type::Arc || shape.type == SymbolShape::Type::Text)
				points.push_back(shape.position);
			for (const SymbolShape& child : shape.shapes)
				addShapePoints(child, points);
		}
	}

	std::vector<QPointF> framePoints(const Project& project, const Sheet& sheet, Id element)
	{
		std::vector<QPointF> points;
		for (const Instance& instance : sheet.instances())
			if (instance.id() == element)
			{
				points.push_back(QPointF(instance.position));
				if (const Definition* part = project.definition(instance.definition))
					for (const PinDecl& pin : pinsOf(project, *part))
						points.push_back(QPointF(instance.pinPosition(pin)));
				return points;
			}
		for (const Wire& wire : sheet.wires())
			if (wire.id() == element)
				return std::vector<QPointF>(wire.points.begin(), wire.points.end());
		for (const Label& label : sheet.labels())
			if (label.id() == element)
				return { QPointF(label.position) };
		for (const Graphic& graphic : sheet.graphics())
			if (graphic.id() == element)
			{
				addShapePoints(graphic.shape, points);
				return points;
			}
		return points;
	}

	double overshoot(const QRectF& area, const std::vector<QPointF>& points)
	{
		double beyond = 0;
		for (const QPointF& point : points)
			beyond = std::max({ beyond, area.left() - point.x(), point.x() - area.right(), area.top() - point.y(), point.y() - area.bottom() });
		return beyond;
	}

	std::optional<QRectF> framePointBounds(const Project& project, const Sheet& sheet, const std::vector<Id>& elements)
	{
		std::optional<QRectF> bounds;
		for (const Id element : elements)
			for (const QPointF& point : framePoints(project, sheet, element))
			{
				if (!bounds)
					bounds = QRectF(point, point);
				else
				{
					bounds->setLeft(std::min(bounds->left(), point.x()));
					bounds->setTop(std::min(bounds->top(), point.y()));
					bounds->setRight(std::max(bounds->right(), point.x()));
					bounds->setBottom(std::max(bounds->bottom(), point.y()));
				}
			}
		return bounds;
	}

	QPoint clampOffset(const QRectF& area, const QRectF& bounds, const QPoint& offset, bool pushInside)
	{
		// Per axis: offsets in [least, most] keep both ends of `bounds` inside `area`; without pushInside 0 is always
		// allowed. Bounds wider than the area keep their low end inside.
		const auto axis = [pushInside](double areaLow, double areaHigh, double low, double high, int wanted) {
			int least = int(std::ceil(areaLow - low));
			int most = int(std::floor(areaHigh - high));
			if (!pushInside)
			{
				least = std::min(0, least);
				most = std::max(0, most);
			}
			return std::clamp(wanted, least, std::max(least, most));
		};
		return QPoint(axis(area.left(), area.right(), bounds.left(), bounds.right(), offset.x()),
					  axis(area.top(), area.bottom(), bounds.top(), bounds.bottom(), offset.y()));
	}

	QRectF zoneRect(const SheetLayout& layout, int column, int row)
	{
		if (!layout.hasPaper())
			return QRectF((column - 1) * kNoneZoneSize, row * kNoneZoneSize, kNoneZoneSize, kNoneZoneSize);
		const QRectF& area = layout.drawing;
		const double width = area.width() / kZoneColumns;
		const double height = area.height() / kZoneRows;
		return QRectF(area.left() + (column - 1) * width, area.top() + row * height, width, height);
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
		fields[QStringLiteral("address")] = properties.address;
		fields[QStringLiteral("plantSection")] = properties.plantSection;
		fields[QStringLiteral("project")] = properties.project;
		fields[QStringLiteral("topic")] = properties.topic;
		fields[QStringLiteral("subject")] = properties.subject;
		for (int row = 0; row < ProjectProperties::kRevisionRows; ++row)
		{
			const ProjectProperties::Revision& revision = properties.revisions[std::size_t(row)];
			const QString prefix = QStringLiteral("revision%1.").arg(row + 1);
			fields[prefix + QStringLiteral("index")] = revision.index;
			fields[prefix + QStringLiteral("date")] = revision.date;
			fields[prefix + QStringLiteral("name")] = revision.name;
		}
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
		fields[QStringLiteral("circuit")] = found->circuit;
		for (const auto& [key, text] : properties.fields)
			fields[QStringLiteral("field.") + key] = text;
		for (const auto& [key, text] : found->fields)
			fields[QStringLiteral("field.") + key] = text;
		return fields;
	}
}
