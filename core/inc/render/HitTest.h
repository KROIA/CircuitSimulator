// @file HitTest.h
// @brief Hit testing beside the renderer (05-editor-architecture section 7): element at a point, elements in a
// rectangle, nearest pin, nearest wire point. Tools, tests and automation use the same functions.
// All coordinates are in grid units on the sheet.
#pragma once

#include "model/Project.h"
#include <QPointF>
#include <QRectF>
#include <optional>

namespace CircuitSimulator
{
	struct PinHit
	{
		PinRef pin;
		QPoint position;	// grid point of the pin on the sheet
	};

	struct WirePointHit
	{
		Id wire = 0;
		QPoint position;	// grid point on the wire; a segment end when the segment is not axis-parallel
	};

	struct WireVertexHit
	{
		Id wire = 0;
		int index = 0;		// into the wire's points: 0 and the last are its ends, the others its corners
		QPoint position;	// grid point of the vertex
	};

	// The stand-in box of an instance on the sheet, from its pin extents and the symbol origin (renderer v0).
	// Instances without pins (missing definitions) get a box of 1.6 grid around their origin. A block gets the body
	// of its appearance instead: (0, 0) to blockSize() from its origin, rotated and mirrored with the instance (T-067).
	CIRCUIT_SIMULATOR_API QRectF standInBox(const Project& project, const Instance& instance);

	// The box around the content of a sheet: the stand-in boxes of its instances, the points of its wires, and the
	// boxes of its labels and graphics (T-109); with `elements` not empty only those of them. Null when there is
	// nothing (sheet view fit, copy as image, CLI bench).
	CIRCUIT_SIMULATOR_API QRectF contentBounds(const Project& project, const Definition& block, Id sheet, const std::vector<Id>& elements = {});

	// The box of a label as drawn (T-109): its point, its line, flag or bar, and its text (measured in the schematic
	// font even where the view hides texts).
	CIRCUIT_SIMULATOR_API QRectF labelBounds(const Label& label);
	// The box of a sheet graphic (T-109): the outline of a line, polyline, rect, circle or arc grown by half its line
	// width, a text's box, an image's corners, a group's shapes together. Null for an unknown shape.
	CIRCUIT_SIMULATOR_API QRectF graphicBounds(const Graphic& graphic);

	// The box of an instance on the sheet: the `bounds` of its symbol in `standard` (else IEC), rotated and mirrored
	// with the instance; a fan-out part without one: the bounds of its generated symbol (T-081); else the stand-in box
	// (for a block: its appearance body).
	CIRCUIT_SIMULATOR_API QRectF instanceBounds(const Project& project, const Instance& instance,
												const QString& standard = QStringLiteral("IEC"));

	// A cross-reference text hit (T-111) and the place it refers to.
	struct CrossReferenceHit
	{
		enum class Kind
		{
			Contact,		// a row of a driver's contact mirror: `target` is the contact (follower) instance
			Driver,			// "/1.3" beside a follower: `target` is the driver instance
			PageReference	// "/2.1" beside a page reference: `target` is the partner label
		};

		Kind kind = Kind::Contact;
		Id source = 0;		// the driver, follower or page reference the text is drawn for
		Id target = 0;
		Id sheet = 0;		// the target's sheet in the block
		QPointF point;		// the target's reference point (CrossReferencePlace::point)
		QString location;	// "1.5" (referenceText())
		QString text;		// the text as drawn, e.g. "1.5 13-14", "/1.3"
	};

	// The cross-reference text drawn at `point` on `sheet` (SheetRenderer, in `standard`): a contact mirror row, a
	// follower's driver place or a page-reference partner; the text drawn last wins. nullopt when none is there (also a
	// mirror's lines and glyphs, which refer to no single contact).
	CIRCUIT_SIMULATOR_API std::optional<CrossReferenceHit> crossReferenceAt(const Project& project, const Definition& block, Id sheet,
																			const QPointF& point,
																			const QString& standard = QStringLiteral("IEC"));

	// The topmost element at `point`, in the order the layers are drawn, the last drawn first: a label whose box
	// (labelBounds) contains it (T-109), an instance whose box (instanceBounds) contains it, a wire passing within
	// `tolerance`, else a graphic (T-109): an image or text inside its box, a filled rect, circle or closed polyline
	// inside, any line within `tolerance` of its stroke (an unfilled rect is hit on its edge only, so a drawn frame
	// does not cover the sheet). 0 when there is none.
	CIRCUIT_SIMULATOR_API Id elementAt(const Project& project, const Definition& block, Id sheet, const QPointF& point,
									   double tolerance = 0.3, const QString& standard = QStringLiteral("IEC"));

	// Instances whose box and pins, wires whose points, and labels and graphics whose boxes lie wholly inside `rect`;
	// instances first, then wires, labels and graphics, each in sheet order.
	CIRCUIT_SIMULATOR_API std::vector<Id> elementsIn(const Project& project, const Definition& block, Id sheet, const QRectF& rect,
													 const QString& standard = QStringLiteral("IEC"));

	// The pin nearest to `point` within `maxDistance`; nullopt when there is none.
	CIRCUIT_SIMULATOR_API std::optional<PinHit> nearestPin(const Project& project, const Definition& block, Id sheet,
														   const QPointF& point, double maxDistance = 1.0);

	// The grid point on a wire nearest to `point` within `maxDistance`; nullopt when there is none.
	CIRCUIT_SIMULATOR_API std::optional<WirePointHit> nearestWirePoint(const Definition& block, Id sheet, const QPointF& point,
																	   double maxDistance = 1.0);

	// The wire vertex (a corner or an end, T-093) nearest to `point` within `maxDistance`; on equal distance the wire
	// drawn last wins, as in elementAt. nullopt when there is none.
	CIRCUIT_SIMULATOR_API std::optional<WireVertexHit> wireVertexAt(const Definition& block, Id sheet, const QPointF& point,
																	double maxDistance = 0.3);
}
