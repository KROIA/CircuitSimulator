// @file BlockOperations.cpp
// @brief Create a block from a selection and dissolve a block instance (T-076).
//
// Both edits keep the connectivity of the sheet. They build the result on a scratch copy of the block, check it against
// the nets before (each net of the result joins items of one net before only, and with `complete` each net before is
// one net again) and try the next position when a new pin or wire touches a foreign net.
#include "edit/BlockOperations.h"
#include "edit/Operations.h"
#include "model/Keys.h"
#include "model/SheetFormat.h"
#include "model/Wires.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		using Points = std::vector<QPoint>;

		constexpr int kSearchRadius = 4;	// grid steps the search for a position moves away from the first choice
		constexpr int kFreeRadius = 12;		// the same for a free position (I-031)
		constexpr int kFreeTries = 48;		// free positions tried at most before the plain search
		constexpr double kClearance = 0.05;	// a route keeps out of a part's box shrunk by this
		constexpr int kBodyMinSide = 4;		// a generated block's body: the smallest side (as the automatic layout)
		constexpr int kBodyPitch = 2;		// grid steps between its pins
		constexpr double kTitleGlyph = 0.35;	// grid steps per character of its bold title, an estimate
		constexpr double kTitleMargin = 0.25;	// grid steps between the title and the body edge
		constexpr double kBodyGap = 0.25;	// grid steps a free body keeps from parts and their texts

		// p lies on the segment a-b (end points included), as in the model's connectivity (rule 1).
		bool onSegment(const QPoint& p, const QPoint& a, const QPoint& b)
		{
			const qint64 cross = qint64(p.x() - a.x()) * (b.y() - a.y()) - qint64(p.y() - a.y()) * (b.x() - a.x());
			return cross == 0 && p.x() >= std::min(a.x(), b.x()) && p.x() <= std::max(a.x(), b.x()) && p.y() >= std::min(a.y(), b.y())
				&& p.y() <= std::max(a.y(), b.y());
		}

		bool onWire(const QPoint& p, const Points& points)
		{
			if (points.size() == 1)
				return points.front() == p;
			for (std::size_t k = 1; k < points.size(); ++k)
				if (onSegment(p, points[k - 1], points[k]))
					return true;
			return false;
		}

		// Tag letter plus the lowest number no device of the block uses.
		QString freeTag(const Definition& block, const QString& letters)
		{
			for (int number = 1;; ++number)
			{
				const QString tag = letters + QString::number(number);
				if (std::none_of(block.devices().begin(), block.devices().end(),
								 [&tag](const Device& d) { return d.tag.compare(tag, Qt::CaseInsensitive) == 0; }))
					return tag;
			}
		}

		bool tagUsed(const Definition& block, const QString& tag)
		{
			return std::any_of(block.devices().begin(), block.devices().end(), [&tag](const Device& d) { return d.tag.compare(tag, Qt::CaseInsensitive) == 0; });
		}

		bool isPort(const Definition* definition)
		{
			return definition && definition->kind() == Definition::Kind::Part && definition->behaviour == Keys::kPort;
		}

		// A label of a known kind: its point connects and its name joins (Definition::nets).
		bool connects(const Label& label)
		{
			return label.kind != Label::Kind::Unknown;
		}

		// Every point of a shape, its children included, moved by `offset`.
		void shiftShape(SymbolShape& shape, const QPoint& offset)
		{
			const QPointF by(offset);
			for (QPointF& point : shape.points)
				point += by;
			shape.position += by;
			shape.pivot += by;
			for (SymbolShape& child : shape.shapes)
				shiftShape(child, offset);
		}

		// Lets the image shapes of `shape` show resources of `target` as pasteFragment does: a resource of `from` is
		// reused when `target` has one of that id with the same type and bytes, else copied (under the lowest free
		// "image<n>" when the id is taken). `mapped` holds the ids already handled (resource of `from` -> of `target`).
		void carryImages(SymbolShape& shape, const Definition& from, Definition& target, std::map<QString, QString>& mapped)
		{
			if (shape.type == SymbolShape::Type::Image && !shape.resource.isEmpty())
			{
				auto known = mapped.find(shape.resource);
				if (known == mapped.end())
				{
					QString id = shape.resource;
					const auto source = std::find_if(from.resources.begin(), from.resources.end(), [&id](const Resource& r) { return r.id == id; });
					if (source != from.resources.end())
					{
						const auto inTarget = [&target](const QString& candidate) {
							return std::find_if(target.resources.begin(), target.resources.end(), [&candidate](const Resource& r) { return r.id == candidate; });
						};
						const auto same = inTarget(id);
						if (same == target.resources.end() || same->type != source->type || same->data != source->data)
						{
							for (int number = 1; inTarget(id) != target.resources.end(); ++number)
								id = QStringLiteral("image%1").arg(number);
							Resource copy = *source;
							copy.id = id;
							target.resources.push_back(copy);
						}
					}
					known = mapped.emplace(shape.resource, id).first;
				}
				shape.resource = known->second;
			}
			for (SymbolShape& child : shape.shapes)
				carryImages(child, from, target, mapped);
		}

		// The pins of the instances of a sheet with their grid points.
		std::vector<std::pair<PinRef, QPoint>> sheetPins(const Project& project, const Sheet& sheet)
		{
			std::vector<std::pair<PinRef, QPoint>> pins;
			for (const Instance& instance : sheet.instances())
				if (const Definition* definition = project.definition(instance.definition))
					for (const PinDecl& pin : pinsOf(project, *definition))
						pins.push_back({ PinRef{ instance.id(), pin.id() }, instance.pinPosition(pin) });
			return pins;
		}

		// The nets of one sheet of `block`: each net of the block cut down to the pins, wires and labels of that sheet (a
		// net that labels join across sheets keeps only its part here).
		std::vector<Net> sheetNets(const Project& project, const Definition& block, Id sheet)
		{
			std::set<Id> here;
			if (const Sheet* s = block.sheet(sheet))
			{
				for (const Instance& instance : s->instances())
					here.insert(instance.id());
				for (const Wire& wire : s->wires())
					here.insert(wire.id());
				for (const Label& label : s->labels())
					here.insert(label.id());
			}
			std::vector<Net> result;
			for (const Net& net : block.nets(project))
			{
				Net part;
				for (const PinRef& pin : net.pins)
					if (here.count(pin.instance))
						part.pins.push_back(pin);
				for (Id wire : net.wires)
					if (here.count(wire))
						part.wires.push_back(wire);
				for (Id label : net.labels)
					if (here.count(label))
						part.labels.push_back(label);
				if (!part.pins.empty() || !part.wires.empty() || !part.labels.empty())
					result.push_back(std::move(part));
			}
			return result;
		}

		// The net each pin, wire and label is meant to belong to (an index); items without one are not checked.
		struct Groups
		{
			std::map<PinRef, int> pins;
			std::map<Id, int> wires;
			std::map<Id, int> labels;
		};

		// No net of the sheet joins items of two groups; with `complete`, the items of each group are also one net.
		bool keepsGroups(const Project& project, const Definition& block, Id sheet, const Groups& groups, bool complete)
		{
			std::map<int, std::size_t> netOfGroup;
			const std::vector<Net> nets = sheetNets(project, block, sheet);
			for (std::size_t n = 0; n < nets.size(); ++n)
			{
				std::set<int> found;
				for (const PinRef& pin : nets[n].pins)
					if (const auto it = groups.pins.find(pin); it != groups.pins.end())
						found.insert(it->second);
				for (Id wire : nets[n].wires)
					if (const auto it = groups.wires.find(wire); it != groups.wires.end())
						found.insert(it->second);
				for (Id label : nets[n].labels)
					if (const auto it = groups.labels.find(label); it != groups.labels.end())
						found.insert(it->second);
				if (found.size() > 1)
					return false;
				if (complete && found.size() == 1)
				{
					const auto [it, isNew] = netOfGroup.emplace(*found.begin(), n);
					if (!isNew && it->second != n)
						return false;
				}
			}
			return true;
		}

		// Two pins share a net on the sheet.
		bool joined(const Project& project, const Definition& block, Id sheet, const PinRef& a, const PinRef& b)
		{
			for (const Net& net : sheetNets(project, block, sheet))
				if (std::find(net.pins.begin(), net.pins.end(), a) != net.pins.end())
					return std::find(net.pins.begin(), net.pins.end(), b) != net.pins.end();
			return false;
		}

		// Drops repeated points and corners the wire runs straight through.
		void tidy(Points& points)
		{
			points.erase(std::unique(points.begin(), points.end()), points.end());
			for (std::size_t k = 1; k + 1 < points.size();)
			{
				if (onSegment(points[k], points[k - 1], points[k + 1]))
					points.erase(points.begin() + std::ptrdiff_t(k));
				else
					++k;
			}
		}

		// Orthogonal routes from `from` to `to`: straight, the two L shapes, then the L shapes after one and two grid
		// steps in the direction `leave` (none when it is null).
		std::vector<Points> routes(const QPoint& from, const QPoint& to, const QPoint& leave)
		{
			std::vector<Points> result;
			if (from == to)
				return result;
			const auto add = [&result](Points points) {
				tidy(points);
				if (points.size() >= 2 && std::find(result.begin(), result.end(), points) == result.end())
					result.push_back(points);
			};
			add({ from, QPoint(to.x(), from.y()), to });
			add({ from, QPoint(from.x(), to.y()), to });
			if (!leave.isNull())
			{
				for (int step = 1; step <= 2; ++step)
				{
					const QPoint stub = from + leave * step;
					add({ from, stub, QPoint(to.x(), stub.y()), to });
					add({ from, stub, QPoint(stub.x(), to.y()), to });
				}
			}
			return result;
		}

		// Points to join `from` to, nearest first: the given points, the wire points and the foot of `from` on each segment.
		Points targetsNear(const QPoint& from, Points points, const std::vector<Points>& wires)
		{
			for (const Points& wire : wires)
			{
				for (std::size_t k = 0; k < wire.size(); ++k)
				{
					points.push_back(wire[k]);
					if (k == 0)
						continue;
					const QPoint& a = wire[k - 1];
					const QPoint& b = wire[k];
					points.push_back(QPoint(std::clamp(from.x(), std::min(a.x(), b.x()), std::max(a.x(), b.x())),
											std::clamp(from.y(), std::min(a.y(), b.y()), std::max(a.y(), b.y()))));
				}
			}
			std::sort(points.begin(), points.end(), [&from](const QPoint& a, const QPoint& b) {
				return std::make_tuple((a - from).manhattanLength(), a.y(), a.x()) < std::make_tuple((b - from).manhattanLength(), b.y(), b.x());
			});
			points.erase(std::unique(points.begin(), points.end()), points.end());
			return points;
		}

		// Adds the first route from `from` to a point of `targets` that keeps the groups and that `allowed` takes (when
		// given); the new wire gets `group`. Returns its id, 0 when none does.
		Id addRoute(const Project& project, Definition& block, Id sheet, Groups& groups, int group, const QPoint& from, const Points& targets,
					const QPoint& leave, const std::function<bool(const Points&)>& allowed = {})
		{
			for (const QPoint& to : targets)
			{
				for (const Points& route : routes(from, to, leave))
				{
					if (allowed && !allowed(route))
						continue;
					Wire wire;
					wire.points = route;
					const Id id = block.addWire(sheet, wire);
					groups.wires[id] = group;
					if (keepsGroups(project, block, sheet, groups, false))
						return id;
					block.remove(id);
					groups.wires.erase(id);
				}
			}
			return 0;
		}

		// Shortens the wires `trimmed` of a sheet at loose ends (touching no pin, label or other wire) back to the last
		// point something touches; a wire with nothing left goes. Repeats until no listed wire has a loose end.
		void trimLooseEnds(const Project& project, Definition& block, Id sheet, const std::set<Id>& trimmed)
		{
			std::vector<QPoint> pins;	// pin and label points
			for (const auto& pin : sheetPins(project, *block.sheet(sheet)))
				pins.push_back(pin.second);
			for (const Label& label : std::as_const(block).sheet(sheet)->labels())
				if (connects(label))
					pins.push_back(label.position);
			for (bool changed = true; changed;)
			{
				changed = false;
				for (Id id : trimmed)
				{
					const Wire* wire = std::as_const(block).wire(id);
					if (!wire)
						continue;
					const std::vector<Wire>& others = block.sheet(sheet)->wires();
					const auto attached = [&](const QPoint& p) {
						return std::find(pins.begin(), pins.end(), p) != pins.end()
							|| std::any_of(others.begin(), others.end(), [&](const Wire& w) { return w.id() != id && onWire(p, w.points); });
					};
					Points points = wire->points;
					bool shortened = false;
					for (int end = 0; end < 2 && points.size() >= 2; ++end)
					{
						if (end == 1)
							std::reverse(points.begin(), points.end());
						while (points.size() >= 2 && !attached(points.back()))
						{
							// Back to the touched point nearest to the loose end on the last segment, else one segment back.
							const QPoint from = points[points.size() - 2];
							std::optional<QPoint> keep;
							int best = 0;
							const auto consider = [&](const QPoint& c) {
								const int distance = (c - from).manhattanLength();
								if (c != from && distance > best && onSegment(c, from, points.back()))
								{
									best = distance;
									keep = c;
								}
							};
							for (const QPoint& p : pins)
								consider(p);
							for (const Wire& w : others)
								if (w.id() != id)
									for (const QPoint& p : w.points)
										consider(p);
							if (keep)
								points.back() = *keep;
							else
								points.pop_back();
							shortened = true;
						}
						if (end == 1)
							std::reverse(points.begin(), points.end());
					}
					if (!shortened)
						continue;
					if (points.size() < 2)
						block.remove(id);
					else
						block.wire(id)->points = points;
					changed = true;
				}
			}
		}

		// Smallest and largest coordinates of a set of points.
		struct Extent
		{
			int left = 0;
			int top = 0;
			int right = 0;
			int bottom = 0;
			bool empty = true;

			void unite(const QPoint& p)
			{
				if (empty)
				{
					left = right = p.x();
					top = bottom = p.y();
					empty = false;
					return;
				}
				left = std::min(left, p.x());
				right = std::max(right, p.x());
				top = std::min(top, p.y());
				bottom = std::max(bottom, p.y());
			}
			QPoint topLeft() const { return QPoint(left, top); }
		};

		// The instance origins, pin points, wire points and label points of the listed elements of a sheet (all for an
		// empty filter). Graphics do not count.
		Extent extentOf(const Project& project, const Sheet& sheet, const std::set<Id>* instances, const std::set<Id>* wires,
						const std::set<Id>* labels)
		{
			Extent extent;
			for (const Instance& instance : sheet.instances())
			{
				if (instances && !instances->count(instance.id()))
					continue;
				extent.unite(instance.position);
				if (const Definition* definition = project.definition(instance.definition))
					for (const PinDecl& pin : pinsOf(project, *definition))
						extent.unite(instance.pinPosition(pin));
			}
			for (const Wire& wire : sheet.wires())
				if (!wires || wires->count(wire.id()))
					for (const QPoint& p : wire.points)
						extent.unite(p);
			for (const Label& label : sheet.labels())
				if (connects(label) && (!labels || labels->count(label.id())))
					extent.unite(label.position);
			return extent;
		}

		// The grid points (rounded down) of a shape and its children: its points, a circle's or arc's box, a text's anchor.
		void uniteShape(Extent& extent, const SymbolShape& shape)
		{
			const auto add = [&extent](const QPointF& p) { extent.unite(QPoint(int(std::floor(p.x())), int(std::floor(p.y())))); };
			for (const QPointF& p : shape.points)
				add(p);
			if (shape.type == SymbolShape::Type::Circle || shape.type == SymbolShape::Type::Arc)
			{
				add(shape.position - QPointF(shape.radius, shape.radius));
				add(shape.position + QPointF(shape.radius, shape.radius));
			}
			else if (shape.type == SymbolShape::Type::Text)
				add(shape.position);
			for (const SymbolShape& child : shape.shapes)
				uniteShape(extent, child);
		}

		// The extent of the listed graphics of a sheet (all for an empty filter); used where nothing else counts (I-023).
		Extent graphicsExtentOf(const Sheet& sheet, const std::set<Id>* graphics)
		{
			Extent extent;
			for (const Graphic& graphic : sheet.graphics())
				if (!graphics || graphics->count(graphic.id()))
					uniteShape(extent, graphic.shape);
			return extent;
		}

		// Shifts to try around a first choice: (0, 0), then outwards ring by ring.
		std::vector<QPoint> shifts(int radius)
		{
			std::vector<QPoint> result;
			for (int dy = -radius; dy <= radius; ++dy)
				for (int dx = -radius; dx <= radius; ++dx)
					result.push_back(QPoint(dx, dy));
			std::stable_sort(result.begin(), result.end(), [](const QPoint& a, const QPoint& b) {
				const auto ring = [](const QPoint& p) { return std::max(std::abs(p.x()), std::abs(p.y())); };
				return std::make_tuple(ring(a), a.manhattanLength()) < std::make_tuple(ring(b), b.manhattanLength());
			});
			return result;
		}

		QPoint outward(PinSide side)
		{
			switch (side)
			{
			case PinSide::Left:
				return QPoint(-1, 0);
			case PinSide::Right:
				return QPoint(1, 0);
			case PinSide::Top:
				return QPoint(0, -1);
			case PinSide::Bottom:
				return QPoint(0, 1);
			}
			return QPoint();
		}

		// A Port part of the project, one whose default direction is bidir first; nullptr when it has none.
		const Definition* portPartOf(const Project& project)
		{
			const Definition* any = nullptr;
			for (const auto& [id, definition] : project.definitions())
			{
				if (!isPort(&definition) || pinsOf(project, definition).empty())
					continue;
				const ParameterDecl* direction = definition.parameter(Keys::kDirection);
				const QString* text = direction ? std::get_if<QString>(&direction->defaultValue) : nullptr;
				if (text && *text == Keys::kBidir)
					return &definition;
				if (!any)
					any = &definition;
			}
			return any;
		}

		// A net item for the touch test: a pin point or a wire.
		struct Item
		{
			const Points* wire = nullptr;	// nullptr: a pin at `point`
			QPoint point;
			Id wireId = 0;
		};

		// The points where two items of one net touch.
		void touches(const Item& a, const Item& b, std::set<std::pair<int, int>>& found)
		{
			const auto add = [&found](const QPoint& p) { found.insert({ p.x(), p.y() }); };
			if (!a.wire && !b.wire)
			{
				if (a.point == b.point)
					add(a.point);
				return;
			}
			if (!a.wire || !b.wire)
			{
				const Item& pin = a.wire ? b : a;
				const Item& wire = a.wire ? a : b;
				if (onWire(pin.point, *wire.wire))
					add(pin.point);
				return;
			}
			for (const QPoint& p : *a.wire)
				if (onWire(p, *b.wire))
					add(p);
			for (const QPoint& p : *b.wire)
				if (onWire(p, *a.wire))
					add(p);
		}

		// A net the selection cuts.
		struct Cut
		{
			int net = 0;							// index into the nets before
			std::vector<std::size_t> pieces;		// outer pieces (nets of the rest of the sheet) on it
			Points points;							// where inner and outer items touch, sorted
			PinSide side = PinSide::Left;
			QPointF away;							// where the outer wires at the cut run to (sum of unit vectors)
			double along = 0;						// centre of the cut along the side
			QString name;
			Id port = 0;							// port instance id in the new block
			std::vector<Id> labels;					// labels going into the block whose name labels outside still use
		};

		// A point of a part's own frame on the sheet, as Instance::pinPosition turns and mirrors it.
		QPointF toSheet(const Instance& instance, QPointF p)
		{
			if (instance.mirrored)
				p.setX(-p.x());
			for (int turns = ((instance.rotation / 90) % 4 + 4) % 4; turns > 0; --turns)
				p = QPointF(-p.y(), p.x());
			return p + QPointF(instance.position);
		}

		// The box of a part or block on the sheet (I-031): the bounds of its symbol in `standard` (else IEC), else a
		// block's body, turned and mirrored with it, with its origin and pin points.
		QRectF partBox(const Project& project, const Instance& instance, const QString& standard)
		{
			double left = instance.position.x();
			double right = left;
			double top = instance.position.y();
			double bottom = top;
			const auto unite = [&](const QPointF& p) {
				left = std::min(left, p.x());
				right = std::max(right, p.x());
				top = std::min(top, p.y());
				bottom = std::max(bottom, p.y());
			};
			if (const Definition* definition = project.definition(instance.definition))
			{
				QRectF local;
				auto symbol = definition->symbols.find(standard);
				if (symbol == definition->symbols.end())
					symbol = definition->symbols.find(QStringLiteral("IEC"));
				if (symbol != definition->symbols.end())
					local = symbol->second.bounds;
				else if (definition->kind() == Definition::Kind::Block)
					local = QRectF(QPointF(0, 0), QSizeF(blockSize(project, *definition)));
				if (!local.isNull())
					for (const QPointF& corner : { local.topLeft(), local.topRight(), local.bottomLeft(), local.bottomRight() })
						unite(toSheet(instance, corner));
				for (const PinDecl& pin : pinsOf(project, *definition))
					unite(QPointF(instance.pinPosition(pin)));
			}
			return QRectF(QPointF(left, top), QPointF(right, bottom));
		}

		// The segment a-b (by its box: wires are orthogonal) meets the closed rectangle `r`.
		bool segmentMeets(const QPoint& a, const QPoint& b, const QRectF& r)
		{
			return std::max(a.x(), b.x()) >= r.left() && std::min(a.x(), b.x()) <= r.right() && std::max(a.y(), b.y()) >= r.top()
				&& std::min(a.y(), b.y()) <= r.bottom();
		}

		bool wireMeets(const Points& points, const QRectF& r)
		{
			if (points.size() == 1)
				return segmentMeets(points.front(), points.front(), r);
			for (std::size_t k = 1; k < points.size(); ++k)
				if (segmentMeets(points[k - 1], points[k], r))
					return true;
			return false;
		}

		// The segments of a wire's points (one point: a segment of length 0).
		std::vector<std::pair<QPoint, QPoint>> segmentsOf(const Points& points)
		{
			std::vector<std::pair<QPoint, QPoint>> segments;
			if (points.size() == 1)
				segments.push_back({ points.front(), points.front() });
			for (std::size_t k = 1; k < points.size(); ++k)
				segments.push_back({ points[k - 1], points[k] });
			return segments;
		}

		// The route meets the wire anywhere but at the route's end (where it joins its net): it would cross or run along
		// it (I-031). Wires are orthogonal, so the common part of two segments' boxes is their common points.
		bool routeCrosses(const Points& route, const Points& wire)
		{
			if (route.empty())
				return false;
			for (const auto& [a, b] : segmentsOf(route))
				for (const auto& [c, d] : segmentsOf(wire))
				{
					const int left = std::max(std::min(a.x(), b.x()), std::min(c.x(), d.x()));
					const int right = std::min(std::max(a.x(), b.x()), std::max(c.x(), d.x()));
					const int top = std::max(std::min(a.y(), b.y()), std::min(c.y(), d.y()));
					const int bottom = std::min(std::max(a.y(), b.y()), std::max(c.y(), d.y()));
					if (left > right || top > bottom)
						continue;
					if (left == right && top == bottom && QPoint(left, top) == route.back())
						continue;
					return true;
				}
			return false;
		}

		// Moves the content of a new block's sheet so that the centre of its frame points (framePoints) sits at the
		// centre of the drawing area above the title block, or of the whole drawing area when it does not fit there, on
		// the grid (I-033). A sheet without paper stays as it is.
		void centreOnSheet(const Project& project, Definition& block, Id sheet)
		{
			const Sheet& content = *std::as_const(block).sheet(sheet);
			const SheetLayout layout = sheetLayout(content.format, project.settings.gridMm);
			std::optional<QRectF> area = areaAboveTitleBlock(layout);
			std::vector<Id> elements;
			for (const Instance& instance : content.instances())
				elements.push_back(instance.id());
			for (const Wire& wire : content.wires())
				elements.push_back(wire.id());
			for (const Label& label : content.labels())
				elements.push_back(label.id());
			for (const Graphic& graphic : content.graphics())
				elements.push_back(graphic.id());
			const std::optional<QRectF> box = framePointBounds(project, content, elements);
			if (!area || !box)
				return;
			if (box->height() > area->height())
				area = drawingArea(layout);
			const QPointF by = area->center() - box->center();
			const QPoint offset(int(std::lround(by.x())), int(std::lround(by.y())));
			if (offset.isNull())
				return;
			for (Id id : elements)
			{
				if (Instance* instance = block.instance(id))
					instance->position += offset;
				else if (Wire* wire = block.wire(id))
					for (QPoint& point : wire->points)
						point += offset;
				else if (Label* label = block.label(id))
					label->position += offset;
				else if (Graphic* graphic = block.graphic(id))
					shiftShape(graphic->shape, offset);
			}
		}

		QString portNameOf(const QString& tag, const QString& pin)
		{
			QString name = tag.isEmpty() ? pin : tag + QLatin1Char('_') + pin;
			name.replace(QLatin1Char('/'), QLatin1Char('_'));
			name.replace(QLatin1Char('.'), QLatin1Char('_'));
			return name.trimmed();
		}
	}

	Id createBlockFromSelection(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, const QString& name,
								const std::vector<Project>& libraries, const std::vector<QRectF>& keepClear)
	{
		const Project& project = transaction.project();
		const Definition* source = project.definition(block);
		if (!source)
		{
			transaction.refuse(QStringLiteral("edit.unknownDefinition"), { block.toString(QUuid::WithoutBraces) });
			return 0;
		}
		if (elements.empty())
		{
			transaction.refuse(QStringLiteral("edit.noElements"));
			return 0;
		}

		// The elements, all of one sheet.
		Id sheet = 0;
		std::set<Id> instances;
		std::set<Id> wires;
		std::set<Id> labels;
		std::set<Id> graphics;
		for (Id id : elements)
		{
			const Sheet* holder = id == 0 ? nullptr : source->sheetOf(id);
			const Label* label = source->label(id);
			if (!holder || (label && !connects(*label)))
			{
				transaction.refuse(QStringLiteral("edit.notMovable"), { QString::number(id) });
				return 0;
			}
			if (sheet != 0 && holder->id() != sheet)
			{
				transaction.refuse(QStringLiteral("edit.multipleSheets"), { block.toString(QUuid::WithoutBraces) });
				return 0;
			}
			sheet = holder->id();
			if (source->instance(id))
				instances.insert(id);
			else if (source->wire(id))
				wires.insert(id);
			else if (label)
				labels.insert(id);
			else
				graphics.insert(id);
		}
		for (Id id : instances)
		{
			if (isPort(project.definition(source->instance(id)->definition)))
			{
				transaction.refuse(QStringLiteral("edit.portSelected"), { QString::number(id) });
				return 0;
			}
		}

		// D-042 Q5: a device goes with all its instances or not at all.
		std::set<Id> devices;
		for (Id id : instances)
			if (const Id device = source->instance(id)->device(); device != 0)
				devices.insert(device);
		std::set<QString> split;
		for (const Sheet& s : source->sheets())
			for (const Instance& i : s.instances())
				if (devices.count(i.device()) && !instances.count(i.id()))
					split.insert(source->device(i.device())->tag);
		if (!split.empty())
		{
			transaction.refuse(QStringLiteral("edit.deviceSplit"), QStringList(split.begin(), split.end()));
			return 0;
		}

		// The nets before, and what each item belongs to.
		const std::vector<Net> nets = sheetNets(project, *source, sheet);
		Groups before;
		for (std::size_t n = 0; n < nets.size(); ++n)
		{
			for (const PinRef& pin : nets[n].pins)
				before.pins[pin] = int(n);
			for (Id wire : nets[n].wires)
				before.wires[wire] = int(n);
			for (Id label : nets[n].labels)
				before.labels[label] = int(n);
		}
		std::vector<bool> inner(nets.size(), false);
		for (std::size_t n = 0; n < nets.size(); ++n)
			inner[n] = std::any_of(nets[n].pins.begin(), nets[n].pins.end(), [&](const PinRef& p) { return instances.count(p.instance) != 0; })
				|| std::any_of(nets[n].wires.begin(), nets[n].wires.end(), [&](Id w) { return wires.count(w) != 0; })
				|| std::any_of(nets[n].labels.begin(), nets[n].labels.end(), [&](Id l) { return labels.count(l) != 0; });

		// The rest of the sheet: its pieces of a cut net that have no pin and touch the selection (wires and the labels
		// on them) move into the block too. A pin-less piece that joins only by name (e.g. a lone label elsewhere on the
		// sheet) stays outside, as the user did not select it (I-023); the name then cuts the net below.
		const Sheet& content = *source->sheet(sheet);
		std::map<PinRef, QPoint> pinPoint;
		for (const auto& [pin, point] : sheetPins(project, content))
			pinPoint[pin] = point;
		std::vector<Item> selectedItems;
		for (const auto& [pin, point] : pinPoint)
			if (instances.count(pin.instance))
				selectedItems.push_back(Item{ nullptr, point, 0 });
		for (Id wire : wires)
			selectedItems.push_back(Item{ &source->wire(wire)->points, QPoint(), wire });
		for (Id label : labels)
			selectedItems.push_back(Item{ nullptr, source->label(label)->position, 0 });
		Definition rest = *source;
		for (const std::set<Id>* moved : { &instances, &wires, &labels, &graphics })
			for (Id id : *moved)
				rest.remove(id);
		std::vector<Net> pieces = sheetNets(project, rest, sheet);
		std::map<int, Cut> cuts;
		for (std::size_t k = 0; k < pieces.size(); ++k)
		{
			const Net& piece = pieces[k];
			const int n = !piece.pins.empty()	 ? before.pins.at(piece.pins.front())
						  : !piece.wires.empty() ? before.wires.at(piece.wires.front())
												 : before.labels.at(piece.labels.front());
			if (!inner[std::size_t(n)])
				continue;
			if (piece.pins.empty())
			{
				std::set<std::pair<int, int>> found;
				for (Id wire : piece.wires)
					for (const Item& item : selectedItems)
						touches(item, Item{ &source->wire(wire)->points, QPoint(), wire }, found);
				for (Id label : piece.labels)
					for (const Item& item : selectedItems)
						touches(item, Item{ nullptr, source->label(label)->position, 0 }, found);
				if (found.empty())
					continue;	// joined by name only

				for (Id wire : piece.wires)
				{
					wires.insert(wire);
					rest.remove(wire);
				}
				for (Id label : piece.labels)
				{
					labels.insert(label);
					rest.remove(label);
				}
				continue;
			}
			cuts[n].net = n;
			cuts[n].pieces.push_back(k);
		}

		// A label going into the block whose name a label of the block still uses (on any sheet) cut its net by that
		// name: the net gets a port at the label's point, and outside a label of the same name and kind on the block pin.
		std::set<QString> stayingNames;
		for (const Sheet& s : rest.sheets())
			for (const Label& l : s.labels())
				if (connects(l))
					stayingNames.insert(l.name.trimmed());
		for (Id id : labels)
		{
			if (!stayingNames.count(source->label(id)->name.trimmed()))
				continue;
			const int n = before.labels.at(id);
			cuts[n].net = n;
			cuts[n].labels.push_back(id);
		}

		// Where the cut nets touch the selection; the wires outside that ran to it are trimmed later.
		std::set<Id> touchedOutside;
		for (auto& [n, cut] : cuts)
		{
			std::vector<Item> insideItems;
			std::vector<Item> outsideItems;
			for (const PinRef& pin : nets[std::size_t(n)].pins)
				(instances.count(pin.instance) ? insideItems : outsideItems).push_back(Item{ nullptr, pinPoint[pin], 0 });
			for (Id wire : nets[std::size_t(n)].wires)
				(wires.count(wire) ? insideItems : outsideItems).push_back(Item{ &source->wire(wire)->points, QPoint(), wire });
			for (Id label : nets[std::size_t(n)].labels)
				(labels.count(label) ? insideItems : outsideItems).push_back(Item{ nullptr, source->label(label)->position, 0 });
			std::set<std::pair<int, int>> found;
			for (Id label : cut.labels)
				found.insert({ source->label(label)->position.x(), source->label(label)->position.y() });
			for (const Item& outside : outsideItems)
			{
				std::set<std::pair<int, int>> mine;
				for (const Item& item : insideItems)
					touches(item, outside, mine);
				if (!mine.empty() && outside.wire)
				{
					touchedOutside.insert(outside.wireId);
					// The way the wire leaves the selection: towards its point farthest from where it touches.
					for (const auto& [x, y] : mine)
					{
						const QPoint at(x, y);
						const QPoint tip = *std::max_element(outside.wire->begin(), outside.wire->end(), [&at](const QPoint& a, const QPoint& b) {
							return (a - at).manhattanLength() < (b - at).manhattanLength();
						});
						const QPointF d(tip - at);
						const double length = std::hypot(d.x(), d.y());
						if (length > 0)
							cut.away += d / length;
					}
				}
				found.insert(mine.begin(), mine.end());
			}
			for (const auto& [x, y] : found)
				cut.points.push_back(QPoint(x, y));
		}

		// The selection's top-left corner; graphics count only when nothing else is selected (I-023).
		Extent box = extentOf(project, content, &instances, &wires, &labels);
		if (box.empty)
			box = graphicsExtentOf(content, &graphics);
		for (auto& [n, cut] : cuts)
		{
			if (cut.points.empty())	// cannot happen for a connected net; keep the side defined
				cut.points.push_back(box.topLeft());
			double x = 0;
			double y = 0;
			for (const QPoint& p : cut.points)
			{
				x += p.x();
				y += p.y();
			}
			x /= double(cut.points.size());
			y /= double(cut.points.size());
			const std::pair<double, PinSide> distances[] = { { y - box.top, PinSide::Top }, { box.bottom - y, PinSide::Bottom },
															 { x - box.left, PinSide::Left }, { box.right - x, PinSide::Right } };
			// The nearest side (top, bottom, left, right first); among equally near ones (a corner, a selection one part
			// wide) the first the outer wires at the cut do not run back from, else the one they leave by most (I-031).
			const double least = std::min_element(std::begin(distances), std::end(distances), [](const auto& a, const auto& b) { return a.first < b.first; })->first;
			double best = -std::numeric_limits<double>::infinity();
			for (const auto& [distance, side] : distances)
			{
				if (distance > least + 1e-9)
					continue;
				const QPoint out = outward(side);
				const double score = out.x() * cut.away.x() + out.y() * cut.away.y();
				if (score >= -1e-9)
				{
					cut.side = side;
					break;
				}
				if (score > best + 1e-9)
				{
					best = score;
					cut.side = side;
				}
			}
			cut.along = cut.side == PinSide::Left || cut.side == PinSide::Right ? y : x;
		}

		// Ports: one per cut net, ordered by side and along it; named after the label that cut it by name, else after
		// the outer terminals, else the inner ones.
		std::vector<Cut*> order;
		for (auto& entry : cuts)
			order.push_back(&entry.second);
		std::stable_sort(order.begin(), order.end(), [](const Cut* a, const Cut* b) { return std::tie(a->side, a->along) < std::tie(b->side, b->along); });
		std::set<QString> takenNames;
		for (Cut* cut : order)
		{
			std::vector<PinRef> outerPins;
			std::vector<PinRef> innerPins;
			for (const PinRef& pin : nets[std::size_t(cut->net)].pins)
				(instances.count(pin.instance) ? innerPins : outerPins).push_back(pin);
			for (Id label : cut->labels)
			{
				const QString candidate = portNameOf(QString(), source->label(label)->name);
				if (!candidate.isEmpty() && !takenNames.count(candidate.toCaseFolded()))
				{
					cut->name = candidate;
					break;
				}
			}
			for (const std::vector<PinRef>* list : { &outerPins, &innerPins })
			{
				if (!cut->name.isEmpty())
					break;
				for (const PinRef& pin : *list)
				{
					const Instance* i = source->instance(pin.instance);
					const Definition* definition = project.definition(i->definition);
					const std::optional<PinDecl> decl = definition ? pinOf(project, *definition, pin.pin) : std::nullopt;
					const Device* device = source->device(i->device());
					const QString candidate = decl ? portNameOf(device ? device->tag : QString(), decl->name) : QString();
					if (!candidate.isEmpty() && !takenNames.count(candidate.toCaseFolded()))
					{
						cut->name = candidate;
						break;
					}
				}
				if (!cut->name.isEmpty())
					break;
			}
			for (int number = 1; cut->name.isEmpty(); ++number)
				if (!takenNames.count(QStringLiteral("io%1").arg(number)))
					cut->name = QStringLiteral("IO%1").arg(number);
			takenNames.insert(cut->name.toCaseFolded());
		}

		// The Port part, embedded from a library when the project has none.
		const Definition* portPart = portPartOf(project);
		QUuid embedded;
		if (!cuts.empty() && !portPart)
		{
			for (const Project& library : libraries)
			{
				if (const Definition* found = portPartOf(library))
				{
					if (!embedDefinition(transaction, library, found->id()))
						return 0;
					embedded = found->id();
					portPart = project.definition(found->id());
					break;
				}
			}
			if (!portPart)
			{
				transaction.refuse(QStringLiteral("edit.noPortDefinition"));
				return 0;
			}
		}
		const auto giveUp = [&](const QStringList& arguments) {
			if (!embedded.isNull())
				transaction.removeDefinition(embedded);
			transaction.refuse(QStringLiteral("edit.noFreePlacement"), arguments);
			return Id(0);
		};

		// The new block: the elements with their devices, the outer wires of each cut net and a port at the cut.
		Definition created(Definition::Kind::Block);
		created.name = { { QStringLiteral("en"), name } };
		created.tagLetter = QStringLiteral("A");
		const Id inside = created.addSheet(QStringLiteral("Main"));
		created.sheet(inside)->format = project.settings.defaultSheetFormat;	// D-046
		std::map<Id, Id> deviceMap;
		for (Id device : devices)
		{
			deviceMap[device] = created.addDevice(*source->device(device));	// with aspects, article and extras
		}
		Groups innerGroups;
		Definition unbound = *source;
		for (Id id : instances)
		{
			const Id device = source->instance(id)->device();
			unbound.setDevice(id, 0);
			const Id added = created.addInstance(inside, *std::as_const(unbound).instance(id));
			if (device != 0)
				created.setDevice(added, deviceMap[device]);
			for (const auto& [pin, n] : before.pins)
				if (pin.instance == id)
					innerGroups.pins[PinRef{ added, pin.pin }] = n;
		}
		for (Id id : wires)
			innerGroups.wires[created.addWire(inside, *source->wire(id))] = before.wires.at(id);
		for (Id id : labels)
			innerGroups.labels[created.addLabel(inside, *source->label(id))] = before.labels.at(id);
		std::map<QString, QString> images;	// resources the graphics take along
		for (const Graphic& graphic : content.graphics())	// in drawing order
		{
			if (!graphics.count(graphic.id()))
				continue;
			Graphic copy = graphic;
			carryImages(copy.shape, *source, created, images);
			created.addGraphic(inside, copy);
		}
		std::set<Id> copied;
		for (Cut* cut : order)
		{
			for (std::size_t piece : cut->pieces)
			{
				for (Id wire : pieces[piece].wires)
				{
					Wire copy;
					copy.points = source->wire(wire)->points;
					const Id added = created.addWire(inside, copy);
					innerGroups.wires[added] = cut->net;
					copied.insert(added);
				}
			}
		}
		std::map<PinSide, int> perSide;
		if (portPart)
		{
			const PinDecl portPin = pinsOf(project, *portPart).front();
			const ParameterDecl* direction = portPart->parameter(Keys::kDirection);
			const QString* defaultDirection = direction ? std::get_if<QString>(&direction->defaultValue) : nullptr;
			for (Cut* cut : order)
			{
				// The port's pin at the outermost cut point; its symbol points outwards.
				const auto outermost = std::min_element(cut->points.begin(), cut->points.end(), [cut](const QPoint& a, const QPoint& b) {
					switch (cut->side)
					{
					case PinSide::Left:
						return std::make_pair(a.x(), a.y()) < std::make_pair(b.x(), b.y());
					case PinSide::Right:
						return std::make_pair(-a.x(), a.y()) < std::make_pair(-b.x(), b.y());
					case PinSide::Top:
						return std::make_pair(a.y(), a.x()) < std::make_pair(b.y(), b.x());
					case PinSide::Bottom:
						return std::make_pair(-a.y(), a.x()) < std::make_pair(-b.y(), b.x());
					}
					return false;
				});
				Instance port;
				port.definition = portPart->id();
				const QPoint away = outward(cut->side);
				int best = std::numeric_limits<int>::min();
				for (int rotation = 0; rotation < 360; rotation += 90)
				{
					Instance turned;
					turned.rotation = rotation;
					const QPoint offset = turned.pinPosition(portPin);
					const int score = -(offset.x() * away.x() + offset.y() * away.y());
					if (score > best)
					{
						best = score;
						port.rotation = rotation;
						port.position = *outermost - offset;
					}
				}
				port.parameters[Keys::kName] = cut->name;
				if (!defaultDirection || *defaultDirection != Keys::kBidir)
					port.parameters[Keys::kDirection] = QString(Keys::kBidir);
				cut->port = created.addInstance(inside, port);
				innerGroups.pins[PinRef{ cut->port, portPin.id() }] = cut->net;
				perSide[cut->side] += 2;
				PinPlacement placement;
				placement.side = cut->side;
				placement.offset = perSide[cut->side];
				created.appearance.pins[cut->port] = placement;
			}
			// The body (I-030): one pitch taller than the automatic layout when a left or right pin would sit on its
			// middle row, where the title goes, and wider when the title needs it (an estimate of its bold glyphs).
			const int across = std::max(perSide[PinSide::Left], perSide[PinSide::Right]) / 2;
			const int along = std::max(perSide[PinSide::Top], perSide[PinSide::Bottom]) / 2;
			const int automaticHeight = std::max(kBodyMinSide, kBodyPitch * across + kBodyPitch);
			const int automaticWidth = std::max(kBodyMinSide, kBodyPitch * along + kBodyPitch);
			const bool pinOnMiddle = across > 0 && (automaticHeight / 2) % kBodyPitch == 0 && automaticHeight / 2 <= kBodyPitch * across;
			const int titleWidth = int(std::ceil(kTitleGlyph * name.size() + 2 * kTitleMargin));
			const QSize size(titleWidth > automaticWidth ? titleWidth + titleWidth % 2 : 0, pinOnMiddle ? automaticHeight + kBodyPitch : 0);
			if (!size.isNull())
				created.appearance.size = size;
		}
		trimLooseEnds(project, created, inside, copied);
		if (!keepsGroups(project, created, inside, innerGroups, true))
		{
			// Inner pieces that only met at an outer pin: a stub wire at each cut point joins them there.
			for (Cut* cut : order)
				for (const QPoint& p : cut->points)
				{
					Wire stub;
					stub.points = { p, p };
					const Id added = created.addWire(inside, stub);
					innerGroups.wires[added] = cut->net;
					copied.insert(added);
				}
			trimLooseEnds(project, created, inside, copied);
			if (!keepsGroups(project, created, inside, innerGroups, true))
				return giveUp({});
		}
		centreOnSheet(project, created, inside);	// I-033
		normalizeWires(project, created, inside);	// segment form (T-129)
		if (!transaction.addDefinition(created))
			return giveUp({});
		const Definition& placedBlock = *project.definition(created.id());
		const std::vector<PinDecl> blockPins = pinsOf(project, placedBlock);

		// The sheet without the elements, their devices and the resources only the moved graphics showed.
		Definition base = rest;
		for (const auto& [device, unused] : deviceMap)
		{
			CS_UNUSED(unused);
			base.remove(device);
		}
		for (const auto& [resource, unused] : images)
		{
			CS_UNUSED(unused);
			dropUnusedResource(base, resource);
		}
		const QString tag = freeTag(base, created.tagLetter);
		Groups outerGroups;
		for (const auto& [pin, n] : before.pins)
			if (!instances.count(pin.instance))
				outerGroups.pins[pin] = n;
		for (const auto& [wire, n] : before.wires)
			if (!wires.count(wire))
				outerGroups.wires[wire] = n;
		for (const auto& [label, n] : before.labels)
			if (!labels.count(label))
				outerGroups.labels[label] = n;

		// Where the block goes (I-031). First a free place: the body with its pins clear of the parts, their texts and
		// the labels that stay, the body clear of every wire of the result, the routes to its pins clear of the body and of other parts
		// (a route may end at a part's pin), all inside the drawing area; tried from the selection's top-left corner
		// (so block.dissolve puts the content back where it was) outwards ring by ring, at most kFreeTries of them.
		// Else, as before, any place near that corner where the pins and joining wires touch only their own net.
		const QSize body = blockSize(project, placedBlock);
		const Sheet& outer = *std::as_const(base).sheet(sheet);
		std::vector<QRectF> partBoxes;
		for (const Instance& instance : outer.instances())
			partBoxes.push_back(partBox(project, instance, project.settings.symbolStandard));
		const std::vector<QRectF>& textBoxes = keepClear;	// their tags, fields and cross-reference texts, as drawn
		std::vector<const Points*> fixedWires;	// those that stay as they are
		for (const Wire& wire : outer.wires())
			if (!touchedOutside.count(wire.id()))
				fixedWires.push_back(&wire.points);
		const std::optional<QRectF> area = drawingArea(project, block, sheet);
		const auto bodyAt = [&body](const QPoint& origin) { return QRectF(QPointF(origin), QSizeF(body)); };
		// The interiors overlap; unlike QRectF::intersects, a box of no width (a pin's lead) counts. Touching does not.
		const auto overlaps = [](const QRectF& a, const QRectF& b) {
			return a.left() < b.right() && b.left() < a.right() && a.top() < b.bottom() && b.top() < a.bottom();
		};
		// The body with a gap around it, and the lead of each pin from the pin to the body edge.
		const auto shapesAt = [&](const QPoint& origin) {
			const QRectF bodyRect = bodyAt(origin);
			std::vector<QRectF> shapes{ bodyRect.adjusted(-kBodyGap, -kBodyGap, kBodyGap, kBodyGap) };
			Instance probe;
			probe.definition = created.id();
			probe.position = origin;
			for (const PinDecl& pin : blockPins)
			{
				const QPointF at(probe.pinPosition(pin));
				const QPointF edge(std::clamp(at.x(), bodyRect.left(), bodyRect.right()), std::clamp(at.y(), bodyRect.top(), bodyRect.bottom()));
				shapes.push_back(QRectF(at, edge).normalized());
			}
			return shapes;
		};
		const auto isFree = [&](const QPoint& origin) {
			const QRectF bodyRect = bodyAt(origin);
			const std::vector<QRectF> shapes = shapesAt(origin);
			const auto meets = [&](const QRectF& b) {
				return std::any_of(shapes.begin(), shapes.end(), [&](const QRectF& s) { return overlaps(s, b); });
			};
			if (area && std::any_of(shapes.begin(), shapes.end(), [&](const QRectF& s) { return !area->contains(s.topLeft()) || !area->contains(s.bottomRight()); }))
				return false;
			if (std::any_of(partBoxes.begin(), partBoxes.end(), meets) || std::any_of(textBoxes.begin(), textBoxes.end(), meets))
				return false;
			if (std::any_of(outer.labels().begin(), outer.labels().end(), [&](const Label& l) { return meets(QRectF(QPointF(l.position), QSizeF())); }))
				return false;
			return std::none_of(fixedWires.begin(), fixedWires.end(), [&bodyRect](const Points* w) { return wireMeets(*w, bodyRect); });
		};
		std::vector<std::pair<QPoint, bool>> candidates;	// origin, free
		for (const QPoint& shift : shifts(kFreeRadius))
		{
			if (int(candidates.size()) == kFreeTries)
				break;
			if (isFree(box.topLeft() + shift))
				candidates.push_back({ box.topLeft() + shift, true });
		}
		for (const QPoint& shift : shifts(kSearchRadius))
			candidates.push_back({ box.topLeft() + shift, false });

		for (const auto& [origin, clear] : candidates)
		{
			const QRectF bodyRect = bodyAt(origin);
			const auto allowed = [&, clear = clear](const Points& route) {
				if (!clear)
					return true;
				if (area && std::any_of(route.begin(), route.end(), [&](const QPoint& p) { return !area->contains(QPointF(p)); }))
					return false;
				if (wireMeets(route, bodyRect))
					return false;
				if (std::any_of(fixedWires.begin(), fixedWires.end(), [&route](const Points* w) { return routeCrosses(route, *w); }))
					return false;
				for (const QRectF& b : partBoxes)
					if (!b.contains(QPointF(route.back())) && wireMeets(route, b.adjusted(kClearance, kClearance, -kClearance, -kClearance)))
						return false;
				return true;
			};
			Definition scratch = base;
			Instance placed;
			placed.definition = created.id();
			placed.position = origin;
			const Id x = scratch.addInstance(sheet, placed);
			scratch.setDevice(x, scratch.addDevice(tag));
			Groups groups = outerGroups;
			for (const Cut* cut : order)
				groups.pins[PinRef{ x, cut->port }] = cut->net;
			if (!keepsGroups(project, scratch, sheet, groups, false))
				continue;
			bool fits = true;
			for (const Cut* cut : order)
			{
				const auto pin = std::find_if(blockPins.begin(), blockPins.end(), [cut](const PinDecl& p) { return p.id() == cut->port; });
				const QPoint from = placed.pinPosition(*pin);
				for (std::size_t piece : cut->pieces)
				{
					const Net& outside = pieces[piece];
					const PinRef blockPin{ x, cut->port };
					if (joined(project, scratch, sheet, blockPin, outside.pins.front()))
						continue;
					// The wires that ran to the selection first: joined there, their trimmed ends leave no other wire loose.
					Points points;
					for (const PinRef& p : outside.pins)
						points.push_back(pinPoint[p]);
					std::vector<Points> lines;
					std::vector<Points> touchedLines;
					for (Id wire : outside.wires)
					{
						lines.push_back(std::as_const(scratch).wire(wire)->points);
						if (touchedOutside.count(wire))
							touchedLines.push_back(lines.back());
					}
					Points targets = touchedLines.empty() ? Points() : targetsNear(from, {}, touchedLines);
					const Points all = targetsNear(from, points, lines);
					targets.insert(targets.end(), all.begin(), all.end());
					if (addRoute(project, scratch, sheet, groups, cut->net, from, targets, outward(cut->side), allowed) == 0)
					{
						fits = false;
						break;
					}
				}
				if (!fits)
					break;
			}
			if (!fits)
				continue;
			// The names the labels inside cut by: a label of each on the block pin.
			for (const Cut* cut : order)
			{
				const auto pin = std::find_if(blockPins.begin(), blockPins.end(), [cut](const PinDecl& p) { return p.id() == cut->port; });
				std::set<QString> named;
				for (Id id : cut->labels)
				{
					Label copy = *source->label(id);
					if (!named.insert(copy.name.trimmed()).second)
						continue;
					copy.position = placed.pinPosition(*pin);
					groups.labels[scratch.addLabel(sheet, copy)] = cut->net;
				}
			}
			trimLooseEnds(project, scratch, sheet, touchedOutside);
			if (!keepsGroups(project, scratch, sheet, groups, true))
				continue;
			if (clear)
			{
				const std::vector<Wire>& result = std::as_const(scratch).sheet(sheet)->wires();
				if (std::any_of(result.begin(), result.end(), [&bodyRect](const Wire& w) { return wireMeets(w.points, bodyRect); }))
					continue;
			}
			normalizeWires(project, scratch, sheet);	// segment form (T-129)
			*transaction.edit(block) = scratch;
			return x;
		}
		transaction.removeDefinition(created.id());
		return giveUp({});
	}

	std::vector<Id> dissolveInstance(Transaction& transaction, const QUuid& block, Id instance)
	{
		const Project& project = transaction.project();
		const Definition* source = project.definition(block);
		if (!source)
		{
			transaction.refuse(QStringLiteral("edit.unknownDefinition"), { block.toString(QUuid::WithoutBraces) });
			return {};
		}
		const Instance* placed = source->instance(instance);
		if (!placed)
		{
			transaction.refuse(QStringLiteral("edit.unknownElement"), { QString::number(instance) });
			return {};
		}
		const Definition* definition = project.definition(placed->definition);
		if (!definition)
		{
			transaction.refuse(QStringLiteral("edit.unknownDefinition"), { placed->definition.toString(QUuid::WithoutBraces) });
			return {};
		}
		if (definition->kind() != Definition::Kind::Block)
		{
			transaction.refuse(QStringLiteral("edit.notBlock"), { definition->id().toString(QUuid::WithoutBraces) });
			return {};
		}
		const Sheet* content = nullptr;
		for (const Sheet& s : definition->sheets())
		{
			if (s.instances().empty() && s.wires().empty() && s.labels().empty() && s.graphics().empty())
				continue;
			if (content)
			{
				transaction.refuse(QStringLiteral("edit.multipleSheets"), { definition->id().toString(QUuid::WithoutBraces) });
				return {};
			}
			content = &s;
		}
		const auto holder = std::find_if(source->sheets().begin(), source->sheets().end(), [instance](const Sheet& s) {
			return std::any_of(s.instances().begin(), s.instances().end(), [instance](const Instance& i) { return i.id() == instance; });
		});
		const Id sheet = holder->id();
		const Instance outer = *placed;

		// Expected nets: the outer and inner nets, joined at each port.
		const std::vector<Net> outerNets = sheetNets(project, *source, sheet);
		const std::vector<Net> innerNets = content ? sheetNets(project, *definition, content->id()) : std::vector<Net>();
		std::vector<int> parent(outerNets.size() + innerNets.size());
		std::iota(parent.begin(), parent.end(), 0);
		const auto find = [&parent](int item) {
			while (parent[std::size_t(item)] != item)
				item = parent[std::size_t(item)] = parent[std::size_t(parent[std::size_t(item)])];
			return item;
		};
		const auto netOf = [](const std::vector<Net>& nets, const PinRef& pin) {
			for (std::size_t n = 0; n < nets.size(); ++n)
				if (std::find(nets[n].pins.begin(), nets[n].pins.end(), pin) != nets[n].pins.end())
					return int(n);
			return -1;
		};
		struct Join
		{
			QPoint outer;		// the block pin on the sheet
			QPoint inner;		// the port's pin, in the block
			int outerNet = -1;
			int innerNet = -1;
		};
		std::vector<Join> joins;
		std::set<Id> ports;
		if (content)
		{
			for (const Instance& i : content->instances())
			{
				const Definition* part = project.definition(i.definition);
				const std::vector<PinDecl> portPins = isPort(part) ? pinsOf(project, *part) : std::vector<PinDecl>();
				if (portPins.empty())
					continue;
				ports.insert(i.id());
				const std::optional<PinDecl> pin = pinOf(project, *definition, i.id());
				if (!pin)
					continue;
				Join join;
				join.outer = outer.pinPosition(*pin);
				join.inner = i.pinPosition(portPins.front());
				join.outerNet = netOf(outerNets, PinRef{ instance, i.id() });
				join.innerNet = netOf(innerNets, PinRef{ i.id(), portPins.front().id() });
				if (join.outerNet >= 0 && join.innerNet >= 0)
				{
					parent[std::size_t(find(join.outerNet))] = find(int(outerNets.size()) + join.innerNet);
					joins.push_back(join);
				}
			}
		}
		// A side is open when its net has nothing but the block's pins or the ports (no wire, no label).
		const auto outerOpen = [&](int n) {
			const Net& net = outerNets[std::size_t(n)];
			return net.wires.empty() && net.labels.empty()
				&& std::all_of(net.pins.begin(), net.pins.end(), [instance](const PinRef& p) { return p.instance == instance; });
		};
		const auto innerOpen = [&](int n) {
			const Net& net = innerNets[std::size_t(n)];
			return net.wires.empty() && net.labels.empty()
				&& std::all_of(net.pins.begin(), net.pins.end(), [&ports](const PinRef& p) { return ports.count(p.instance) != 0; });
		};

		// Inner label names (labels are local to their block, 01 rule 6). A name the outer block does not use keeps
		// itself. A potential keeps its name too (compile joins it across the tree anyway); its nets join the outer net
		// that carries the name here. A net label or page reference keeps its name when the outer label of that name sits
		// on this sheet on the net its inner nets join through the ports anyway; otherwise it is renamed like a clashing
		// tag: the name without its trailing digits plus the lowest number no label inside or outside uses.
		std::map<QString, QString> renamed;
		if (content)
		{
			Definition outside = *source;
			outside.remove(instance);
			std::set<QString> outerNames;
			std::set<QString> outerPotentials;
			for (const Sheet& s : outside.sheets())
				for (const Label& l : s.labels())
					if (connects(l))
					{
						outerNames.insert(l.name.trimmed());
						if (l.kind == Label::Kind::Potential)
							outerPotentials.insert(l.name.trimmed());
					}
			std::map<QString, int> outerNetOfName;	// on this sheet
			for (std::size_t n = 0; n < outerNets.size(); ++n)
				for (Id id : outerNets[n].labels)
					if (connects(*source->label(id)))
						outerNetOfName[source->label(id)->name.trimmed()] = int(n);
			std::set<QString> innerNames;
			std::set<QString> potentials;
			std::map<QString, std::set<int>> innerNetsOfName;
			for (std::size_t n = 0; n < innerNets.size(); ++n)
			{
				for (Id id : innerNets[n].labels)
				{
					const Label& l = *definition->label(id);
					if (!connects(l))
						continue;
					innerNames.insert(l.name.trimmed());
					innerNetsOfName[l.name.trimmed()].insert(int(n));
					if (l.kind == Label::Kind::Potential)
						potentials.insert(l.name.trimmed());
				}
			}
			// A potential whose name the outer block uses only for net labels or page references would make that local
			// net part of the global potential (I-023): refused, unless that net joins the potential's net through the
			// ports already. A rename is no way out, it would change the meaning of the potential.
			for (const QString& name : potentials)
			{
				if (!outerNames.count(name) || outerPotentials.count(name))
					continue;
				const auto here = outerNetOfName.find(name);
				const std::set<int>& nets = innerNetsOfName[name];
				if (here != outerNetOfName.end()
					&& std::any_of(nets.begin(), nets.end(), [&](int n) { return find(int(outerNets.size()) + n) == find(here->second); }))
					continue;
				const QString parentName = localized(source->name, QStringLiteral("en"));
				transaction.refuse(QStringLiteral("edit.labelKindClash"),
								   { name, block.toString(QUuid::WithoutBraces), parentName.isEmpty() ? block.toString(QUuid::WithoutBraces) : parentName });
				return {};
			}
			for (const QString& name : potentials)
				if (const auto here = outerNetOfName.find(name); here != outerNetOfName.end())
					for (int n : innerNetsOfName[name])
						parent[std::size_t(find(int(outerNets.size()) + n))] = find(here->second);
			std::set<QString> taken = outerNames;
			taken.insert(innerNames.begin(), innerNames.end());
			for (const QString& name : innerNames)
			{
				if (!outerNames.count(name) || potentials.count(name))
					continue;
				const auto here = outerNetOfName.find(name);
				const std::set<int>& nets = innerNetsOfName[name];
				if (here != outerNetOfName.end()
					&& std::all_of(nets.begin(), nets.end(), [&](int n) { return find(int(outerNets.size()) + n) == find(here->second); }))
					continue;
				qsizetype letters = name.size();
				while (letters > 0 && name[letters - 1].isDigit())
					--letters;
				for (int number = 1;; ++number)
				{
					const QString candidate = name.left(letters) + QString::number(number);
					if (taken.insert(candidate).second)
					{
						renamed[name] = candidate;
						break;
					}
				}
			}
		}

		// The content's top-left corner goes to the instance's position.
		std::set<Id> contentInstances;
		std::set<Id> contentWires;
		std::set<Id> contentLabels;
		if (content)
		{
			for (const Instance& i : content->instances())
				if (!ports.count(i.id()))
					contentInstances.insert(i.id());
			for (const Wire& w : content->wires())
				contentWires.insert(w.id());
			for (const Label& l : content->labels())
				contentLabels.insert(l.id());
		}
		Extent inside = content ? extentOf(project, *content, &contentInstances, &contentWires, &contentLabels) : Extent();
		if (inside.empty && content)
			inside = graphicsExtentOf(*content, nullptr);	// graphics only: their corner, as block.fromSelection placed it (I-023)
		const QPoint first = inside.empty ? QPoint() : outer.position - inside.topLeft();
		Definition rest = *source;
		rest.remove(instance);
		if (outer.device() != 0)
		{
			bool used = false;
			for (const Sheet& s : rest.sheets())
				for (const Instance& i : s.instances())
					used = used || i.device() == outer.device();
			if (!used)
				rest.remove(outer.device());
		}
		const Extent around = extentOf(project, *rest.sheet(sheet), nullptr, nullptr, nullptr);
		std::vector<QPoint> offsets;
		for (const QPoint& shift : shifts(kSearchRadius))
			offsets.push_back(first + shift);
		if (!around.empty && !inside.empty)
		{
			// Fallbacks clear of everything on the sheet: right of it, then below it.
			for (const QPoint& shift : shifts(1))
				offsets.push_back(QPoint(around.right + 4 - inside.left, first.y()) + shift);
			for (const QPoint& shift : shifts(1))
				offsets.push_back(QPoint(first.x(), around.bottom + 4 - inside.top) + shift);
		}

		// The content's devices with their tags; a used tag gets the next free number of its letters.
		Definition unbound = *definition;
		std::set<Id> innerDevices;
		for (Id id : contentInstances)
		{
			if (const Id device = definition->instance(id)->device(); device != 0)
				innerDevices.insert(device);
			unbound.setDevice(id, 0);
		}
		Groups outerGroups;
		for (std::size_t n = 0; n < outerNets.size(); ++n)
		{
			for (const PinRef& pin : outerNets[n].pins)
				if (pin.instance != instance)
					outerGroups.pins[pin] = find(int(n));
			for (Id wire : outerNets[n].wires)
				outerGroups.wires[wire] = find(int(n));
			for (Id label : outerNets[n].labels)
				outerGroups.labels[label] = find(int(n));
		}
		std::map<PinRef, int> innerPinGroups;
		std::map<Id, int> innerWireGroups;	// wires and labels
		for (std::size_t n = 0; n < innerNets.size(); ++n)
		{
			for (const PinRef& pin : innerNets[n].pins)
				innerPinGroups[pin] = find(int(outerNets.size() + n));
			for (Id wire : innerNets[n].wires)
				innerWireGroups[wire] = find(int(outerNets.size() + n));
			for (Id label : innerNets[n].labels)
				innerWireGroups[label] = find(int(outerNets.size() + n));
		}

		for (const QPoint& offset : offsets)
		{
			Definition scratch = rest;
			Groups groups = outerGroups;
			std::map<Id, Id> deviceMap;
			for (Id device : innerDevices)
			{
				const Device* d = definition->device(device);
				QString tag = d->tag;
				if (!tag.isEmpty() && tagUsed(scratch, tag))
				{
					qsizetype letters = tag.size();
					while (letters > 0 && tag[letters - 1].isDigit())
						--letters;
					tag = freeTag(scratch, tag.left(letters));
				}
				Device copy = *d;	// aspects, article and extras travel along (T-095)
				copy.tag = tag;
				deviceMap[device] = scratch.addDevice(copy);
			}
			std::vector<Id> added;
			std::map<Id, Id> instanceMap;
			for (Id id : contentInstances)
			{
				Instance copy = *std::as_const(unbound).instance(id);
				copy.position += offset;
				const Id now = scratch.addInstance(sheet, copy);
				if (const Id device = definition->instance(id)->device(); device != 0)
					scratch.setDevice(now, deviceMap[device]);
				instanceMap[id] = now;
				added.push_back(now);
			}
			for (const auto& [pin, group] : innerPinGroups)
				if (instanceMap.count(pin.instance))
					groups.pins[PinRef{ instanceMap[pin.instance], pin.pin }] = group;
			for (Id id : contentWires)
			{
				Wire copy = *definition->wire(id);
				for (QPoint& p : copy.points)
					p += offset;
				const Id now = scratch.addWire(sheet, copy);
				groups.wires[now] = innerWireGroups[id];
			}
			std::vector<Id> others;	// labels, then graphics
			for (Id id : contentLabels)
			{
				Label copy = *definition->label(id);
				copy.position += offset;
				if (const auto name = renamed.find(copy.name.trimmed()); name != renamed.end())
					copy.name = name->second;
				const Id now = scratch.addLabel(sheet, copy);
				groups.labels[now] = innerWireGroups[id];
				others.push_back(now);
			}
			if (!keepsGroups(project, scratch, sheet, groups, false))
				continue;

			// Each port with both sides connected: a wire from the former block pin to the inner net.
			bool fits = true;
			for (const Join& join : joins)
			{
				if (outerOpen(join.outerNet) || innerOpen(join.innerNet))
					continue;
				Points points{ join.inner + offset };
				std::vector<Points> lines;
				for (const PinRef& pin : innerNets[std::size_t(join.innerNet)].pins)
					if (instanceMap.count(pin.instance))
						if (const Instance* i = std::as_const(scratch).instance(instanceMap[pin.instance]))
							if (const Definition* d = project.definition(i->definition))
								if (const std::optional<PinDecl> decl = pinOf(project, *d, pin.pin))
									points.push_back(i->pinPosition(*decl));
				for (Id label : innerNets[std::size_t(join.innerNet)].labels)
					points.push_back(definition->label(label)->position + offset);
				for (Id wire : innerNets[std::size_t(join.innerNet)].wires)
				{
					Points line = definition->wire(wire)->points;
					for (QPoint& p : line)
						p += offset;
					lines.push_back(line);
				}
				Points targets = targetsNear(join.outer, Points(points.begin() + 1, points.end()), lines);
				targets.insert(targets.begin(), join.inner + offset);
				if (join.outer == join.inner + offset)
					continue;
				const Id route = addRoute(project, scratch, sheet, groups, find(join.outerNet), join.outer, targets, QPoint());
				if (route == 0)
				{
					fits = false;
					break;
				}
			}
			if (!fits || !keepsGroups(project, scratch, sheet, groups, true))
				continue;
			// The graphics in their drawing order, their images shown from resources of the outer block.
			std::map<QString, QString> images;
			if (content)
			{
				for (const Graphic& graphic : content->graphics())
				{
					Graphic copy = graphic;
					shiftShape(copy.shape, offset);
					carryImages(copy.shape, *definition, scratch, images);
					others.push_back(scratch.addGraphic(sheet, copy));
				}
			}
			// Segment form (T-129): the new wires are the segments the sheet did not have before.
			normalizeWires(project, scratch, sheet);
			std::set<Id> old;
			for (const Wire& wire : source->sheet(sheet)->wires())
				old.insert(wire.id());
			std::vector<Id> newWires;
			for (const Wire& wire : std::as_const(scratch).sheet(sheet)->wires())
				if (!old.count(wire.id()))
					newWires.push_back(wire.id());
			std::sort(newWires.begin(), newWires.end());
			*transaction.edit(block) = scratch;
			added.insert(added.end(), newWires.begin(), newWires.end());
			added.insert(added.end(), others.begin(), others.end());
			return added;
		}
		transaction.refuse(QStringLiteral("edit.noFreePlacement"), { QString::number(instance) });
		return {};
	}
}
