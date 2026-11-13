// @file HitTest.cpp
// @brief Hit testing on symbol bounds, the body of a block drawn from its appearance, the generated symbol of a fan-out,
// or the stand-in box of a part without a symbol.
#include "render/HitTest.h"
#include "render/AnimationState.h"
#include "Geometry.h"
#include "SymbolPainter.h"
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace Geometry
	{
		QPointF toSheet(const Instance& instance, const QPointF& local)
		{
			QPointF p = local;
			if (instance.mirrored)
				p.setX(-p.x());
			for (int turns = ((instance.rotation / 90) % 4 + 4) % 4; turns > 0; --turns)
				p = QPointF(-p.y(), p.x());
			return QPointF(instance.position) + p;
		}

		QPointF closestOnSegment(const QPointF& point, const QPointF& a, const QPointF& b)
		{
			const QPointF d = b - a;
			const double length2 = QPointF::dotProduct(d, d);
			const double t = length2 > 0 ? std::clamp(QPointF::dotProduct(point - a, d) / length2, 0.0, 1.0) : 0.0;
			return a + t * d;
		}

		double distance(const QPointF& a, const QPointF& b)
		{
			return std::hypot(a.x() - b.x(), a.y() - b.y());
		}
	}

	QRectF standInBox(const Project& project, const Instance& instance)
	{
		const Definition* definition = project.definition(instance.definition);
		// A block: its body from the appearance (T-067).
		if (definition && definition->kind() == Definition::Kind::Block)
		{
			const QSize size = blockSize(project, *definition);
			return QRectF(Geometry::toSheet(instance, QPointF(0, 0)), Geometry::toSheet(instance, QPointF(size.width(), size.height()))).normalized();
		}
		const std::vector<PinDecl> pins = definition ? pinsOf(project, *definition) : std::vector<PinDecl>();

		// Per axis: the extent of the pins and the origin, pulled in by one grid (the lead) on each side a pin sits on,
		// at least 1.6 grid wide.
		double lo[2];
		double hi[2];
		for (int axis = 0; axis < 2; ++axis)
		{
			auto coordinate = [axis](const QPoint& p) { return axis == 0 ? p.x() : p.y(); };
			int low = 0;
			int high = 0;
			for (const PinDecl& pin : pins)
			{
				low = std::min(low, coordinate(pin.position));
				high = std::max(high, coordinate(pin.position));
			}
			const bool pinAtLow = std::any_of(pins.begin(), pins.end(), [&](const PinDecl& pin) { return coordinate(pin.position) == low; });
			const bool pinAtHigh = std::any_of(pins.begin(), pins.end(), [&](const PinDecl& pin) { return coordinate(pin.position) == high; });
			lo[axis] = low + (pinAtLow ? 1.0 : 0.0);
			hi[axis] = high - (pinAtHigh ? 1.0 : 0.0);
			if (hi[axis] - lo[axis] < 1.6)
			{
				const double middle = (lo[axis] + hi[axis]) / 2;
				lo[axis] = middle - 0.8;
				hi[axis] = middle + 0.8;
			}
		}
		return QRectF(Geometry::toSheet(instance, QPointF(lo[0], lo[1])), Geometry::toSheet(instance, QPointF(hi[0], hi[1]))).normalized();
	}

	QRectF contentBounds(const Project& project, const Definition& block, Id sheet, const std::vector<Id>& elements)
	{
		QRectF bounds;
		const Sheet* shown = block.sheet(sheet);
		if (!shown)
			return bounds;
		const auto wanted = [&elements](Id id) { return elements.empty() || std::find(elements.begin(), elements.end(), id) != elements.end(); };
		for (const Instance& instance : shown->instances())
			if (wanted(instance.id()))
				bounds |= standInBox(project, instance);
		for (const Wire& wire : shown->wires())
			if (wanted(wire.id()))
				for (const QPoint& p : wire.points)
					bounds |= QRectF(QPointF(p), QSizeF(0.001, 0.001));	// a QRectF without size unites as nothing
		return bounds;
	}

	QRectF instanceBounds(const Project& project, const Instance& instance, const QString& standard)
	{
		const Definition* definition = project.definition(instance.definition);
		const Symbol* symbol = definition ? symbolOf(*definition, standard) : nullptr;
		if (!symbol && definition && Painting::isFanOut(*definition))	// the generated fan-out symbol (T-081)
		{
			const QRectF bounds = Painting::fanOutSymbol(pinsOf(project, *definition), 0).bounds;
			return QRectF(Geometry::toSheet(instance, bounds.topLeft()), Geometry::toSheet(instance, bounds.bottomRight())).normalized();
		}
		if (!symbol)
			return standInBox(project, instance);
		return QRectF(Geometry::toSheet(instance, symbol->bounds.topLeft()), Geometry::toSheet(instance, symbol->bounds.bottomRight()))
			.normalized();
	}

	Id elementAt(const Project& project, const Definition& block, Id sheet, const QPointF& point, double tolerance, const QString& standard)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Sheet* s = block.sheet(sheet);
		if (!s)
			return 0;
		for (auto it = s->instances().rbegin(); it != s->instances().rend(); ++it)
			if (instanceBounds(project, *it, standard).contains(point))
				return it->id();
		for (auto it = s->wires().rbegin(); it != s->wires().rend(); ++it)
			for (std::size_t i = 1; i < it->points.size(); ++i)
				if (Geometry::distance(point, Geometry::closestOnSegment(point, it->points[i - 1], it->points[i])) <= tolerance)
					return it->id();
		return 0;
	}

	std::vector<Id> elementsIn(const Project& project, const Definition& block, Id sheet, const QRectF& rect, const QString& standard)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		std::vector<Id> found;
		const Sheet* s = block.sheet(sheet);
		if (!s)
			return found;
		for (const Instance& instance : s->instances())
		{
			bool inside = rect.contains(instanceBounds(project, instance, standard));
			if (const Definition* definition = project.definition(instance.definition))
				for (const PinDecl& pin : pinsOf(project, *definition))
					inside = inside && rect.contains(QPointF(instance.pinPosition(pin)));
			if (inside)
				found.push_back(instance.id());
		}
		for (const Wire& wire : s->wires())
			if (!wire.points.empty()
				&& std::all_of(wire.points.begin(), wire.points.end(), [&rect](const QPoint& p) { return rect.contains(QPointF(p)); }))
				found.push_back(wire.id());
		return found;
	}

	std::optional<PinHit> nearestPin(const Project& project, const Definition& block, Id sheet, const QPointF& point, double maxDistance)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Sheet* s = block.sheet(sheet);
		if (!s)
			return std::nullopt;
		std::optional<PinHit> best;
		double bestDistance = 0;
		for (const Instance& instance : s->instances())
		{
			const Definition* definition = project.definition(instance.definition);
			if (!definition)
				continue;
			for (const PinDecl& pin : pinsOf(project, *definition))
			{
				const QPoint position = instance.pinPosition(pin);
				const double d = Geometry::distance(point, position);
				if (d <= maxDistance && (!best || d < bestDistance))
				{
					bestDistance = d;
					best = PinHit{ { instance.id(), pin.id() }, position };
				}
			}
		}
		return best;
	}

	std::optional<WirePointHit> nearestWirePoint(const Definition& block, Id sheet, const QPointF& point, double maxDistance)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Sheet* s = block.sheet(sheet);
		if (!s)
			return std::nullopt;
		std::optional<WirePointHit> best;
		double bestDistance = 0;
		for (const Wire& wire : s->wires())
		{
			for (std::size_t i = 1; i < wire.points.size(); ++i)
			{
				const QPoint a = wire.points[i - 1];
				const QPoint b = wire.points[i];
				const QPointF closest = Geometry::closestOnSegment(point, a, b);
				QPoint candidate;
				if (a.x() == b.x() || a.y() == b.y())
					candidate = closest.toPoint();	// rounds along the segment, stays between its integer ends
				else
					candidate = Geometry::distance(closest, a) <= Geometry::distance(closest, b) ? a : b;
				const double d = Geometry::distance(point, candidate);
				if (d <= maxDistance && (!best || d < bestDistance))
				{
					bestDistance = d;
					best = WirePointHit{ wire.id(), candidate };
				}
			}
		}
		return best;
	}

	std::optional<WireVertexHit> wireVertexAt(const Definition& block, Id sheet, const QPointF& point, double maxDistance)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Sheet* s = block.sheet(sheet);
		if (!s)
			return std::nullopt;
		std::optional<WireVertexHit> best;
		double bestDistance = 0;
		for (const Wire& wire : s->wires())
			for (std::size_t k = 0; k < wire.points.size(); ++k)
			{
				const double d = Geometry::distance(point, wire.points[k]);
				if (d <= maxDistance && (!best || d <= bestDistance))
				{
					bestDistance = d;
					best = WireVertexHit{ wire.id(), int(k), wire.points[k] };
				}
			}
		return best;
	}
}
