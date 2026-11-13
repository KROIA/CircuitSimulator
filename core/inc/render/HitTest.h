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

	// The box around the content of a sheet: the stand-in boxes of its instances and the points of its wires; with
	// `elements` not empty only those of them. Null when there is nothing (sheet view fit, copy as image, CLI bench).
	CIRCUIT_SIMULATOR_API QRectF contentBounds(const Project& project, const Definition& block, Id sheet, const std::vector<Id>& elements = {});

	// The box of an instance on the sheet: the `bounds` of its symbol in `standard` (else IEC), rotated and mirrored
	// with the instance; a fan-out part without one: the bounds of its generated symbol (T-081); else the stand-in box
	// (for a block: its appearance body).
	CIRCUIT_SIMULATOR_API QRectF instanceBounds(const Project& project, const Instance& instance,
												const QString& standard = QStringLiteral("IEC"));

	// The topmost element at `point`: an instance whose box (instanceBounds) contains it (last drawn first), else a
	// wire passing within `tolerance`. 0 when there is none.
	CIRCUIT_SIMULATOR_API Id elementAt(const Project& project, const Definition& block, Id sheet, const QPointF& point,
									   double tolerance = 0.3, const QString& standard = QStringLiteral("IEC"));

	// Instances whose box and pins, and wires whose points, lie wholly inside `rect`; instances first, in sheet order.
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
