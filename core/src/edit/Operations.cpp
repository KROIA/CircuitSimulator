// @file Operations.cpp
// @brief Edit operations on a transaction.
#include "edit/Operations.h"
#include "model/Keys.h"
#include "model/Wires.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		void refuseUnknownElement(Transaction& transaction, Id id)
		{
			transaction.refuse(QStringLiteral("edit.unknownElement"), { QString::number(id) });
		}

		void refuseUnknownDefinition(Transaction& transaction, const QUuid& id)
		{
			transaction.refuse(QStringLiteral("edit.unknownDefinition"), { id.toString(QUuid::WithoutBraces) });
		}

		// A sheet of an unknown kind (T-069, 04 section 5) is not editable: true after refusing with
		// edit.unsupportedSheet (sheet id, kind text).
		bool refuseUnsupportedSheet(Transaction& transaction, const Definition& block, Id sheet)
		{
			const Sheet* target = block.sheet(sheet);
			if (!target || target->kind == Sheet::Kind::Schematic)
				return false;
			transaction.refuse(QStringLiteral("edit.unsupportedSheet"), { QString::number(sheet), target->unknownKind() });
			return true;
		}

		// D-037: at least two points, every segment horizontal or vertical; refused with edit.wireTooShort or
		// edit.wireNotOrthogonal otherwise.
		bool wireAllowed(Transaction& transaction, const Wire& wire)
		{
			if (wire.points.size() < 2)
			{
				transaction.refuse(QStringLiteral("edit.wireTooShort"), { QString::number(wire.points.size()) });
				return false;
			}
			for (std::size_t k = 1; k < wire.points.size(); ++k)
			{
				const QPoint& a = wire.points[k - 1];
				const QPoint& b = wire.points[k];
				if (a.x() != b.x() && a.y() != b.y())
				{
					transaction.refuse(QStringLiteral("edit.wireNotOrthogonal"),
									   { QString::number(a.x()), QString::number(a.y()), QString::number(b.x()), QString::number(b.y()) });
					return false;
				}
			}
			return true;
		}

		// The block to change; nullptr (refused with edit.unknownDefinition) when the project has no such definition.
		Definition* edited(Transaction& transaction, const QUuid& block)
		{
			Definition* target = transaction.edit(block);
			if (!target)
				refuseUnknownDefinition(transaction, block);
			return target;
		}

		// The instance in `block` to change, and the definition it places; nullptr (refused) when either is missing.
		std::pair<Instance*, const Definition*> placed(Transaction& transaction, const QUuid& block, Id instance)
		{
			Definition* target = edited(transaction, block);
			if (!target)
				return {};
			Instance* i = target->instance(instance);
			if (!i)
			{
				refuseUnknownElement(transaction, instance);
				return {};
			}
			const Definition* definition = transaction.project().definitionOf(*i);
			if (!definition)
			{
				refuseUnknownDefinition(transaction, i->definition);	// a placeholder
				return {};
			}
			return { i, definition };
		}

		// Whether the definition declares `key` editable on the instance; refused otherwise.
		bool editable(Transaction& transaction, const QString& key, const Exposure* exposure)
		{
			if (!exposure)
				transaction.refuse(QStringLiteral("edit.unknownKey"), { key });
			else if (*exposure != Exposure::Editable)
				transaction.refuse(QStringLiteral("edit.notEditable"), { key });
			return exposure && *exposure == Exposure::Editable;
		}

		QString valueText(const ParameterValue& value)
		{
			if (const bool* on = std::get_if<bool>(&value))
				return *on ? QStringLiteral("true") : QStringLiteral("false");
			if (const double* number = std::get_if<double>(&value))
				return QString::number(*number);
			if (const Formula* formula = std::get_if<Formula>(&value))
				return QLatin1Char('=') + formula->text;
			return std::get<QString>(value);
		}

		// Tag letter plus the lowest number no device of the block uses.
		QString freeTag(const Definition& block, const QString& letter)
		{
			for (int number = 1;; ++number)
			{
				const QString tag = letter + QString::number(number);
				if (std::none_of(block.devices().begin(), block.devices().end(),
								 [&tag](const Device& d) { return d.tag.compare(tag, Qt::CaseInsensitive) == 0; }))
					return tag;
			}
		}

		// p lies on the segment a-b (end points included), as in the model's connectivity (rule 1).
		bool onSegment(const QPoint& p, const QPoint& a, const QPoint& b)
		{
			const qint64 cross = qint64(p.x() - a.x()) * (b.y() - a.y()) - qint64(p.y() - a.y()) * (b.x() - a.x());
			return cross == 0
				&& p.x() >= std::min(a.x(), b.x()) && p.x() <= std::max(a.x(), b.x())
				&& p.y() >= std::min(a.y(), b.y()) && p.y() <= std::max(a.y(), b.y());
		}

		bool onWire(const QPoint& p, const std::vector<QPoint>& points)
		{
			for (std::size_t k = 1; k < points.size(); ++k)
				if (onSegment(p, points[k - 1], points[k]))
					return true;
			return false;
		}

		std::pair<int, int> keyOf(const QPoint& p)
		{
			return { p.x(), p.y() };
		}

		std::vector<QPoint> pinPoints(const Project& project, const Instance& instance)
		{
			std::vector<QPoint> points;
			if (const Definition* definition = project.definitionOf(instance))
				for (const PinDecl& pin : pinsOf(project, *definition))
					points.push_back(instance.pinPosition(pin));
			return points;
		}

		// x flipped if `mirror`, then `turns` clockwise quarter turns about `pivot`, then shifted by `offset`.
		struct Transform
		{
			QPoint pivot;
			int turns = 0;	// 0 to 3
			bool mirror = false;
			QPoint offset;

			QPoint linear(QPoint v) const
			{
				if (mirror)
					v.setX(-v.x());
				for (int turn = 0; turn < turns; ++turn)
					v = QPoint(-v.y(), v.x());
				return v;
			}
			QPoint operator()(const QPoint& p) const { return linear(p - pivot) + pivot + offset; }

			// The instance's pins land where the transform takes them (see Instance::pinPosition). Texts are kept.
			void apply(Instance& instance) const
			{
				if (mirror)
				{
					instance.mirrored = !instance.mirrored;
					instance.rotation = (360 - instance.rotation) % 360;
				}
				instance.rotation = (instance.rotation + 90 * turns) % 360;
				instance.position = (*this)(instance.position);
			}

			QPointF linear(QPointF v) const
			{
				if (mirror)
					v.setX(-v.x());
				for (int turn = 0; turn < turns; ++turn)
					v = QPointF(-v.y(), v.x());
				return v;
			}
			QPointF operator()(const QPointF& p) const { return linear(p - QPointF(pivot)) + QPointF(pivot) + QPointF(offset); }

			// An angle in degrees clockwise: negated when `flip`, then turned; in [0, 360). A plain move keeps it as it is.
			double angle(double degrees, bool flip) const
			{
				if (!flip && turns == 0)
					return degrees;
				const double wrapped = std::fmod((flip ? -degrees : degrees) + 90.0 * turns, 360.0);
				return wrapped < 0 ? wrapped + 360.0 : wrapped + 0.0;	// + 0.0 turns -0 into 0
			}

			// The label point moves; the side its text goes to (rotation) turns and mirrors with it (T-099).
			void apply(Label& label) const
			{
				label.position = (*this)(label.position);
				if (mirror)
					label.rotation = (540 - label.rotation) % 360;
				label.rotation = (label.rotation + 90 * turns) % 360;
			}

			// Every point of a shape moves; arcs and texts turn with it. A mirrored text keeps reading forwards and an
			// image keeps its picture upright: only its corners move (T-099).
			void apply(SymbolShape& shape) const
			{
				for (QPointF& point : shape.points)
					point = (*this)(point);
				shape.position = (*this)(shape.position);
				shape.pivot = (*this)(shape.pivot);
				if (shape.type == SymbolShape::Type::Arc)
				{
					if (mirror)
					{
						shape.startAngle = 180.0 - shape.startAngle;
						shape.sweepAngle = -shape.sweepAngle;
					}
					shape.startAngle = angle(shape.startAngle, false);
				}
				if (shape.type == SymbolShape::Type::Text)
					shape.angle = angle(shape.angle, mirror);
				for (SymbolShape& child : shape.shapes)
					apply(child);
			}
		};

		void append(std::vector<QPoint>& points, const QPoint& p)
		{
			if (points.empty() || points.back() != p)
				points.push_back(p);
		}

		// Drops repeated points and corners that the wire runs straight through; a dropped corner stays inside a
		// segment, so whatever connected there still does (rule 1). Among the first `turnBacks` points it also drops
		// corners where the wire turns back on itself (left by an earlier reroute). Keeps at least two points.
		void simplify(std::vector<QPoint>& points, std::size_t turnBacks)
		{
			for (bool dropped = true; dropped;)
			{
				dropped = false;
				points.erase(std::unique(points.begin(), points.end()), points.end());
				for (std::size_t k = 1; k + 1 < points.size() && !dropped; ++k)
				{
					const QPoint& a = points[k - 1];
					const QPoint& b = points[k];
					const QPoint& c = points[k + 1];
					const bool collinear = (a.x() == b.x() && b.x() == c.x()) || (a.y() == b.y() && b.y() == c.y());
					if (onSegment(b, a, c) || (collinear && k < turnBacks))
					{
						points.erase(points.begin() + std::ptrdiff_t(k));
						dropped = true;
					}
				}
			}
			if (points.size() == 1)
				points.push_back(points.front());
		}

		int sign(int value)
		{
			return (value > 0) - (value < 0);
		}

		// Whether every grid step of the orthogonal chain lies on one segment of a wire of `sheet` (T-131): drawn
		// there, the chain would add no wire and no connection.
		bool liesOnWires(const Sheet& sheet, const std::vector<QPoint>& chain)
		{
			for (std::size_t k = 1; k < chain.size(); ++k)
			{
				const QPoint step(sign(chain[k].x() - chain[k - 1].x()), sign(chain[k].y() - chain[k - 1].y()));
				for (QPoint p = chain[k - 1]; p != chain[k]; p += step)
				{
					const bool covered = std::any_of(sheet.wires().begin(), sheet.wires().end(), [&](const Wire& w) {
						for (std::size_t s = 1; s < w.points.size(); ++s)
							if (onSegment(p, w.points[s - 1], w.points[s]) && onSegment(p + step, w.points[s - 1], w.points[s]))
								return true;
						return false;
					});
					if (!covered)
						return false;
				}
			}
			return true;
		}

		// Moves the first point of a wire to `to`, keeping it orthogonal (D-037). `leg` is the direction the first
		// segment had, after the transform. A wire that leaves that way gets one bend; one that would run back over
		// the part leaves one grid step that way first and goes around.
		void reroute(std::vector<QPoint>& points, const QPoint& to, const QPoint& leg)
		{
			const QPoint next = points[1];
			const bool horizontal = leg.y() == 0;
			points[0] = to;
			const QPoint ahead = next - to;
			if (ahead.x() * leg.x() + ahead.y() * leg.y() >= 0)
			{
				if (to.x() != next.x() && to.y() != next.y())
					points.insert(points.begin() + 1, horizontal ? QPoint(next.x(), to.y()) : QPoint(to.x(), next.y()));
			}
			else
			{
				const QPoint step(sign(leg.x()), sign(leg.y()));
				const QPoint stub = to + step;
				if (horizontal ? stub.y() != next.y() : stub.x() != next.x())
					points.insert(points.begin() + 1, { stub, horizontal ? QPoint(stub.x(), next.y()) : QPoint(next.x(), stub.y()) });
				else
				{
					const QPoint aside(-step.y(), step.x());	// same line as the part's pins: one step aside
					points.insert(points.begin() + 1, { stub, stub + aside, next + aside });
				}
			}
			simplify(points, 5);
		}

		// Splits each wire of `sheet` (except `skip`) that a point of `pins` lies inside (B2). Pieces that lead away
		// from the pins stay; a piece between two of them lies under the part and goes.
		void splitAtPins(Definition& block, Id sheet, const std::vector<QPoint>& pins, const std::set<Id>& skip)
		{
			struct Cut
			{
				std::size_t segment;
				int distance;	// from the segment's start
				QPoint point;
			};
			std::vector<Id> wires;
			for (const Wire& w : block.sheet(sheet)->wires())
				if (!skip.count(w.id()))
					wires.push_back(w.id());
			for (Id id : wires)
			{
				const std::vector<QPoint> points = block.wire(id)->points;
				std::vector<Cut> cuts;
				bool inside = false;
				for (const QPoint& pin : pins)
				{
					for (std::size_t k = 1; k < points.size(); ++k)
					{
						if (!onSegment(pin, points[k - 1], points[k]))
							continue;
						cuts.push_back({ k - 1, (pin - points[k - 1]).manhattanLength(), pin });
						inside = inside || (pin != points.front() && pin != points.back());
						break;
					}
				}
				if (!inside)
					continue;
				std::sort(cuts.begin(), cuts.end(), [](const Cut& a, const Cut& b) { return std::tie(a.segment, a.distance) < std::tie(b.segment, b.distance); });
				cuts.erase(std::unique(cuts.begin(), cuts.end(), [](const Cut& a, const Cut& b) { return a.point == b.point; }), cuts.end());

				std::vector<std::vector<QPoint>> pieces(1, { points.front() });
				std::size_t cut = 0;
				for (std::size_t k = 1; k < points.size(); ++k)
				{
					for (; cut < cuts.size() && cuts[cut].segment == k - 1; ++cut)
					{
						append(pieces.back(), cuts[cut].point);
						pieces.push_back({ cuts[cut].point });
					}
					append(pieces.back(), points[k]);
				}
				std::vector<std::vector<QPoint>> kept;
				for (const std::vector<QPoint>* piece : { &pieces.front(), &pieces.back() })
					if (piece->size() >= 2)
						kept.push_back(*piece);
				if (kept.empty())
				{
					block.remove(id);
					continue;
				}
				block.wire(id)->points = kept.front();
				for (std::size_t k = 1; k < kept.size(); ++k)
				{
					Wire piece;
					piece.points = kept[k];
					block.addWire(sheet, piece);
				}
			}
		}

		// The points of `sheet` where exactly one wire ends and nothing else is: no pin, no label, no wire through it.
		std::set<std::pair<int, int>> looseEnds(const Project& project, const Sheet& sheet)
		{
			std::map<std::pair<int, int>, int> ends;
			for (const Wire& w : sheet.wires())
				if (w.points.size() >= 2)
				{
					++ends[keyOf(w.points.front())];
					++ends[keyOf(w.points.back())];
				}
			std::set<std::pair<int, int>> taken;
			for (const Instance& i : sheet.instances())
				for (const QPoint& p : pinPoints(project, i))
					taken.insert(keyOf(p));
			for (const Label& l : sheet.labels())
				taken.insert(keyOf(l.position));
			std::set<std::pair<int, int>> loose;
			for (const auto& [key, count] : ends)
			{
				if (count != 1 || taken.count(key))
					continue;
				const QPoint p(key.first, key.second);
				if (std::none_of(sheet.wires().begin(), sheet.wires().end(), [&p](const Wire& w) {
						return !w.points.empty() && p != w.points.front() && p != w.points.back() && onWire(p, w.points);
					}))
					loose.insert(key);
			}
			return loose;
		}

		// The listed instances, wires, labels and graphics, by sheet.
		struct Selection
		{
			std::set<Id> instances;
			std::set<Id> wires;
			std::set<Id> labels;
			std::set<Id> graphics;
		};

		// Moves the selected elements of one sheet (see moveElements). A moved label point takes wire ends with it like
		// a pin; graphics are connected to nothing. `detach`: only the listed elements move (no wire follows, none is
		// kept attached).
		void transformSheet(const Project& project, Definition& block, Id sheet, const Selection& selection, const Transform& transform, bool detach)
		{
			const std::set<Id>& instances = selection.instances;
			std::set<Id> whole = selection.wires;
			std::set<Id> labels = selection.labels;
			const Sheet& s = *block.sheet(sheet);
			std::set<std::pair<int, int>> movedPins;	// pins of moved instances and points of moved labels
			std::set<std::pair<int, int>> fixedPins;	// pins of the other instances
			for (const Instance& i : s.instances())
				for (const QPoint& p : pinPoints(project, i))
					(instances.count(i.id()) ? movedPins : fixedPins).insert(keyOf(p));
			for (const Label& l : s.labels())
				if (labels.count(l.id()))
					movedPins.insert(keyOf(l.position));
			// A pin or label that stays: a wire end on it stays too.
			const auto fixedAt = [&](const QPoint& p) {
				if (movedPins.count(keyOf(p)))
					return false;
				return fixedPins.count(keyOf(p)) != 0 || std::any_of(s.labels().begin(), s.labels().end(), [&](const Label& l) {
					return l.position == p && l.kind != Label::Kind::Unknown && !labels.count(l.id());
				});
			};
			const auto onWhole = [&](const QPoint& p) {
				return std::any_of(whole.begin(), whole.end(), [&](Id w) { return onWire(p, block.wire(w)->points); });
			};
			const auto attached = [&](const QPoint& p) { return movedPins.count(keyOf(p)) != 0 || (!fixedAt(p) && onWhole(p)); };
			struct Follow
			{
				Id wire;
				bool back;	// the last point follows, else the first
			};
			std::vector<Follow> follows;
			std::set<Id> touched = whole;
			const std::set<std::pair<int, int>> looseBefore = detach ? std::set<std::pair<int, int>>() : looseEnds(project, s);
			std::set<std::pair<int, int>> anchors;	// the ends of following wires that stay
			if (!detach)
			{
				// A wire whose ends all sit on moved things moves as a whole; that can take further wires along.
				for (bool grown = true; grown;)
				{
					grown = false;
					for (const Wire& w : s.wires())
						if (!whole.count(w.id()) && !w.points.empty() && attached(w.points.front()) && attached(w.points.back()))
							grown = whole.insert(w.id()).second || grown;
				}
				touched = whole;
				// A label on a moving wire goes with it (T-129), unless a pin that stays or another wire is there too.
				for (const Label& l : s.labels())
				{
					if (labels.count(l.id()) || l.kind == Label::Kind::Unknown || fixedPins.count(keyOf(l.position)) || !onWhole(l.position))
						continue;
					if (std::any_of(s.wires().begin(), s.wires().end(), [&](const Wire& w) { return !whole.count(w.id()) && onWire(l.position, w.points); }))
						continue;
					labels.insert(l.id());
					movedPins.insert(keyOf(l.position));
				}
				for (const Wire& w : s.wires())
				{
					if (whole.count(w.id()) || w.points.size() < 2)
						continue;
					const bool front = attached(w.points.front());
					if (front || attached(w.points.back()))
					{
						follows.push_back({ w.id(), !front });
						touched.insert(w.id());
						anchors.insert(keyOf(front ? w.points.back() : w.points.front()));
					}
				}
			}

			// A moving wire with an end on a pin or label that stays keeps that end (KiCad drag, T-129): the end segment
			// moves to its new line and a new piece joins it to the pin.
			std::vector<std::pair<QPoint, QPoint>> stubs;	// pin -> foot on the moved line
			for (Id w : whole)
			{
				std::vector<QPoint>& points = block.wire(w)->points;
				const std::vector<QPoint> old = points;
				for (QPoint& p : points)
					p = transform(p);
				if (detach || old.size() < 2)
					continue;
				for (const bool back : { false, true })
				{
					const std::size_t end = back ? old.size() - 1 : 0;
					const std::size_t neighbour = back ? old.size() - 2 : 1;
					const QPoint anchor = old[end];
					if (!fixedAt(anchor) || points[end] == anchor)
						continue;
					const QPoint direction = transform.linear(old[neighbour] - anchor);
					QPoint foot = points[end];
					if (direction.y() == 0 && direction.x() != 0)
						foot = QPoint(anchor.x(), points[end].y());
					else if (direction.x() == 0 && direction.y() != 0)
						foot = QPoint(points[end].x(), anchor.y());
					points[end] = foot;
					stubs.emplace_back(anchor, foot);
				}
			}
			for (const Follow& follow : follows)
			{
				std::vector<QPoint>& points = block.wire(follow.wire)->points;
				if (follow.back)
					std::reverse(points.begin(), points.end());
				reroute(points, transform(points[0]), transform.linear(points[1] - points[0]));
				if (follow.back)
					std::reverse(points.begin(), points.end());
			}
			std::vector<QPoint> landed;
			for (Id id : instances)
			{
				Instance& i = *block.instance(id);
				transform.apply(i);
				for (const QPoint& p : pinPoints(project, i))
					landed.push_back(p);
			}
			splitAtPins(block, sheet, landed, touched);
			for (Id id : labels)
				transform.apply(*block.label(id));
			for (Id id : selection.graphics)
				transform.apply(block.graphic(id)->shape);
			for (const auto& [anchor, foot] : stubs)
			{
				Wire stub;
				stub.points = { anchor };
				if (anchor.x() != foot.x() && anchor.y() != foot.y())
					stub.points.push_back(QPoint(foot.x(), anchor.y()));	// a diagonal end segment: an L
				stub.points.push_back(foot);
				block.addWire(sheet, stub);
			}
			normalizeWires(project, block, sheet);

			// A following wire whose bend runs back along another wire to the point where the two met lies on top of
			// that wire there; in segment form the two are one, so the point is left as a loose end that nothing else
			// reaches. That piece goes (it was only the old corner).
			bool pruned = false;
			for (bool again = !anchors.empty(); again;)
			{
				again = false;
				const std::set<std::pair<int, int>> loose = looseEnds(project, *block.sheet(sheet));
				for (const Wire& w : block.sheet(sheet)->wires())
				{
					const auto deadEnd = [&](const QPoint& p) { return anchors.count(keyOf(p)) && loose.count(keyOf(p)) && !looseBefore.count(keyOf(p)); };
					if (w.points.size() >= 2 && (deadEnd(w.points.front()) || deadEnd(w.points.back())))
					{
						block.remove(w.id());
						again = pruned = true;
						break;
					}
				}
			}
			if (pruned)
				normalizeWires(project, block, sheet);
		}

		// Refused for an empty list or an id that is not an instance, wire, label (of a known kind) or graphic of the block.
		std::optional<std::map<Id, Selection>> selectionOf(Transaction& transaction, const Definition& block, const std::vector<Id>& elements)
		{
			if (elements.empty())
			{
				transaction.refuse(QStringLiteral("edit.noElements"));
				return std::nullopt;
			}
			std::map<Id, Selection> sheets;
			for (Id id : elements)
			{
				const Sheet* sheet = block.sheetOf(id);
				const Label* label = block.label(id);
				if (!sheet || (label && label->kind == Label::Kind::Unknown))
				{
					transaction.refuse(QStringLiteral("edit.notMovable"), { QString::number(id) });
					return std::nullopt;
				}
				Selection& selection = sheets[sheet->id()];
				if (block.instance(id))
					selection.instances.insert(id);
				else if (block.wire(id))
					selection.wires.insert(id);
				else if (label)
					selection.labels.insert(id);
				else
					selection.graphics.insert(id);
			}
			return sheets;
		}

		// The grid point a shape turns about when it is the first of a selection: a group's pivot, else its first point,
		// else its position, rounded down to the grid.
		QPoint anchorOf(const SymbolShape& shape)
		{
			const QPointF at = shape.type == SymbolShape::Type::Group ? shape.pivot : !shape.points.empty() ? shape.points.front() : shape.position;
			return QPoint(int(std::floor(at.x())), int(std::floor(at.y())));
		}

		// Rotate and mirror turn about the origin of the selection's first instance (lowest id), else the first point
		// of its first wire, else the point of its first label, else the anchor of its first graphic. The pivot stays
		// put, so four quarter turns or two mirrors give the selection back exactly.
		QPoint pivotOf(const Definition& block, const Selection& selection)
		{
			if (!selection.instances.empty())
				return block.instance(*selection.instances.begin())->position;
			if (!selection.wires.empty())
			{
				const Wire& first = *block.wire(*selection.wires.begin());
				return first.points.empty() ? QPoint() : first.points.front();
			}
			if (!selection.labels.empty())
				return block.label(*selection.labels.begin())->position;
			return anchorOf(block.graphic(*selection.graphics.begin())->shape);
		}

		// Moves the listed elements of each sheet by the transform `transformOf` gives for that sheet's selection.
		template<typename TransformOf>
		bool transformElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, bool detach, TransformOf transformOf)
		{
			Definition* target = edited(transaction, block);
			if (!target)
				return false;
			const std::optional<std::map<Id, Selection>> sheets = selectionOf(transaction, *target, elements);
			if (!sheets)
				return false;
			for (const auto& [sheet, selection] : *sheets)
				transformSheet(transaction.project(), *target, sheet, selection, transformOf(*target, selection), detach);
			return true;
		}
	}

	Id placeInstance(Transaction& transaction, const QUuid& block, Id sheet, const Instance& instance)
	{
		if (instance.rotation % 90 != 0 || instance.rotation < 0 || instance.rotation > 270)
		{
			transaction.refuse(QStringLiteral("edit.badRotation"), { QString::number(instance.rotation) });
			return 0;
		}
		const Definition* placedDefinition = transaction.project().definitionOf(instance);
		if (!placedDefinition)
		{
			refuseUnknownDefinition(transaction, instance.definition);
			return 0;
		}
		Definition* target = edited(transaction, block);
		if (!target)
			return 0;
		if (!target->sheet(sheet) || (instance.device() != 0 && !target->device(instance.device())))
		{
			refuseUnknownElement(transaction, !target->sheet(sheet) ? sheet : instance.device());
			return 0;
		}
		if (refuseUnsupportedSheet(transaction, *target, sheet))
			return 0;
		Instance added = instance;
		if (placedDefinition->kind() == Definition::Kind::Part && placedDefinition->behaviour == Keys::kPort)
		{
			// A port without a name gets IN1, OUT1, IO1, ... unique in the block (D-042), so its pin keeps the name.
			const auto name = added.parameters.find(Keys::kName);
			if (name == added.parameters.end() || !std::holds_alternative<QString>(name->second) || std::get<QString>(name->second).trimmed().isEmpty())
			{
				const ParameterDecl* direction = placedDefinition->parameter(Keys::kDirection);
				const auto own = added.parameters.find(Keys::kDirection);
				const ParameterValue* value = own != added.parameters.end() ? &own->second : direction ? &direction->defaultValue : nullptr;
				const QString* text = value ? std::get_if<QString>(value) : nullptr;
				added.parameters[Keys::kName] = freePortName(transaction.project(), *target, text ? *text : Keys::kBidir);
			}
		}
		Id strip = 0;	// T-164: the strip a terminal joins
		if (instance.device() == 0 && isStripTerminal(transaction.project(), *placedDefinition))
		{
			Id newest = 0;
			for (const Sheet& s : target->sheets())
				for (const Instance& other : s.instances())
				{
					const Definition* otherDefinition = transaction.project().definitionOf(other);
					if (other.id() > newest && other.device() != 0 && otherDefinition && isStripTerminal(transaction.project(), *otherDefinition))
					{
						newest = other.id();
						strip = other.device();
					}
				}
		}
		const Id id = target->addInstance(sheet, added);
		if (id != 0 && instance.device() == 0 && !placedDefinition->tagLetter.isEmpty())
			target->setDevice(id, strip != 0 ? strip : target->addDevice(freeTag(*target, placedDefinition->tagLetter)));
		if (id != 0 && instance.device() == 0 && isStripTerminal(transaction.project(), *placedDefinition) && target->instance(id)->device() != 0)
		{
			// The new terminal shows no number yet, so the strip's highest number + 1 is free.
			const QString number = nextStripNumber(transaction.project(), *target, target->instance(id)->device());
			target->setTerminalOverride(transaction.project(), PinRef{ id, pinsOf(transaction.project(), *placedDefinition).front().id() }, number);
		}
		if (id != 0)
		{
			splitAtPins(*target, sheet, pinPoints(transaction.project(), *target->instance(id)), {});
			normalizeWires(transaction.project(), *target, sheet);
		}
		return id;
	}

	namespace
	{
		// embedDefinition; `withOrigin` false for a clipboard fragment, whose definitions keep the origin they have.
		bool embed(Transaction& transaction, const Project& library, const QUuid& definition, bool withOrigin)
		{
			if (transaction.project().definition(definition))
				return true;
			const Definition* source = library.definition(definition);
			if (!source)
			{
				refuseUnknownDefinition(transaction, definition);
				return false;
			}
			Definition added = *source;
			// T-069: a definition authored in the library remembers it; one the library embedded keeps its own origin.
			if (withOrigin && added.origin.empty() && added.kind() != Definition::Kind::Unknown)
				added.origin = DefinitionOrigin{ library.id, library.properties.title, added.revision, {} };
			transaction.addDefinition(added);
			for (const Sheet& s : source->sheets())
				for (const Instance& i : s.instances())
					if (library.definition(i.definition) && !embed(transaction, library, i.definition, withOrigin))
						return false;
			return true;
		}
	}

	bool embedDefinition(Transaction& transaction, const Project& library, const QUuid& definition)
	{
		return embed(transaction, library, definition, true);
	}

	std::vector<Id> pasteFragment(Transaction& transaction, const QUuid& block, Id sheet, const Project& fragment, const QPoint& offset)
	{
		const Definition* source = fragment.definition(fragment.root);
		const auto emptySheet = [](const Sheet& s) { return s.instances().empty() && s.wires().empty() && s.labels().empty() && s.graphics().empty(); };
		if (!source || source->sheets().empty() || emptySheet(source->sheets().front()))
		{
			transaction.refuse(QStringLiteral("edit.noElements"));
			return {};
		}
		const Sheet& content = source->sheets().front();
		for (const Instance& instance : content.instances())
			if (fragment.definition(instance.definition) && !embed(transaction, fragment, instance.definition, false))
				return {};
		Definition* target = edited(transaction, block);
		if (!target)
			return {};
		if (!target->sheet(sheet))
		{
			refuseUnknownElement(transaction, sheet);
			return {};
		}
		if (refuseUnsupportedSheet(transaction, *target, sheet))
			return {};
		const Definition before = *target;
		const Project& project = transaction.project();

		// Devices: the block's device for followers of a tag it has, else a new one (renumbered when the tag is used).
		std::map<Id, Id> devices;	// fragment device -> block device
		for (const Device& device : source->devices())
		{
			bool used = false;
			bool followers = true;
			for (const Instance& instance : content.instances())
				if (instance.device() == device.id())
				{
					const Definition* definition = project.definitionOf(instance);
					used = true;
					followers = followers && definition && definition->tagLetter.isEmpty();
				}
			if (!used)
				continue;
			const auto same = std::find_if(target->devices().begin(), target->devices().end(), [&device](const Device& d) {
				return !device.tag.isEmpty() && d.tag.compare(device.tag, Qt::CaseInsensitive) == 0;
			});
			if (same != target->devices().end() && followers)
			{
				devices[device.id()] = same->id();
				continue;
			}
			QString tag = device.tag;
			if (same != target->devices().end())
			{
				qsizetype letters = tag.size();
				while (letters > 0 && tag[letters - 1].isDigit())
					--letters;
				tag = freeTag(*target, tag.left(letters));
			}
			Device copy = device;	// aspects, article and extras travel along (T-095)
			copy.tag = tag;
			devices[device.id()] = target->addDevice(copy);
		}

		std::vector<Id> instances;
		std::set<Id> wires;
		for (Wire wire : content.wires())
		{
			for (QPoint& point : wire.points)
				point += offset;
			if (!wireAllowed(transaction, wire))
			{
				*target = before;
				return {};
			}
			wires.insert(target->addWire(sheet, wire));
		}
		// A copy of the fragment's block unbinds its instances, so they can go into a block without those devices.
		Definition unbound = *source;
		for (const Instance& instance : content.instances())
		{
			unbound.setDevice(instance.id(), 0);
			Instance pasted = *unbound.instance(instance.id());
			pasted.position += offset;
			const Id id = target->addInstance(sheet, pasted);
			if (instance.device() != 0)
				target->setDevice(id, devices[instance.device()]);
			splitAtPins(*target, sheet, pinPoints(project, *target->instance(id)), wires);
			instances.push_back(id);
		}

		// Labels and graphics (T-099). An image takes its resource from the fragment's block: the block's resource of
		// that id when it is the same, else a copy (under the next free image<n> when the id is taken).
		std::vector<Id> others;
		for (Label label : content.labels())
		{
			label.position += offset;
			others.push_back(target->addLabel(sheet, label));
		}
		std::map<QString, QString> resourceIds;	// fragment resource id -> block resource id
		const auto resourceFor = [&](const QString& id) -> QString {
			if (const auto known = resourceIds.find(id); known != resourceIds.end())
				return known->second;
			const auto inBlock = [target](const QString& candidate) {
				return std::find_if(target->resources.begin(), target->resources.end(), [&candidate](const Resource& r) { return r.id == candidate; });
			};
			const auto from = std::find_if(source->resources.begin(), source->resources.end(), [&id](const Resource& r) { return r.id == id; });
			QString mapped = id;
			if (from != source->resources.end())
			{
				const auto same = inBlock(id);
				if (same == target->resources.end() || same->type != from->type || same->data != from->data)
				{
					for (int number = 1; inBlock(mapped) != target->resources.end(); ++number)
						mapped = QStringLiteral("image%1").arg(number);
					Resource copy = *from;
					copy.id = mapped;
					target->resources.push_back(copy);
				}
			}
			resourceIds[id] = mapped;
			return mapped;
		};
		const std::function<void(SymbolShape&)> remap = [&](SymbolShape& shape) {
			if (shape.type == SymbolShape::Type::Image)
				shape.resource = resourceFor(shape.resource);
			for (SymbolShape& child : shape.shapes)
				remap(child);
		};
		Transform shift;
		shift.offset = offset;
		for (Graphic graphic : content.graphics())
		{
			shift.apply(graphic.shape);
			remap(graphic.shape);
			others.push_back(target->addGraphic(sheet, graphic));
		}

		// Segment form (T-129): the pasted wires are the segments the sheet did not have before.
		normalizeWires(project, *target, sheet);
		std::set<Id> old;
		for (const Wire& wire : before.sheet(sheet)->wires())
			old.insert(wire.id());
		std::vector<Id> pastedWires;
		for (const Wire& wire : std::as_const(*target).sheet(sheet)->wires())
			if (!old.count(wire.id()))
				pastedWires.push_back(wire.id());
		std::sort(pastedWires.begin(), pastedWires.end());
		instances.insert(instances.end(), pastedWires.begin(), pastedWires.end());
		instances.insert(instances.end(), others.begin(), others.end());
		return instances;
	}

	bool moveElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, const QPoint& offset, bool detach)
	{
		return transformElements(transaction, block, elements, detach, [&offset](const Definition&, const Selection&) {
			Transform transform;
			transform.offset = offset;
			return transform;
		});
	}

	bool rotateElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, int steps)
	{
		return transformElements(transaction, block, elements, false, [steps](const Definition& target, const Selection& selection) {
			Transform transform;
			transform.pivot = pivotOf(target, selection);
			transform.turns = (steps % 4 + 4) % 4;
			return transform;
		});
	}

	bool mirrorElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements)
	{
		return transformElements(transaction, block, elements, false, [](const Definition& target, const Selection& selection) {
			Transform transform;
			transform.pivot = pivotOf(target, selection);
			transform.mirror = true;
			return transform;
		});
	}

	bool moveWireVertex(Transaction& transaction, const QUuid& block, Id wire, int vertex, const QPoint& to)
	{
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		const auto home = std::find_if(target->sheets().begin(), target->sheets().end(), [wire](const Sheet& s) {
			return std::any_of(s.wires().begin(), s.wires().end(), [wire](const Wire& w) { return w.id() == wire; });
		});
		if (wire == 0 || home == target->sheets().end())
		{
			refuseUnknownElement(transaction, wire);
			return false;
		}
		const Id sheet = home->id();
		if (refuseUnsupportedSheet(transaction, *target, sheet))
			return false;
		const std::vector<QPoint> old = target->wire(wire)->points;
		const int count = int(old.size());
		if (vertex < 0 || vertex >= count)
		{
			transaction.refuse(QStringLiteral("edit.badWireVertex"), { QString::number(wire), QString::number(vertex) });
			return false;
		}
		const QPoint from = old[std::size_t(vertex)];
		if (from == to)
			return true;
		const Project& project = transaction.project();
		const Definition before = *target;	// a refusal below puts it back

		// Segment form; a segment that runs straight through the point is broken there, so the point is an end of every
		// wire on it.
		normalizeWires(project, *target, sheet);
		{
			std::vector<Id> through;
			for (const Wire& w : std::as_const(*target).sheet(sheet)->wires())
				if (w.points.size() == 2 && w.points[0] != from && w.points[1] != from && onSegment(from, w.points[0], w.points[1]))
					through.push_back(w.id());
			for (Id id : through)
			{
				Wire piece;
				piece.points = { from, target->wire(id)->points[1] };
				target->wire(id)->points[1] = from;
				target->addWire(sheet, piece);
			}
		}
		const Sheet& onSheet = *std::as_const(*target).sheet(sheet);
		std::set<std::pair<int, int>> fixed;	// pins and labels
		for (const Instance& i : onSheet.instances())
			for (const QPoint& p : pinPoints(project, i))
				fixed.insert(keyOf(p));
		for (const Label& l : onSheet.labels())
			fixed.insert(keyOf(l.position));
		std::map<std::pair<int, int>, std::vector<Id>> endsAt;
		for (const Wire& w : onSheet.wires())
			if (w.points.size() == 2)
			{
				endsAt[keyOf(w.points.front())].push_back(w.id());
				endsAt[keyOf(w.points.back())].push_back(w.id());
			}
		const std::vector<Id> incident = endsAt[keyOf(from)];

		// Each segment ending at the point keeps its direction. Its other end slides across when it is a free corner
		// (exactly one other segment there, at right angles, no pin or label), so that segment only gets longer or
		// shorter; any other end stays put and gets a bend: the segment becomes an L.
		std::vector<std::pair<Id, std::vector<QPoint>>> updates;
		std::vector<std::vector<QPoint>> added;
		for (Id id : incident)
		{
			const Wire& w = *std::as_const(*target).wire(id);
			const bool atFront = w.points.front() == from;
			const QPoint remote = atFront ? w.points.back() : w.points.front();
			const bool horizontal = remote.y() == from.y();
			const QPoint across = horizontal ? QPoint(remote.x(), to.y()) : QPoint(to.x(), remote.y());
			// The segment keeps its id on the piece at the point; a bend is a new segment.
			std::vector<QPoint> own{ to, across };
			std::vector<QPoint> bend;
			if (across != remote)
			{
				const std::vector<Id>& atRemote = endsAt[keyOf(remote)];
				const Id other = !fixed.count(keyOf(remote)) && atRemote.size() == 2 ? (atRemote[0] == id ? atRemote[1] : atRemote[0]) : 0;
				const Wire* corner = other != id && other != 0 ? std::as_const(*target).wire(other) : nullptr;
				const QPoint beyond = corner ? (corner->points.front() == remote ? corner->points.back() : corner->points.front()) : QPoint();
				const bool slides = corner && std::find(incident.begin(), incident.end(), other) == incident.end()
					&& (horizontal ? beyond.x() == remote.x() : beyond.y() == remote.y());
				if (slides)
				{
					std::vector<QPoint> points = corner->points;
					std::replace(points.begin(), points.end(), remote, across);
					updates.emplace_back(other, points);
				}
				else
					bend = { across, remote };
			}
			if (!atFront)
			{
				std::reverse(own.begin(), own.end());
				std::reverse(bend.begin(), bend.end());
			}
			updates.emplace_back(id, own);
			if (!bend.empty())
				added.push_back(bend);
		}
		for (const auto& [id, points] : updates)
			target->wire(id)->points = points;
		for (const std::vector<QPoint>& points : added)
		{
			Wire piece;
			piece.points = points;
			target->addWire(sheet, piece);
		}
		normalizeWires(project, *target, sheet);

		// A wire must still reach the point: when every segment at it shrank to nothing, nothing moved there. The point
		// may lie inside a wire now, where the moved end merged with a collinear segment (T-129b).
		const Sheet& result = *std::as_const(*target).sheet(sheet);
		if (std::none_of(result.wires().begin(), result.wires().end(), [&to](const Wire& w) { return onWire(to, w.points); }))
		{
			*target = before;
			transaction.refuse(QStringLiteral("edit.wireTooShort"), { QStringLiteral("1") });
			return false;
		}
		return true;
	}

	Id addWire(Transaction& transaction, const QUuid& block, Id sheet, const Wire& wire)
	{
		if (!wireAllowed(transaction, wire))
			return 0;
		Definition* target = edited(transaction, block);
		if (!target)
			return 0;
		if (!target->sheet(sheet))
		{
			refuseUnknownElement(transaction, sheet);
			return 0;
		}
		if (refuseUnsupportedSheet(transaction, *target, sheet))
			return 0;
		// The first drawn segment that has a length; the segment holding its start afterwards is the result.
		const auto first = std::adjacent_find(wire.points.begin(), wire.points.end(), [](const QPoint& a, const QPoint& b) { return a != b; });
		if (first == wire.points.end())
		{
			transaction.refuse(QStringLiteral("edit.wireTooShort"), { QStringLiteral("1") });
			return 0;
		}
		const QPoint start = *first;
		const QPoint next = *(first + 1);
		const QPoint step(sign(next.x() - start.x()), sign(next.y() - start.y()));
		// Drawn fully over existing wire (T-131): the sheet stays as it is, so the edit leaves no undo step; the
		// result is the wire under the start.
		if (const Sheet& drawn = *std::as_const(*target).sheet(sheet); liesOnWires(drawn, wire.points))
			for (const Wire& w : drawn.wires())
				if (onWire(start, w.points) && onWire(start + step, w.points))
					return w.id();
		if (target->addWire(sheet, wire) == 0)
			return 0;
		normalizeWires(transaction.project(), *target, sheet);
		for (const Wire& w : std::as_const(*target).sheet(sheet)->wires())
			if (onWire(start, w.points) && onWire(start + step, w.points))
				return w.id();
		return 0;
	}

	namespace
	{
		// deleteElement without bringing the wires into segment form; true when deleted.
		bool deleteOne(Transaction& transaction, Definition& target, Id element)
		{
			if (element != 0 && target.device(element))
				for (const Sheet& s : target.sheets())
					for (const Instance& i : s.instances())
						if (i.device() == element)
							target.setDevice(i.id(), 0);
			// An image graphic takes its resource with it when nothing else of the block shows it (T-099).
			std::vector<QString> images;
			if (const Graphic* graphic = std::as_const(target).graphic(element))
				images = imageResources(graphic->shape);
			if (const Sheet* sheet = std::as_const(target).sheet(element))
				for (const Graphic& graphic : sheet->graphics())
					for (const QString& image : imageResources(graphic.shape))
						images.push_back(image);
			// The model's other refusal, a device in use, cannot happen after unbinding.
			if (target.remove(element))
			{
				for (const QString& image : images)
					dropUnusedResource(target, image);
				return true;
			}
			refuseUnknownElement(transaction, element);
			return false;
		}
	}

	bool deleteElement(Transaction& transaction, const QUuid& block, Id element)
	{
		return deleteElements(transaction, block, { element });
	}

	bool deleteElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements)
	{
		if (elements.empty())
		{
			transaction.refuse(QStringLiteral("edit.noElements"));
			return false;
		}
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		const Definition before = *target;
		// The sheets that lose an instance, wire or label: their wires may merge where the element was (T-129).
		std::set<Id> sheets;
		for (Id element : elements)
		{
			const Sheet* sheet = std::as_const(*target).sheetOf(element);
			if (sheet && !std::as_const(*target).graphic(element))
				sheets.insert(sheet->id());
			if (!deleteOne(transaction, *target, element))
			{
				*target = before;	// a refused operation leaves the document unchanged
				return false;
			}
		}
		for (Id sheet : sheets)
			if (target->sheet(sheet))
				normalizeWires(transaction.project(), *target, sheet);
		return true;
	}

	bool bindToDevice(Transaction& transaction, const QUuid& block, Id instance, Id device)
	{
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		if (target->setDevice(instance, device))
			return true;
		refuseUnknownElement(transaction, target->instance(instance) ? device : instance);
		return false;
	}

	bool setTag(Transaction& transaction, const QUuid& block, Id device, const QString& tag)
	{
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		Device* d = target->device(device);
		if (!d)
		{
			refuseUnknownElement(transaction, device);
			return false;
		}
		d->tag = tag;
		return true;
	}

	bool isStripTerminal(const Project& project, const Definition& definition)
	{
		return definition.kind() == Definition::Kind::Part && definition.behaviour == Keys::kTerminal && pinsOf(project, definition).size() == 1;
	}

	QString nextStripNumber(const Project& project, const Definition& block, Id device)
	{
		int highest = 0;
		for (const auto& [pin, shown] : block.terminals(project, device))
		{
			bool ok = false;
			const int number = shown.toInt(&ok);
			if (ok)
				highest = std::max(highest, number);
		}
		return QString::number(highest + 1);
	}

	bool setStrip(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, const QString& strip)
	{
		const QString tag = strip.trimmed();
		for (const Id id : instances)
		{
			const auto [i, definition] = placed(transaction, block, id);
			if (!definition)
				return false;
			if (!isStripTerminal(transaction.project(), *definition))
			{
				transaction.refuse(QStringLiteral("edit.notTerminal"), { QString::number(id) });
				return false;
			}
		}
		if (tag.isEmpty())
		{
			transaction.refuse(QStringLiteral("edit.badStrip"), {});
			return false;
		}
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		const Project& project = transaction.project();
		const auto same = std::find_if(target->devices().begin(), target->devices().end(),
									   [&tag](const Device& d) { return d.tag.compare(tag, Qt::CaseInsensitive) == 0; });
		Id device = same != target->devices().end() ? same->id() : 0;
		if (device != 0)
			for (const Sheet& s : target->sheets())
				for (const Instance& other : s.instances())
				{
					const Definition* otherDefinition = project.definitionOf(other);
					if (other.device() == device && (!otherDefinition || !isStripTerminal(project, *otherDefinition)))
					{
						transaction.refuse(QStringLiteral("edit.stripTaken"), { same->tag });
						return false;
					}
				}
		if (device == 0)
			device = target->addDevice(tag);
		std::set<Id> left;	// strips the terminals leave
		for (const Id id : instances)
		{
			Instance* i = target->instance(id);
			const Definition* definition = project.definitionOf(*i);
			if (i->device() == device)
				continue;
			const PinRef pin{ id, pinsOf(project, *definition).front().id() };
			if (i->device() != 0)
				left.insert(i->device());
			target->setTerminalOverride(project, pin, QString());
			target->setDevice(id, device);
			target->setTerminalOverride(project, pin, nextStripNumber(project, *target, device));
		}
		for (const Id old : left)
		{
			bool used = false;
			for (const Sheet& s : target->sheets())
				for (const Instance& other : s.instances())
					used = used || other.device() == old;
			if (!used)
				target->remove(old);
		}
		return true;
	}

	int contactCount(const Project& project, const Definition& part)
	{
		return int(pinsOf(project, part).size() / 2);
	}

	std::vector<ContactVariant> contactVariants(const Project& project, const std::vector<Project>& libraries, const Definition& part)
	{
		if (part.kind() != Definition::Kind::Part || part.behaviour != Keys::kContact)
			return {};
		const QUuid family = part.variantOf.isNull() ? part.id() : part.variantOf;
		std::map<int, ContactVariant> byCount;
		const auto collect = [&byCount, &family](const Project& source) {
			for (const auto& entry : source.definitions())
			{
				const Definition& member = entry.second;
				if (member.kind() == Definition::Kind::Part && member.behaviour == Keys::kContact && (member.id() == family || member.variantOf == family))
				{
					const int count = contactCount(source, member);
					byCount.emplace(count, ContactVariant{ count, &member, &source });
				}
			}
		};
		collect(project);
		for (const Project& library : libraries)
			collect(library);
		std::vector<ContactVariant> result;
		if (byCount.size() < 2)
			return result;
		for (const auto& entry : byCount)
			result.push_back(entry.second);
		return result;
	}

	namespace
	{
		// A family member an instance changes to (T-162 contacts, T-201 gate inputs).
		struct FamilyMember
		{
			const Definition* definition = nullptr;
			const Project* source = nullptr;
		};

		// Swaps each instance to the member of its family `choose` gives (nullopt: refused by `choose`): from the project,
		// else embedded from the library that offers it. The instance keeps its id, place, device, values, bindings and
		// texts; the pins it shares with the new member by id keep their wires; terminal overrides of pins that go are
		// dropped; a wire that a new pin lands inside is split there. A pin that would go but is connected refuses it
		// with `wiredCode` (device tag or part name, terminal). Every instance is checked first, so a refusal changes
		// nothing.
		template <typename Choose>
		bool swapToFamilyMember(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, Choose choose, const QString& wiredCode)
		{
			if (instances.empty())
			{
				transaction.refuse(QStringLiteral("edit.noElements"));
				return false;
			}
			const Project& project = transaction.project();
			const Definition* shown = project.definition(block);
			if (!shown)
			{
				refuseUnknownDefinition(transaction, block);
				return false;
			}
			struct Swap
			{
				Id instance;
				FamilyMember to;
				std::set<Id> keptPins;
			};
			std::vector<Swap> swaps;
			const std::vector<Net> nets = shown->nets(project);
			for (Id id : instances)
			{
				const Instance* instance = shown->instance(id);
				if (!instance)
				{
					refuseUnknownElement(transaction, id);
					return false;
				}
				const Definition* part = project.definitionOf(*instance);
				if (!part)
				{
					refuseUnknownDefinition(transaction, instance->definition);
					return false;
				}
				const std::optional<FamilyMember> found = choose(*part);
				if (!found)
					return false;
				if (found->definition->id() == part->id() && instance->contacts.empty())
					continue;
				std::set<Id> kept;
				for (const PinDecl& pin : pinsOf(*found->source, *found->definition))
					kept.insert(pin.id());
				for (const PinDecl& pin : pinsOf(project, *part))
				{
					if (kept.count(pin.id()))
						continue;
					const PinRef ref{ id, pin.id() };
					const auto net = std::find_if(nets.begin(), nets.end(), [&ref](const Net& n) { return std::find(n.pins.begin(), n.pins.end(), ref) != n.pins.end(); });
					if (net != nets.end() && (net->pins.size() > 1 || !net->wires.empty() || !net->labels.empty()))
					{
						const Device* device = shown->device(instance->device());
						const QString terminal = shown->terminal(project, ref);
						transaction.refuse(wiredCode, { device ? device->tag : localized(part->name, QStringLiteral("en")), terminal.isEmpty() ? pin.name : terminal });
						return false;
					}
				}
				swaps.push_back({ id, *found, kept });
			}
			for (const Swap& swap : swaps)
				if (swap.to.source != &project && !embedDefinition(transaction, *swap.to.source, swap.to.definition->id()))
					return false;
			Definition* target = edited(transaction, block);
			if (!target)
				return false;
			for (const Swap& swap : swaps)
			{
				Instance* instance = target->instance(swap.instance);
				const std::vector<QPoint> before = pinPoints(project, *instance);
				instance->definition = swap.to.definition->id();
				instance->contacts.clear();	// T-221: the member's own contacts replace a contact list
				std::map<Id, QString> overrides = instance->terminalOverrides();
				for (auto it = overrides.begin(); it != overrides.end();)
					it = swap.keptPins.count(it->first) ? std::next(it) : overrides.erase(it);
				instance->restoreTerminalOverrides(overrides);
				std::vector<QPoint> added;
				for (const QPoint& point : pinPoints(project, *instance))
					if (std::find(before.begin(), before.end(), point) == before.end())
						added.push_back(point);
				const Sheet* sheet = target->sheetOf(swap.instance);
				if (sheet && !added.empty())
				{
					const Id sheetId = sheet->id();
					splitAtPins(*target, sheetId, added, {});
					normalizeWires(project, *target, sheetId);
				}
			}
			return true;
		}
	}

	bool setContactCount(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, int count, const std::vector<Project>& libraries)
	{
		const Project& project = transaction.project();
		const auto choose = [&](const Definition& part) -> std::optional<FamilyMember> {
			const std::vector<ContactVariant> family = contactVariants(project, libraries, part);
			const auto found = std::find_if(family.begin(), family.end(), [count](const ContactVariant& member) { return member.contacts == count; });
			if (found == family.end())
			{
				transaction.refuse(QStringLiteral("edit.noContactVariant"), { localized(part.name, QStringLiteral("en")), QString::number(count) });
				return std::nullopt;
			}
			return FamilyMember{ found->definition, found->source };
		};
		return swapToFamilyMember(transaction, block, instances, choose, QStringLiteral("edit.contactWired"));
	}

	namespace
	{
		// Gives each instance the contact list `change` makes of its current one (nullopt: refused by `change`), as
		// setContactTypes() describes. Every instance is checked first, so a refusal changes nothing.
		bool changeContacts(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances,
							const std::function<std::optional<std::vector<bool>>(const QString& name, const std::vector<bool>& current)>& change)
		{
			if (instances.empty())
			{
				transaction.refuse(QStringLiteral("edit.noElements"));
				return false;
			}
			const Project& project = transaction.project();
			const Definition* shown = project.definition(block);
			if (!shown)
			{
				refuseUnknownDefinition(transaction, block);
				return false;
			}
			std::vector<std::pair<Id, std::vector<bool>>> changes;
			const std::vector<Net> nets = shown->nets(project);
			for (const Id id : instances)
			{
				const Instance* instance = shown->instance(id);
				if (!instance)
				{
					refuseUnknownElement(transaction, id);
					return false;
				}
				const Definition* part = project.definition(instance->definition);
				if (!part)
				{
					refuseUnknownDefinition(transaction, instance->definition);
					return false;
				}
				const Device* device = shown->device(instance->device());
				const QString name = device ? device->tag : localized(part->name, QStringLiteral("en"));
				if (!takesContactList(*part))
				{
					transaction.refuse(QStringLiteral("edit.noContactList"), { name });
					return false;
				}
				const std::vector<bool> current = contactsOf(*part, *instance);
				const std::optional<std::vector<bool>> next = change(name, current);
				if (!next)
					return false;
				if (next->empty() || int(next->size()) > kMaxContacts)
				{
					transaction.refuse(QStringLiteral("edit.contactCount"), { name, QString::number(kMaxContacts) });
					return false;
				}
				if (*next == current)
					continue;
				// A pole that goes must not be connected: a wire, a label or another pin on it (D-058).
				const Definition* now = project.definitionOf(*instance);
				for (const PinDecl& pin : now ? pinsOf(project, *now) : std::vector<PinDecl>())
				{
					if (pin.id() <= Id(2 * next->size()))
						continue;
					const PinRef ref{ id, pin.id() };
					const auto net = std::find_if(nets.begin(), nets.end(), [&ref](const Net& n) { return std::find(n.pins.begin(), n.pins.end(), ref) != n.pins.end(); });
					if (net != nets.end() && (net->pins.size() > 1 || !net->wires.empty() || !net->labels.empty()))
					{
						const QString terminal = shown->terminal(project, ref);
						transaction.refuse(QStringLiteral("edit.contactWired"), { name, terminal.isEmpty() ? pin.name : terminal });
						return false;
					}
				}
				changes.emplace_back(id, *next);
			}
			if (changes.empty())
				return true;
			Definition* target = edited(transaction, block);
			if (!target)
				return false;
			for (const auto& [id, contacts] : changes)
			{
				Instance* instance = target->instance(id);
				const Definition* part = project.definition(instance->definition);
				const std::vector<QPoint> before = pinPoints(project, *instance);
				// A list equal to the part's own is not kept, so the file stays as it was (T-221).
				instance->contacts = part && contacts == ownContacts(*part) ? std::vector<bool>() : contacts;
				std::map<Id, QString> overrides = instance->terminalOverrides();
				for (auto it = overrides.begin(); it != overrides.end();)
					it = it->first <= Id(2 * contacts.size()) ? std::next(it) : overrides.erase(it);
				instance->restoreTerminalOverrides(overrides);
				std::vector<QPoint> added;
				for (const QPoint& point : pinPoints(project, *instance))
					if (std::find(before.begin(), before.end(), point) == before.end())
						added.push_back(point);
				const Sheet* sheet = target->sheetOf(id);
				if (sheet && !added.empty())
				{
					const Id sheetId = sheet->id();
					splitAtPins(*target, sheetId, added, {});
					normalizeWires(project, *target, sheetId);
				}
			}
			return true;
		}
	}

	bool setContactTypes(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, const std::vector<bool>& contacts)
	{
		return changeContacts(transaction, block, instances, [&contacts](const QString&, const std::vector<bool>&) { return std::optional<std::vector<bool>>(contacts); });
	}

	namespace
	{
		// Gives each gate the input count `change` makes of its current one (nullopt: refused by `change`), as
		// setInputCount() describes. Every instance is checked first, so a refusal changes nothing.
		bool changeInputs(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances,
						  const std::function<std::optional<int>(const QString& name, int current)>& change)
		{
			if (instances.empty())
			{
				transaction.refuse(QStringLiteral("edit.noElements"));
				return false;
			}
			const Project& project = transaction.project();
			const Definition* shown = project.definition(block);
			if (!shown)
			{
				refuseUnknownDefinition(transaction, block);
				return false;
			}
			std::vector<std::pair<Id, int>> changes;
			const std::vector<Net> nets = shown->nets(project);
			for (const Id id : instances)
			{
				const Instance* instance = shown->instance(id);
				if (!instance)
				{
					refuseUnknownElement(transaction, id);
					return false;
				}
				const Definition* part = project.definition(instance->definition);
				if (!part)
				{
					refuseUnknownDefinition(transaction, instance->definition);
					return false;
				}
				const Device* device = shown->device(instance->device());
				const QString name = device ? device->tag : localized(part->name, QStringLiteral("en"));
				if (!takesInputCount(*part))
				{
					transaction.refuse(QStringLiteral("edit.noInputCount"), { name });
					return false;
				}
				const int current = inputsOf(*part, *instance);
				const std::optional<int> next = change(name, current);
				if (!next)
					return false;
				if (*next < kMinInputs || *next > kMaxInputs)
				{
					transaction.refuse(QStringLiteral("edit.inputCount"), { name, QString::number(kMinInputs), QString::number(kMaxInputs) });
					return false;
				}
				if (*next == current)
					continue;
				// An input that goes must not be connected: a wire, a label or another pin on it (D-058, D-073).
				const Definition* now = project.definitionOf(*instance);
				const Definition after = withInputs(*part, *next);
				for (const PinDecl& pin : now ? pinsOf(project, *now) : std::vector<PinDecl>())
				{
					if (after.pin(pin.id()))
						continue;
					const PinRef ref{ id, pin.id() };
					const auto net = std::find_if(nets.begin(), nets.end(), [&ref](const Net& n) { return std::find(n.pins.begin(), n.pins.end(), ref) != n.pins.end(); });
					if (net != nets.end() && (net->pins.size() > 1 || !net->wires.empty() || !net->labels.empty()))
					{
						const QString terminal = shown->terminal(project, ref);
						transaction.refuse(QStringLiteral("edit.inputWired"), { name, terminal.isEmpty() ? pin.name : terminal });
						return false;
					}
				}
				changes.emplace_back(id, *next);
			}
			if (changes.empty())
				return true;
			Definition* target = edited(transaction, block);
			if (!target)
				return false;
			for (const auto& [id, count] : changes)
			{
				Instance* instance = target->instance(id);
				const Definition* part = project.definition(instance->definition);
				const std::vector<QPoint> before = pinPoints(project, *instance);
				// A count equal to the gate's own is not kept, so the file stays as it was.
				instance->inputs = part && count == ownInputs(*part) ? 0 : count;
				const Definition* now = project.definitionOf(*instance);
				std::map<Id, QString> overrides = instance->terminalOverrides();
				for (auto it = overrides.begin(); it != overrides.end();)
					it = now && now->pin(it->first) ? std::next(it) : overrides.erase(it);
				instance->restoreTerminalOverrides(overrides);
				std::vector<QPoint> added;
				for (const QPoint& point : pinPoints(project, *instance))
					if (std::find(before.begin(), before.end(), point) == before.end())
						added.push_back(point);
				const Sheet* sheet = target->sheetOf(id);
				if (sheet && !added.empty())
				{
					const Id sheetId = sheet->id();
					splitAtPins(*target, sheetId, added, {});
					normalizeWires(project, *target, sheetId);
				}
			}
			return true;
		}

		// The instances of `instances` in `block` that are gates taking an input count (takesInputCount()).
		std::vector<Id> gatesAmong(const Project& project, const QUuid& block, const std::vector<Id>& instances)
		{
			std::vector<Id> gates;
			const Definition* shown = project.definition(block);
			for (const Id id : instances)
			{
				const Instance* instance = shown ? shown->instance(id) : nullptr;
				const Definition* part = instance ? project.definition(instance->definition) : nullptr;
				if (part && takesInputCount(*part))
					gates.push_back(id);
			}
			return gates;
		}

		// addContact() and removeContact(): the gates among `instances` change their input count by `step`, the others
		// their contact list by `contacts`.
		bool stepContactsOrInputs(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, int step,
								  const std::function<bool(const std::vector<Id>&)>& contacts)
		{
			const std::vector<Id> gates = gatesAmong(transaction.project(), block, instances);
			std::vector<Id> others;
			for (const Id id : instances)
				if (std::find(gates.begin(), gates.end(), id) == gates.end())
					others.push_back(id);
			if (!gates.empty()
				&& !changeInputs(transaction, block, gates, [&transaction, step](const QString& name, int current) -> std::optional<int> {
					   if (current + step < kMinInputs || current + step > kMaxInputs)
					   {
						   transaction.refuse(QStringLiteral("edit.inputCount"), { name, QString::number(kMinInputs), QString::number(kMaxInputs) });
						   return std::nullopt;
					   }
					   return current + step;
				   }))
				return false;
			return (!gates.empty() && others.empty()) || contacts(others);
		}
	}

	bool setInputCount(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, int count)
	{
		return changeInputs(transaction, block, instances, [count](const QString&, int) { return std::optional<int>(count); });
	}

	bool addContact(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances)
	{
		return stepContactsOrInputs(transaction, block, instances, 1, [&transaction, &block](const std::vector<Id>& ids) {
			return changeContacts(transaction, block, ids, [&transaction](const QString& name, const std::vector<bool>& current) -> std::optional<std::vector<bool>> {
				if (int(current.size()) >= kMaxContacts)
				{
					transaction.refuse(QStringLiteral("edit.contactCount"), { name, QString::number(kMaxContacts) });
					return std::nullopt;
				}
				std::vector<bool> next = current;
				next.push_back(current.empty() || current.back());	// a copy of the last contact's type
				return next;
			});
		});
	}

	bool removeContact(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances)
	{
		return stepContactsOrInputs(transaction, block, instances, -1, [&transaction, &block](const std::vector<Id>& ids) {
			return changeContacts(transaction, block, ids, [&transaction](const QString& name, const std::vector<bool>& current) -> std::optional<std::vector<bool>> {
				if (current.size() <= 1)
				{
					transaction.refuse(QStringLiteral("edit.lastContact"), { name });
					return std::nullopt;
				}
				return std::vector<bool>(current.begin(), current.end() - 1);
			});
		});
	}

	std::vector<SettingRangeVariant> settingRangeVariants(const Project& project, const std::vector<Project>& libraries, const Definition& part)
	{
		// The current setting's range of a part, when it is bounded on both sides.
		const auto rangeOf = [](const Definition& definition) -> std::optional<std::pair<double, double>> {
			const ParameterDecl* setting = definition.parameter(Keys::kCurrentSetting);
			if (!setting || !setting->minimum || !setting->maximum)
				return std::nullopt;
			return std::make_pair(*setting->minimum, *setting->maximum);
		};
		if (part.kind() != Definition::Kind::Part || part.behaviour == Keys::kContact || !rangeOf(part))
			return {};
		const QUuid family = part.variantOf.isNull() ? part.id() : part.variantOf;
		std::map<double, SettingRangeVariant> byMaximum;
		const auto collect = [&byMaximum, &family, &part, &rangeOf](const Project& source) {
			for (const auto& entry : source.definitions())
			{
				const Definition& member = entry.second;
				if (member.kind() != Definition::Kind::Part || member.behaviour != part.behaviour || (member.id() != family && member.variantOf != family))
					continue;
				if (const std::optional<std::pair<double, double>> range = rangeOf(member))
					byMaximum.emplace(range->second, SettingRangeVariant{ range->first, range->second, &member, &source });
			}
		};
		collect(project);
		for (const Project& library : libraries)
			collect(library);
		std::vector<SettingRangeVariant> result;
		if (byMaximum.size() < 2)
			return result;
		for (const auto& entry : byMaximum)
			result.push_back(entry.second);
		return result;
	}

	bool setSettingRange(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, double maximum, const std::vector<Project>& libraries)
	{
		if (instances.empty())
		{
			transaction.refuse(QStringLiteral("edit.noElements"));
			return false;
		}
		const Project& project = transaction.project();
		const Definition* shown = project.definition(block);
		if (!shown)
		{
			refuseUnknownDefinition(transaction, block);
			return false;
		}
		// Check every instance first, so a refusal changes nothing.
		std::vector<std::pair<Id, SettingRangeVariant>> swaps;
		for (Id id : instances)
		{
			const Instance* instance = shown->instance(id);
			if (!instance)
			{
				refuseUnknownElement(transaction, id);
				return false;
			}
			const Definition* part = project.definitionOf(*instance);
			if (!part)
			{
				refuseUnknownDefinition(transaction, instance->definition);
				return false;
			}
			const std::vector<SettingRangeVariant> family = settingRangeVariants(project, libraries, *part);
			const auto found = std::find_if(family.begin(), family.end(), [maximum](const SettingRangeVariant& member) { return member.maximum == maximum; });
			if (found == family.end())
			{
				transaction.refuse(QStringLiteral("edit.noSettingRange"), { localized(part->name, QStringLiteral("en")), QString::number(maximum) });
				return false;
			}
			if (found->definition->id() != part->id())
				swaps.emplace_back(id, *found);
		}
		for (const auto& swap : swaps)
			if (swap.second.source != &project && !embedDefinition(transaction, *swap.second.source, swap.second.definition->id()))
				return false;
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		for (const auto& [id, to] : swaps)
		{
			Instance* instance = target->instance(id);
			instance->definition = to.definition->id();
			const auto value = instance->parameters.find(Keys::kCurrentSetting);
			if (value == instance->parameters.end())
				continue;
			if (const double* setting = std::get_if<double>(&value->second))
				value->second = std::clamp(*setting, to.minimum, to.maximum);
		}
		return true;
	}

	bool parameterValueFits(const ParameterDecl& parameter, const ParameterValue& value)
	{
		const ParameterType type = parameterType(parameter);
		const bool numeric = type == ParameterType::Number || type == ParameterType::Integer;
		if (std::holds_alternative<Formula>(value))
			return numeric;
		const std::size_t expected = std::holds_alternative<Formula>(parameter.defaultValue) ? ParameterValue(0.0).index() : parameter.defaultValue.index();
		if (value.index() != expected)
			return false;
		const double* number = std::get_if<double>(&value);
		return type != ParameterType::Integer || !number || *number == std::floor(*number);
	}

	bool setParameter(Transaction& transaction, const QUuid& block, Id instance, const QString& key,
					  const std::optional<ParameterValue>& value)
	{
		const auto [i, definition] = placed(transaction, block, instance);
		if (!definition)
			return false;
		const ParameterDecl* decl = definition->parameter(key);
		if (!editable(transaction, key, decl ? &decl->exposure : nullptr))
			return false;
		// A colour parameter (T-163) takes "#rrggbb" only, stored in lower case.
		std::optional<ParameterValue> stored = value;
		if (value && decl->format == kColourFormat)
		{
			const QString* text = std::get_if<QString>(&*value);
			if (!text || !isColourValue(text->trimmed()))
			{
				transaction.refuse(QStringLiteral("edit.badColour"), { key, valueText(*value) });
				return false;
			}
			stored = ParameterValue(text->trimmed().toLower());
		}
		if (value && !parameterValueFits(*decl, *value))
		{
			transaction.refuse(QStringLiteral("edit.badParameterValue"), { key, valueText(*value) });
			return false;
		}
		// A formula must parse; the names it reads are resolved per instance when compiling (T-072).
		FormulaError error;
		if (const Formula* formula = value ? std::get_if<Formula>(&*value) : nullptr; formula && !FormulaExpression::parse(formula->text, &error))
		{
			transaction.refuse(QStringLiteral("edit.badFormula"), { key, valueText(*value), QString::number(error.position + 2), error.text });
			return false;
		}
		if (stored)
			i->parameters[key] = *stored;
		else
			i->parameters.erase(key);
		return true;
	}

	bool setParameter(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, const QString& key,
					  const std::optional<ParameterValue>& value)
	{
		if (instances.empty())
		{
			transaction.refuse(QStringLiteral("edit.noElements"));
			return false;
		}
		const Definition* target = edited(transaction, block);
		if (!target)
			return false;
		const Definition before = *target;
		for (Id instance : instances)
		{
			if (!setParameter(transaction, block, instance, key, value))
			{
				*transaction.edit(block) = before;	// a refused operation leaves the document unchanged
				return false;
			}
		}
		return true;
	}

	bool setBlockParameters(Transaction& transaction, const QUuid& block, const std::vector<ParameterDecl>& parameters)
	{
		const Definition* current = transaction.project().definition(block);
		if (!current)
		{
			refuseUnknownDefinition(transaction, block);
			return false;
		}
		if (current->kind() != Definition::Kind::Block)
		{
			transaction.refuse(QStringLiteral("edit.notBlock"), { block.toString(QUuid::WithoutBraces) });
			return false;
		}
		std::set<QString> keys;
		for (const ParameterDecl& decl : parameters)
		{
			if (!isFormulaName(decl.key))
			{
				transaction.refuse(QStringLiteral("edit.badParameterKey"), { decl.key });
				return false;
			}
			if (!keys.insert(decl.key).second)
			{
				transaction.refuse(QStringLiteral("edit.duplicateParameterKey"), { decl.key });
				return false;
			}
			// The default's kind must match the declared type; then the checks of an instance value apply to it.
			const ParameterValue& value = decl.defaultValue;
			bool kindFits = false;
			switch (parameterType(decl))
			{
			case ParameterType::Number:
			case ParameterType::Integer:
				kindFits = std::holds_alternative<double>(value) || std::holds_alternative<Formula>(value);
				break;
			case ParameterType::Boolean:
				kindFits = std::holds_alternative<bool>(value);
				break;
			case ParameterType::Text:
				kindFits = std::holds_alternative<QString>(value);
				break;
			case ParameterType::Choice:
				kindFits = !std::holds_alternative<Formula>(value);
				break;
			}
			if (!kindFits || !parameterValueFits(decl, value))
			{
				transaction.refuse(QStringLiteral("edit.badParameterValue"), { decl.key, valueText(value) });
				return false;
			}
			FormulaError error;
			if (const Formula* formula = std::get_if<Formula>(&value); formula && !FormulaExpression::parse(formula->text, &error))
			{
				transaction.refuse(QStringLiteral("edit.badFormula"), { decl.key, valueText(value), QString::number(error.position + 2), error.text });
				return false;
			}
			if (decl.minimum && decl.maximum && *decl.minimum > *decl.maximum)
			{
				transaction.refuse(QStringLiteral("edit.badParameterRange"),
								   { decl.key, QString::number(*decl.minimum), QString::number(*decl.maximum) });
				return false;
			}
		}
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		target->parameters = parameters;	// instance values stay, also those of keys no longer declared (orphans)
		return true;
	}

	bool setActionBinding(Transaction& transaction, const QUuid& block, Id instance, const QString& key,
						  const std::optional<ActionBinding>& binding)
	{
		const auto [i, definition] = placed(transaction, block, instance);
		if (!definition)
			return false;
		const auto decl = std::find_if(definition->actions.begin(), definition->actions.end(),
									   [&key](const ActionDecl& action) { return action.key == key; });
		if (!editable(transaction, key, decl != definition->actions.end() ? &decl->exposure : nullptr))
			return false;
		if (binding)
			i->actions[key] = *binding;
		else
			i->actions.erase(key);
		return true;
	}

	bool setActionBinding(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, const QString& key,
						  const std::optional<ActionBinding>& binding)
	{
		if (instances.empty())
		{
			transaction.refuse(QStringLiteral("edit.noElements"));
			return false;
		}
		const Definition* target = edited(transaction, block);
		if (!target)
			return false;
		const Definition before = *target;
		for (Id instance : instances)
		{
			if (!setActionBinding(transaction, block, instance, key, binding))
			{
				*transaction.edit(block) = before;	// a refused operation leaves the document unchanged
				return false;
			}
		}
		return true;
	}

	bool setAnalogValue(Transaction& transaction, const QUuid& block, Id instance, const QString& key, std::optional<double> value)
	{
		const auto [i, definition] = placed(transaction, block, instance);
		if (!definition)
			return false;
		const auto decl = std::find_if(definition->actions.begin(), definition->actions.end(),
									   [&key](const ActionDecl& action) { return action.key == key; });
		if (!editable(transaction, key, decl != definition->actions.end() ? &decl->exposure : nullptr))
			return false;
		if (decl->type != ActionType::Analog)
		{
			transaction.refuse(QStringLiteral("edit.notAnalogAction"), { key });
			return false;
		}
		const AnalogRange range = analogRange(*decl);
		if (value && (!std::isfinite(*value) || *value < range.minimum || *value > range.maximum))
		{
			transaction.refuse(QStringLiteral("edit.analogOutOfRange"),
							   { key, QString::number(*value), QString::number(range.minimum), QString::number(range.maximum) });
			return false;
		}
		if (value)
			i->analogValues[key] = *value;
		else
			i->analogValues.erase(key);
		return true;
	}

	bool setAnalogValue(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, const QString& key, std::optional<double> value)
	{
		if (instances.empty())
		{
			transaction.refuse(QStringLiteral("edit.noElements"));
			return false;
		}
		const Definition* target = edited(transaction, block);
		if (!target)
			return false;
		const Definition before = *target;
		for (Id instance : instances)
		{
			if (!setAnalogValue(transaction, block, instance, key, value))
			{
				*transaction.edit(block) = before;	// a refused operation leaves the document unchanged
				return false;
			}
		}
		return true;
	}

	bool setTerminalOverride(Transaction& transaction, const QUuid& block, PinRef pin, const QString& designation)
	{
		const auto [i, definition] = placed(transaction, block, pin.instance);
		if (!definition)
			return false;
		if (!pinOf(transaction.project(), *definition, pin.pin))
		{
			refuseUnknownElement(transaction, pin.pin);
			return false;
		}
		Definition* target = transaction.edit(block);
		if (target->setTerminalOverride(transaction.project(), pin, designation))
			return true;
		const Device* device = target->device(i->device());
		transaction.refuse(QStringLiteral("edit.terminalCollision"), { designation, device ? device->tag : QString() });
		return false;
	}

	namespace
	{
		QString sideText(PinSide side)
		{
			switch (side)
			{
			case PinSide::Left:
				return QStringLiteral("left");
			case PinSide::Right:
				return QStringLiteral("right");
			case PinSide::Top:
				return QStringLiteral("top");
			case PinSide::Bottom:
				return QStringLiteral("bottom");
			}
			return QString();
		}

		// The block whose appearance changes; nullptr (refused) when it is missing or not a block.
		Definition* editedBlock(Transaction& transaction, const QUuid& block)
		{
			Definition* target = edited(transaction, block);
			if (target && target->kind() != Definition::Kind::Block)
			{
				transaction.refuse(QStringLiteral("edit.notBlock"), { block.toString(QUuid::WithoutBraces) });
				return nullptr;
			}
			return target;
		}

		// Sets the appearance image; the resource of the image it replaces goes unless an image graphic or symbol image
		// still shows it (T-099).
		void replaceImage(Definition& block, const QString& image)
		{
			const QString old = block.appearance.image;
			block.appearance.image = image;
			if (old != image)
				dropUnusedResource(block, old);
		}

		// The pins of the block's instances moved: renews its content stamp, so the caches keyed by it notice (T-060).
		void renewStamp(Definition& block)
		{
			block.renewStamp();
		}
	}

	bool setAppearance(Transaction& transaction, const QUuid& block, const AppearanceChange& change)
	{
		Definition* target = editedBlock(transaction, block);
		if (!target)
			return false;
		const Project& project = transaction.project();
		if (change.size && (change.size->width() < 0 || change.size->height() < 0))
		{
			transaction.refuse(QStringLiteral("edit.badAppearance"), { QStringLiteral("size") });
			return false;
		}
		const std::map<Id, PinPlacement> ports = pinPlacements(project, *target);
		for (const auto& [id, placement] : change.pins)
		{
			if (!ports.count(id))
			{
				refuseUnknownElement(transaction, id);
				return false;
			}
			if (placement.offset < 0)
			{
				transaction.refuse(QStringLiteral("edit.badAppearance"), { QStringLiteral("offset") });
				return false;
			}
		}
		if (change.image && !change.image->isEmpty()
			&& std::none_of(target->resources.begin(), target->resources.end(), [&change](const Resource& r) { return r.id == *change.image; }))
		{
			transaction.refuse(QStringLiteral("edit.unknownResource"), { *change.image });
			return false;
		}

		// Two outer pins on one spot: refused when one of them is a pin the change places.
		std::map<Id, PinPlacement> placements = ports;
		for (const auto& [id, placement] : change.pins)
		{
			placements[id].side = placement.side;
			placements[id].offset = placement.offset;
		}
		for (const auto& [id, placement] : change.pins)
		{
			for (const auto& [other, at] : placements)
			{
				if (other != id && at.side == placement.side && at.offset == placement.offset)
				{
					transaction.refuse(QStringLiteral("edit.pinPositionTaken"), { sideText(placement.side), QString::number(placement.offset) });
					return false;
				}
			}
		}

		const BlockAppearance before = target->appearance;
		if (change.size)
			target->appearance.size = *change.size;
		if (change.title)
			target->appearance.title = *change.title;
		if (change.description)
			target->appearance.description = *change.description;
		for (const auto& [id, placement] : change.pins)
			target->appearance.pins[id] = placements[id];
		if (change.image)
			replaceImage(*target, *change.image);
		if (!(target->appearance.size == before.size) || !(target->appearance.pins == before.pins))
			renewStamp(*target);
		return true;
	}

	QString setImage(Transaction& transaction, const QUuid& block, const Resource& image)
	{
		Definition* target = editedBlock(transaction, block);
		if (!target)
			return QString();
		const auto used = [target](const QString& id) {
			return std::any_of(target->resources.begin(), target->resources.end(), [&id](const Resource& r) { return r.id == id; });
		};
		Resource resource = image;
		if (resource.id.isEmpty())
		{
			for (int number = 1; resource.id.isEmpty(); ++number)
				if (!used(QStringLiteral("image%1").arg(number)))
					resource.id = QStringLiteral("image%1").arg(number);
		}
		else if (used(resource.id))
		{
			transaction.refuse(QStringLiteral("edit.resourceIdTaken"), { resource.id });
			return QString();
		}
		target->resources.push_back(resource);
		replaceImage(*target, resource.id);
		return resource.id;
	}
}
