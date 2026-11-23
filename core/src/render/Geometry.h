// @file Geometry.h
// @brief Internal geometry helpers shared by the renderer and hit testing (grid units).
#pragma once

#include "model/Definition.h"
#include <QPointF>

namespace CircuitSimulator
{
	namespace Geometry
	{
		// A point in symbol coordinates on the sheet: mirrored, rotated and moved like Instance::pinPosition.
		QPointF toSheet(const Instance& instance, const QPointF& local);
		// A vector in symbol coordinates on the sheet: mirrored and turned like the part, not moved (a label offset, T-134).
		QPointF toSheetVector(const Instance& instance, const QPointF& local);
		// The inverse: a vector on the sheet in the part's own (unturned, unmirrored) frame.
		QPointF toPartVector(const Instance& instance, const QPointF& sheet);
		// The point of segment a-b nearest to `point`.
		QPointF closestOnSegment(const QPointF& point, const QPointF& a, const QPointF& b);
		double distance(const QPointF& a, const QPointF& b);
	}
}
