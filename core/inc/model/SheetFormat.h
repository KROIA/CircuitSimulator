// @file SheetFormat.h
// @brief Sheet formats (T-100, D-045 Q2/Q3, D-046): paper sizes, the ISO 5457-like frame with its zones, the ISO
// 7200-like title block rectangle, zone references and the title-block field texts. Geometry only; drawing is T-104.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include <QChar>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QUuid>
#include <map>
#include <optional>

namespace CircuitSimulator
{
	// Paper layout constants in mm (ISO 5457-like frame, ISO 7200-like title block).
	namespace SheetFormatMm
	{
		constexpr double kFilingMargin = 20.0;	// left: paper edge to frame
		constexpr double kMargin = 10.0;		// top, right, bottom: paper edge to frame; the zone labels sit in it
		constexpr double kTitleBlockWidth = 180.0;	// at most the frame's width
		constexpr double kTitleBlockHeight = 40.0;
	}

	constexpr int kZoneColumns = 10;	// numbered 1..10 from the left
	constexpr int kZoneRows = 6;		// lettered A..F from the top
	// Zone size of a `none` sheet in grid units (no paper, so independent of gridMm): about one A3-landscape column
	// at 2.5 mm. Columns count from x = 0 to the right (1, 2, ...; points left of 0 are column 1, no upper limit), rows
	// from y = 0 downwards (A..F, clamped to A and F), so cross-references work on sheets without a format.
	constexpr double kNoneZoneSize = 16.0;

	// Paper size of a format in mm (width x height as placed; landscape is wider than high); nullopt for `none` and a
	// text that is not isSheetFormat(). A0 841 x 1189, A1 594 x 841, A2 420 x 594, A3 297 x 420, A4 210 x 297.
	CIRCUIT_SIMULATOR_API std::optional<QSizeF> paperSizeMm(const QString& format);

	// The layout of a sheet format in grid units (mm / gridMm), y downwards, the paper's top-left corner at (0, 0).
	// `none` (or an unknown text) has empty rectangles.
	struct SheetLayout
	{
		QString format = QStringLiteral("none");
		double gridMm = 2.5;
		QRectF paper;		// the trimmed sheet; A3 landscape at 2.5 mm: 168 x 118.8
		QRectF frame;		// the frame line; inside it is the drawing area, divided into the zones
		QRectF titleBlock;	// bottom-right corner of the frame, kTitleBlockWidth (at most the frame width) x kTitleBlockHeight

		bool hasPaper() const { return !paper.isEmpty(); }
	};

	CIRCUIT_SIMULATOR_API SheetLayout sheetLayout(const QString& format, double gridMm);
	// The layout of sheet `sheet` of `block` with the project's gridMm; a `none` layout when there is no such sheet.
	CIRCUIT_SIMULATOR_API SheetLayout sheetLayout(const Project& project, const QUuid& block, Id sheet);

	// A zone of the drawing area: column 1..kZoneColumns (a `none` sheet: 1 and up), row 0..kZoneRows-1 (A..F).
	struct Zone
	{
		int column = 1;
		int row = 0;
		bool inside = true;	// false when the point lies outside the frame (the zone is then the nearest one)

		QChar rowLetter() const { return QChar(QLatin1Char('A').unicode() + row); }
		bool operator==(const Zone& other) const { return column == other.column && row == other.row && inside == other.inside; }
	};

	// The zone of a point in grid units. With paper the frame is divided into kZoneColumns x kZoneRows equal zones; a
	// point on a zone border belongs to the zone right of / below it (the last column and row include their far edge).
	// A `none` layout uses kNoneZoneSize zones from (0, 0) and is always `inside`.
	CIRCUIT_SIMULATOR_API Zone zoneOf(const SheetLayout& layout, const QPointF& point);
	// The rectangle of zone (column, row) in grid units: a frame zone, or a kNoneZoneSize square for `none`.
	CIRCUIT_SIMULATOR_API QRectF zoneRect(const SheetLayout& layout, int column, int row);

	// The location text of a zone on sheet number `sheetNumber` (1-based, sheetNumberOf), EPLAN style without the row
	// letter (D-045 Q2): "2.4". Cross-reference texts put a `/` in front.
	CIRCUIT_SIMULATOR_API QString referenceText(int sheetNumber, const Zone& zone);

	// 1-based position of sheet `sheet` in the sheet list of `block` (every kind counts); 0 when it has none.
	CIRCUIT_SIMULATOR_API int sheetNumberOf(const Definition& block, Id sheet);

	// The title-block texts of sheet `sheet` of `block`, key -> text; every key below is present (empty when unset), so
	// a renderer can lay out a fixed set. Empty when the block or sheet does not exist.
	//   title, author, company, customer, drawingNumber, documentRevision, plant, location, checkedBy: project properties
	//   date: the date of properties.modified in local time, ISO "yyyy-MM-dd"; empty when never saved
	//   definition: the block's name in `language` (else English)
	//   sheetName, sheetNumber ("2"), sheetCount ("3", the sheets of the block), sheet ("2 / 3")
	//   sheetFunction, sheetLocation: the sheet's IEC 81346 aspects without their sign
	//   field.<key>: every custom field of the project and of the sheet; a sheet field wins over a project field of
	//     the same key
	CIRCUIT_SIMULATOR_API std::map<QString, QString> titleBlockFields(const Project& project, const QUuid& block, Id sheet,
																	   const QString& language = QStringLiteral("en"));
}
