// @file SheetFormat.h
// @brief Sheet formats (T-100, D-045 Q2/Q3, D-046): paper sizes, the frame with its zones, the title block layouts
// (T-218: none, compact strips, ISO 7200-like block), zone references and the title-block field texts. Geometry only;
// drawing is T-104.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include <QChar>
#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QUuid>
#include <map>
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	// Paper layout constants in mm (frame, ISO 7200-like title block, compact strips).
	namespace SheetFormatMm
	{
		// Paper edge to frame on every side; the zone labels sit in it. T-218 (Review 3 item 4): the left side was a
		// 20 mm ISO 5457 filing margin, which showed more paper left of the frame than on the other sides.
		constexpr double kMargin = 10.0;
		constexpr double kTitleBlockWidth = 180.0;	// ISO: at most the frame's width
		constexpr double kTitleBlockHeight = 40.0;
		constexpr double kStripHeight = 20.0;		// compact: the bottom strip, the frame's full width
		constexpr double kHeaderStripHeight = 10.0;	// compact: the optional header strip at the top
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
		TitleBlockStyle style = TitleBlockStyle::Iso;
		QRectF paper;		// the trimmed sheet; A3 landscape at 2.5 mm: 168 x 118.8
		QRectF frame;		// the frame line
		// The drawing area inside the frame (T-218), divided into the zones: the frame without the compact strips (they
		// span its full width); with ISO or no title block the whole frame (the ISO block sits in its corner).
		QRectF drawing;
		// Iso: the bottom-right corner of the frame, kTitleBlockWidth (at most the frame width) x kTitleBlockHeight.
		// Compact: the bottom strip, the frame's width x kStripHeight. None: empty.
		QRectF titleBlock;
		QRectF headerStrip;	// compact with the header strip: the top of the frame, its width x kHeaderStripHeight; else empty

		bool hasPaper() const { return !paper.isEmpty(); }
	};

	CIRCUIT_SIMULATOR_API SheetLayout sheetLayout(const QString& format, double gridMm, TitleBlockStyle style = TitleBlockStyle::Iso,
												  bool headerStrip = false);
	// The title block layout of `sheet`: its override, else the project's (T-218).
	CIRCUIT_SIMULATOR_API TitleBlockStyle titleBlockStyle(const Project& project, const Sheet& sheet);
	// The layout of `sheet` with the project's gridMm and title block layout (titleBlockStyle, headerStrip).
	CIRCUIT_SIMULATOR_API SheetLayout sheetLayout(const Project& project, const Sheet& sheet);
	// The layout of sheet `sheet` of `block` as above; a `none` layout when there is no such sheet.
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

	// The zone of a point in grid units. With paper the drawing area is divided into kZoneColumns x kZoneRows equal
	// zones; a point on a zone border belongs to the zone right of / below it (the last column and row include their far
	// edge); `inside` is whether the drawing area contains the point. A `none` layout uses kNoneZoneSize zones from (0, 0)
	// and is always `inside`.
	CIRCUIT_SIMULATOR_API Zone zoneOf(const SheetLayout& layout, const QPointF& point);
	// The rectangle of zone (column, row) in grid units: a drawing-area zone, or a kNoneZoneSize square for `none`.
	CIRCUIT_SIMULATOR_API QRectF zoneRect(const SheetLayout& layout, int column, int row);

	// The drawing area (T-136): SheetLayout::drawing, its edges included (as zoneOf's `inside`): the inside of the frame
	// without the compact title block strips (T-218). Edits may not put an element outside it (Transaction::outsideFrame)
	// and interactive tools keep inside it. A `none` layout has none (nullopt).
	CIRCUIT_SIMULATOR_API std::optional<QRectF> drawingArea(const SheetLayout& layout);
	// The same for sheet `sheet` of `block` with the project's gridMm (nullopt for a `none` sheet or no such sheet).
	CIRCUIT_SIMULATOR_API std::optional<QRectF> drawingArea(const Project& project, const QUuid& block, Id sheet);
	// The part of the drawing area above the title block (I-033): its full width from its top down to the title block's
	// top (the drawing area itself without an ISO block). nullopt for a `none` layout.
	CIRCUIT_SIMULATOR_API std::optional<QRectF> areaAboveTitleBlock(const SheetLayout& layout);
	// The grid point of `area` nearest to `point` (a point inside stays). Points are whole grid units, so the result is
	// rounded inwards at a frame edge that is not on the grid.
	CIRCUIT_SIMULATOR_API QPoint clampToArea(const QRectF& area, const QPoint& point);

	// The points of an element of `sheet` that must lie inside the frame (erc.outsideFrame, T-108; edits, T-136): an
	// instance's origin and pins (pinsOf with the definitions of `project`), a wire's points, a label's point, a
	// graphic's points (a circle's, arc's or text's position; a group's shapes). Empty for an id the sheet lacks.
	CIRCUIT_SIMULATOR_API std::vector<QPointF> framePoints(const Project& project, const Sheet& sheet, Id element);
	// How far `points` reach outside `area`: the largest distance of one of them beyond an edge (per axis, the larger
	// one); 0 when all lie inside.
	CIRCUIT_SIMULATOR_API double overshoot(const QRectF& area, const std::vector<QPointF>& points);
	// The bounding rectangle of framePoints of `elements` of `sheet` (ids the sheet lacks are skipped); nullopt when there
	// are none.
	CIRCUIT_SIMULATOR_API std::optional<QRectF> framePointBounds(const Project& project, const Sheet& sheet, const std::vector<Id>& elements);
	// The offset nearest to `offset` that keeps `bounds` (grid units) inside `area` (T-136, interactive moves): per
	// axis it is limited so that no edge of `bounds` crosses the edge of `area` it is inside of. Offset 0 is always
	// allowed, so bounds already beyond an edge (an older file) may stay or move inwards, never further out. With
	// `pushInside` such bounds are pushed inside instead (a turn at the edge of elements that were inside); bounds
	// larger than the area keep their top-left inside.
	CIRCUIT_SIMULATOR_API QPoint clampOffset(const QRectF& area, const QRectF& bounds, const QPoint& offset, bool pushInside = false);

	// The location text of a zone on sheet number `sheetNumber` (1-based, sheetNumberOf), EPLAN style without the row
	// letter (D-045 Q2): "2.4". Cross-reference texts put a `/` in front.
	CIRCUIT_SIMULATOR_API QString referenceText(int sheetNumber, const Zone& zone);

	// 1-based position of sheet `sheet` in the sheet list of `block` (every kind counts); 0 when it has none.
	CIRCUIT_SIMULATOR_API int sheetNumberOf(const Definition& block, Id sheet);

	// The title-block texts of sheet `sheet` of `block`, key -> text; every key below is present (empty when unset), so
	// a renderer can lay out a fixed set. Empty when the block or sheet does not exist.
	//   title, author, company, customer, drawingNumber, documentRevision, plant, location, checkedBy: project properties
	//   address, plantSection, project, topic, subject: project properties (T-218)
	//   revision1.index, revision1.date, revision1.name, ... revision3.*: the project's revision table (T-218)
	//   date: the date of properties.modified in local time, ISO "yyyy-MM-dd"; empty when never saved
	//   definition: the block's name in `language` (else English)
	//   sheetName, sheetNumber ("2"), sheetCount ("3", the sheets of the block), sheet ("2 / 3")
	//   sheetFunction, sheetLocation: the sheet's IEC 81346 aspects without their sign
	//   circuit: the sheet's circuit (T-218)
	//   field.<key>: every custom field of the project and of the sheet; a sheet field wins over a project field of
	//     the same key
	CIRCUIT_SIMULATOR_API std::map<QString, QString> titleBlockFields(const Project& project, const QUuid& block, Id sheet,
																	   const QString& language = QStringLiteral("en"));
}
