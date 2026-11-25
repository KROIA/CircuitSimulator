// @file HitTest.cpp
// @brief Hit testing on symbol bounds, the body of a block drawn from its appearance, the generated symbol of a fan-out,
// or the stand-in box of a part without a symbol; on labels and sheet graphics as drawn (T-109).
#include "render/HitTest.h"
#include "render/AnimationState.h"
#include "CrossReferenceLayout.h"
#include "Geometry.h"
#include "SymbolPainter.h"
#include <QPainterPathStroker>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		// The box of a shape on the sheet (graphicBounds()).
		QRectF shapeBounds(const SymbolShape& shape)
		{
			switch (shape.type)
			{
			case SymbolShape::Type::Text:
				return Painting::uprightTextBox(shape.position, shape.text, shape.anchor, shape.size > 0 ? shape.size : Painting::kShapeTextSize,
												shape.bold ? QFont::Bold : QFont::Normal, shape.angle != 0.0 ? Painting::uprightAngle(shape.angle) : 0.0);
			case SymbolShape::Type::Image:
				return shape.points.size() < 2 ? QRectF() : QRectF(shape.points[0], shape.points[1]).normalized();
			case SymbolShape::Type::Group:
			{
				QRectF bounds;
				for (const SymbolShape& child : shape.shapes)
					bounds |= shapeBounds(child);
				return bounds;
			}
			case SymbolShape::Type::Unknown:
				return QRectF();
			default:
			{
				const QPainterPath outline = Painting::shapeOutline(shape);
				if (outline.isEmpty())
					return QRectF();
				const double half = (shape.width > 0 ? shape.width : Painting::kLineWidth) / 2;
				return outline.boundingRect().adjusted(-half, -half, half, half);
			}
			}
		}

		// Whether a shape is drawn filled (a filled rect, circle or closed polyline).
		bool filled(const SymbolShape& shape)
		{
			return !shape.fill.isEmpty()
				&& (shape.type == SymbolShape::Type::Rect || shape.type == SymbolShape::Type::Circle
					|| (shape.type == SymbolShape::Type::Polyline && shape.closed));
		}

		// The area a shape's line covers, widened by `extra` grid.
		QPainterPath stroke(const SymbolShape& shape, const QPainterPath& path, double extra)
		{
			QPainterPathStroker stroker;
			stroker.setWidth((shape.width > 0 ? shape.width : Painting::kLineWidth) + extra);
			stroker.setCapStyle(Qt::RoundCap);
			stroker.setJoinStyle(Qt::RoundJoin);
			return stroker.createStroke(path);
		}

		// Whether `point` hits a shape (elementAt()).
		bool hitsShape(const SymbolShape& shape, const QPointF& point, double tolerance)
		{
			switch (shape.type)
			{
			case SymbolShape::Type::Text:
			case SymbolShape::Type::Image:
				return shapeBounds(shape).adjusted(-tolerance, -tolerance, tolerance, tolerance).contains(point);
			case SymbolShape::Type::Group:
				return std::any_of(shape.shapes.begin(), shape.shapes.end(), [&](const SymbolShape& child) { return hitsShape(child, point, tolerance); });
			case SymbolShape::Type::Unknown:
				return false;
			default:
			{
				const QPainterPath path = Painting::shapeOutline(shape);
				if (path.isEmpty())
					return false;
				if (filled(shape) && path.contains(point))
					return true;
				return stroke(shape, path, 2 * tolerance).contains(point);
			}
			}
		}

		// Whether the closed boxes `a` and `b` share a point (an edge touching counts; a box may have no width or height).
		bool touches(const QRectF& a, const QRectF& b)
		{
			return a.left() <= b.right() && b.left() <= a.right() && a.top() <= b.bottom() && b.top() <= a.bottom();
		}

		// Whether `rect` touches a shape (elementsIn() crossing, T-170): its stroke, the inside of a filled shape, the
		// box of a text or an image.
		bool shapeTouches(const SymbolShape& shape, const QRectF& rect)
		{
			switch (shape.type)
			{
			case SymbolShape::Type::Text:
			case SymbolShape::Type::Image:
			{
				const QRectF box = shapeBounds(shape);
				return !box.isNull() && touches(box, rect);
			}
			case SymbolShape::Type::Group:
				return std::any_of(shape.shapes.begin(), shape.shapes.end(), [&](const SymbolShape& child) { return shapeTouches(child, rect); });
			case SymbolShape::Type::Unknown:
				return false;
			default:
			{
				const QPainterPath path = Painting::shapeOutline(shape);
				if (path.isEmpty())
					return false;
				if (filled(shape) && path.intersects(rect))
					return true;
				return stroke(shape, path, 0).intersects(rect);
			}
			}
		}

		bool turns(const SymbolShape& shape)
		{
			return std::any_of(shape.rules.begin(), shape.rules.end(), [](const SymbolRule& rule) { return rule.target == SymbolRule::Target::Rotation; });
		}

		// The angles (degrees) the rotation rules of a shape can turn it to, the drawn 0 included (I-042): each state's
		// angle; base + factor * signal over the range of the action the rule reads (an analog action's minimum to
		// maximum, a boolean one 0 to 1). Transitions run between these angles. Nullopt when the angle is not bounded: a
		// rate rule, or a proportional rule on a signal that is no action of the part.
		std::optional<std::pair<double, double>> rotationRange(const SymbolShape& shape, const Definition& definition)
		{
			double low = 0.0;
			double high = 0.0;
			const auto add = [&](double angle)
			{
				low = std::min(low, angle);
				high = std::max(high, angle);
			};
			for (const SymbolRule& rule : shape.rules)
			{
				if (rule.target != SymbolRule::Target::Rotation)
					continue;
				switch (rule.kind)
				{
				case SymbolRule::Kind::State:
					for (const SymbolState& state : rule.states)
						if (const double* angle = std::get_if<double>(&state.value))
							add(*angle);
					break;
				case SymbolRule::Kind::Proportional:
				{
					const double* base = std::get_if<double>(&rule.base);
					const double* factor = std::get_if<double>(&rule.factor);
					const auto action = std::find_if(definition.actions.begin(), definition.actions.end(),
													 [&rule](const ActionDecl& decl) { return decl.key == rule.signal; });
					if (!base || !factor || action == definition.actions.end())
						return std::nullopt;
					const AnalogRange range = action->type == ActionType::Analog ? analogRange(*action) : AnalogRange();
					add(*base + *factor * range.minimum);
					add(*base + *factor * range.maximum);
					break;
				}
				case SymbolRule::Kind::Rate:
					return std::nullopt;
				case SymbolRule::Kind::Unknown:
					break;
				}
			}
			return std::make_pair(low, high);
		}

		// Grows `box` by the arc `point` sweeps around `pivot` from `low` to `high` degrees (as QTransform::rotate()
		// turns, y down), widened by `pad` on every side.
		void addSweep(QRectF& box, const QPointF& point, double pad, const QPointF& pivot, double low, double high)
		{
			const QPointF arm = point - pivot;
			const double radius = std::hypot(arm.x(), arm.y());
			const double start = qRadiansToDegrees(std::atan2(arm.y(), arm.x())) + low;
			const double end = high - low >= 360.0 ? start + 360.0 : start + (high - low);
			std::vector<double> angles{ start, end };
			for (double extreme = std::ceil(start / 90.0) * 90.0; extreme < end; extreme += 90.0)
				angles.push_back(extreme);	// the arc passes an axis: its outermost point there
			const double grow = std::max(pad, 1e-6);	// a QRectF without size unites as nothing
			for (const double angle : angles)
			{
				const double radians = qDegreesToRadians(angle);
				const QPointF at = pivot + radius * QPointF(std::cos(radians), std::sin(radians));
				box |= QRectF(at - QPointF(grow, grow), QSizeF(2 * grow, 2 * grow));
			}
		}

		QRectF rotationSweep(const SymbolShape& shape, const Definition& definition);

		// The points a shape is drawn around, each with the distance its drawing keeps to it (I-042): a line's,
		// polyline's or rect's corners with half the line width, a circle's or arc's centre with its radius (a circle's
		// glow's reach while it may glow), a text's anchor with its box's diagonal (a text stays upright as it moves), an
		// image's corners; a group's shapes, a turning group by the corners of its sweep.
		void drawnPoints(const SymbolShape& shape, const Definition& definition, std::vector<std::pair<QPointF, double>>& points)
		{
			const double half = (shape.width > 0 ? shape.width : Painting::kLineWidth) / 2;
			const auto corners = [&points](const QRectF& box, double pad)
			{
				if (box.isNull())
					return;
				for (const QPointF& corner : { box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight() })
					points.push_back({ corner, pad });
			};
			if (turns(shape))
			{
				corners(rotationSweep(shape, definition), 0.0);
				return;
			}
			switch (shape.type)
			{
			case SymbolShape::Type::Group:
				for (const SymbolShape& child : shape.shapes)
					drawnPoints(child, definition, points);
				break;
			case SymbolShape::Type::Line:
			case SymbolShape::Type::Polyline:
				for (const QPointF& point : shape.points)
					points.push_back({ point, half });
				break;
			case SymbolShape::Type::Rect:
				if (shape.points.size() >= 2)
					corners(QRectF(shape.points[0], shape.points[1]).normalized(), half);
				break;
			case SymbolShape::Type::Circle:
			{
				const bool glows = std::any_of(shape.rules.begin(), shape.rules.end(), [](const SymbolRule& rule) { return rule.target == SymbolRule::Target::Glow; });
				points.push_back({ shape.position, std::max(shape.radius + half, glows ? shape.radius * Painting::kGlowReach : 0.0) });
				break;
			}
			case SymbolShape::Type::Text:
			{
				const QRectF box = shapeBounds(shape);
				points.push_back({ shape.position, std::hypot(box.width(), box.height()) });
				break;
			}
			case SymbolShape::Type::Arc:
				points.push_back({ shape.position, shape.radius + half });	// inside its circle
				break;
			case SymbolShape::Type::Image:
				corners(shapeBounds(shape), 0.0);
				break;
			case SymbolShape::Type::Unknown:
				break;
			}
		}

		// The box, in symbol coordinates, a shape covers while its rotation rules turn it (I-042): every point it is
		// drawn around swept over rotationRange() around the pivot (a group's, else the symbol origin, as SymbolDrawer
		// turns it). A shape without one: the sweeps of the turning groups inside; null when nothing inside turns.
		QRectF rotationSweep(const SymbolShape& shape, const Definition& definition)
		{
			QRectF box;
			if (!turns(shape))
			{
				for (const SymbolShape& child : shape.shapes)
					box |= rotationSweep(child, definition);
				return box;
			}
			const std::optional<std::pair<double, double>> range = rotationRange(shape, definition);
			const double low = range ? range->first : 0.0;
			const double high = range ? range->second : 360.0;
			const QPointF pivot = shape.type == SymbolShape::Type::Group ? shape.pivot : QPointF();
			std::vector<std::pair<QPointF, double>> points;
			if (shape.type == SymbolShape::Type::Group)
				for (const SymbolShape& child : shape.shapes)
					drawnPoints(child, definition, points);
			else
			{
				SymbolShape still = shape;
				still.rules.clear();
				drawnPoints(still, definition, points);
			}
			for (const auto& [point, pad] : points)
				addSweep(box, point, pad, pivot, low, high);
			return box;
		}
	}

	QRectF labelBounds(const Label& label)
	{
		return Painting::labelLook(label).bounds;
	}

	QRectF graphicBounds(const Graphic& graphic)
	{
		return shapeBounds(graphic.shape);
	}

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

		QPointF toSheetVector(const Instance& instance, const QPointF& local)
		{
			return toSheet(instance, local) - QPointF(instance.position);
		}

		QPointF toPartVector(const Instance& instance, const QPointF& sheet)
		{
			QPointF p = sheet;
			for (int turns = ((instance.rotation / 90) % 4 + 4) % 4; turns > 0; --turns)
				p = QPointF(p.y(), -p.x());	// a quarter turn back (counter-clockwise)
			if (instance.mirrored)
				p.setX(-p.x());
			return p;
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
		for (const InstanceLabel& text : instanceLabels(project, block, sheet, project.settings.symbolStandard))
			if (wanted(text.instance) && !text.box.isEmpty())
				bounds |= text.box;
		for (const Wire& wire : shown->wires())
			if (wanted(wire.id()))
				for (const QPoint& p : wire.points)
					bounds |= QRectF(QPointF(p), QSizeF(0.001, 0.001));	// a QRectF without size unites as nothing
		for (const Label& label : shown->labels())
			if (wanted(label.id()))
				bounds |= labelBounds(label);
		for (const Graphic& graphic : shown->graphics())
			if (wanted(graphic.id()))
			{
				const QRectF box = graphicBounds(graphic);
				if (!box.isNull())
					bounds |= box.adjusted(0, 0, 0.001, 0.001);	// a level line has no height
			}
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

	QRectF instanceReach(const Project& project, const Instance& instance, const QString& standard)
	{
		const QRectF bounds = instanceBounds(project, instance, standard);
		const Definition* definition = project.definition(instance.definition);
		const Symbol* symbol = definition ? symbolOf(*definition, standard) : nullptr;
		if (!symbol)
			return bounds;
		QRectF swept;
		for (const SymbolShape& shape : symbol->shapes)
			swept |= rotationSweep(shape, *definition);
		if (swept.isNull())
			return bounds;
		return bounds | QRectF(Geometry::toSheet(instance, swept.topLeft()), Geometry::toSheet(instance, swept.bottomRight())).normalized();
	}

	QRectF symbolDrawingBounds(const Symbol& symbol)
	{
		QRectF bounds;
		for (const SymbolShape& shape : symbol.shapes)
		{
			// A live value text (an instrument's reading, T-178) is a data line under the tag, like a text field
			// (I-044): it is not part of the drawing the tag keeps its gap to.
			if (shape.type == SymbolShape::Type::Text
				&& std::any_of(shape.rules.begin(), shape.rules.end(), [](const SymbolRule& rule) { return rule.target == SymbolRule::Target::Text; }))
				continue;
			const QRectF box = shapeBounds(shape);
			if (!box.isNull())
				bounds |= box;
		}
		return bounds;
	}

	QRectF drawingBounds(const Project& project, const Instance& instance, const QString& standard)
	{
		const Definition* definition = project.definition(instance.definition);
		const Symbol* symbol = definition ? symbolOf(*definition, standard) : nullptr;
		const QRectF local = symbol ? symbolDrawingBounds(*symbol) : QRectF();
		if (local.isNull())
			return instanceBounds(project, instance, standard);
		return QRectF(Geometry::toSheet(instance, local.topLeft()), Geometry::toSheet(instance, local.bottomRight())).normalized();
	}

	std::vector<std::pair<QString, QRectF>> blockSymbolTexts(const Project& project, const Definition& block, const QString& language)
	{
		std::vector<std::pair<QString, QRectF>> texts;
		if (block.kind() != Definition::Kind::Block)
			return texts;
		const Symbol symbol = Painting::blockSymbol(block, pinsOf(project, block), blockSize(project, block), language);
		for (const SymbolShape& shape : symbol.shapes)
			if (shape.type == SymbolShape::Type::Text)
				texts.push_back({ shape.text, shapeBounds(shape) });
		return texts;
	}

	std::optional<CrossReferenceHit> crossReferenceAt(const Project& project, const Definition& block, Id sheet, const QPointF& point,
													  const QString& standard)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const std::shared_ptr<const Painting::CrossReferenceLayout> layout = Painting::crossReferenceLayout(project, block, sheet, standard);
		for (auto it = layout->texts.rbegin(); it != layout->texts.rend(); ++it)
		{
			if (!it->box.contains(point))
				continue;
			CrossReferenceHit hit;
			switch (it->kind)
			{
			case Painting::CrossReferenceText::Kind::MirrorRow:
				hit.kind = CrossReferenceHit::Kind::Contact;
				break;
			case Painting::CrossReferenceText::Kind::Driver:
				hit.kind = CrossReferenceHit::Kind::Driver;
				break;
			case Painting::CrossReferenceText::Kind::Partner:
				hit.kind = CrossReferenceHit::Kind::PageReference;
				break;
			}
			hit.source = it->source;
			hit.target = it->target;
			hit.sheet = it->place.sheet;
			hit.point = it->place.point;
			hit.location = it->place.location;
			hit.text = it->text;
			return hit;
		}
		return std::nullopt;
	}

	Id elementAt(const Project& project, const Definition& block, Id sheet, const QPointF& point, double tolerance, const QString& standard)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const Sheet* s = block.sheet(sheet);
		if (!s)
			return 0;
		for (auto it = s->labels().rbegin(); it != s->labels().rend(); ++it)
			if (Geometry::distance(point, it->position) <= Painting::labelReach(*it) && labelBounds(*it).contains(point))
				return it->id();
		for (auto it = s->instances().rbegin(); it != s->instances().rend(); ++it)
			if (instanceReach(project, *it, standard).contains(point))
				return it->id();
		for (auto it = s->wires().rbegin(); it != s->wires().rend(); ++it)
			for (std::size_t i = 1; i < it->points.size(); ++i)
				if (Geometry::distance(point, Geometry::closestOnSegment(point, it->points[i - 1], it->points[i])) <= tolerance)
					return it->id();
		for (auto it = s->graphics().rbegin(); it != s->graphics().rend(); ++it)
			if (hitsShape(it->shape, point, tolerance))
				return it->id();
		return 0;
	}

	AreaSelection areaSelectionOf(const QPointF& from, const QPointF& to)
	{
		return to.x() < from.x() ? AreaSelection::Crossing : AreaSelection::Window;
	}

	bool segmentTouchesRect(const QPointF& a, const QPointF& b, const QRectF& rect)
	{
		// Liang-Barsky: clip the segment's parameter range [0, 1] by each side of the closed rectangle.
		const QRectF r = rect.normalized();
		const QPointF d = b - a;
		const double p[4] = { -d.x(), d.x(), -d.y(), d.y() };
		const double q[4] = { a.x() - r.left(), r.right() - a.x(), a.y() - r.top(), r.bottom() - a.y() };
		double t0 = 0;
		double t1 = 1;
		for (int side = 0; side < 4; ++side)
		{
			if (p[side] == 0)
			{
				if (q[side] < 0)
					return false;	// parallel to this side and outside it
				continue;
			}
			const double t = q[side] / p[side];
			if (p[side] < 0)
				t0 = std::max(t0, t);
			else
				t1 = std::min(t1, t);
			if (t0 > t1)
				return false;
		}
		return true;
	}

	std::vector<Id> elementsIn(const Project& project, const Definition& block, Id sheet, const QRectF& rect, AreaSelection mode,
							   const QString& standard)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		std::vector<Id> found;
		const Sheet* s = block.sheet(sheet);
		if (!s)
			return found;
		const bool crossing = mode == AreaSelection::Crossing;
		std::vector<InstanceLabel> texts;
		if (crossing)
			texts = instanceLabels(project, block, sheet, standard);
		for (const Instance& instance : s->instances())
		{
			const QRectF box = instanceBounds(project, instance, standard);
			bool inside = rect.contains(box);
			bool touched = crossing && touches(instanceReach(project, instance, standard), rect);
			if (const Definition* definition = project.definition(instance.definition))
				for (const PinDecl& pin : pinsOf(project, *definition))
				{
					const bool in = rect.contains(QPointF(instance.pinPosition(pin)));
					inside = inside && in;
					touched = touched || (crossing && in);
				}
			if (crossing && !touched)
				touched = std::any_of(texts.begin(), texts.end(), [&](const InstanceLabel& text) {
					return text.instance == instance.id() && !text.box.isNull() && touches(text.box, rect);
				});
			if (inside || touched)
				found.push_back(instance.id());
		}
		for (const Wire& wire : s->wires())
		{
			if (wire.points.empty())
				continue;
			bool taken = std::all_of(wire.points.begin(), wire.points.end(), [&rect](const QPoint& p) { return rect.contains(QPointF(p)); });
			for (std::size_t i = 1; crossing && !taken && i < wire.points.size(); ++i)
				taken = segmentTouchesRect(wire.points[i - 1], wire.points[i], rect);
			if (taken)
				found.push_back(wire.id());
		}
		std::shared_ptr<const Painting::CrossReferenceLayout> references;
		if (crossing)
			references = Painting::crossReferenceLayout(project, block, sheet, standard);
		for (const Label& label : s->labels())
		{
			const QRectF box = labelBounds(label);
			bool taken = rect.contains(box);
			if (crossing && !taken)
				taken = touches(box, rect)
					|| std::any_of(references->texts.begin(), references->texts.end(), [&](const Painting::CrossReferenceText& text) {
						   return text.kind == Painting::CrossReferenceText::Kind::Partner && text.source == label.id() && touches(text.box, rect);
					   });
			if (taken)
				found.push_back(label.id());
		}
		for (const Graphic& graphic : s->graphics())
		{
			const QRectF box = graphicBounds(graphic);
			if (box.isNull())
				continue;
			if ((rect.contains(box.topLeft()) && rect.contains(box.bottomRight()))	// a level line has no height
				|| (crossing && shapeTouches(graphic.shape, rect)))
				found.push_back(graphic.id());
		}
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
