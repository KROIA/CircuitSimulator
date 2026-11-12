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
		// The point of segment a-b nearest to `point`.
		QPointF closestOnSegment(const QPointF& point, const QPointF& a, const QPointF& b);
		double distance(const QPointF& a, const QPointF& b);
	}
}
