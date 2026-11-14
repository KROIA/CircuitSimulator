// @file Operations.cpp
// @brief Edit operations on a transaction.
#include "edit/Operations.h"
#include "model/Keys.h"
#include <algorithm>
#include <cmath>
#include <map>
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
			const Definition* definition = transaction.project().definition(i->definition);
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
			if (const Definition* definition = project.definition(instance.definition))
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

		// Moves instances and wires of one sheet (see moveElements).
		void transformSheet(const Project& project, Definition& block, Id sheet, const std::set<Id>& instances, std::set<Id> whole,
							const Transform& transform)
		{
			const Sheet& s = *block.sheet(sheet);
			std::set<std::pair<int, int>> movedPins;
			for (const Instance& i : s.instances())
				if (instances.count(i.id()))
					for (const QPoint& p : pinPoints(project, i))
						movedPins.insert(keyOf(p));
			const auto attached = [&](const QPoint& p) {
				if (movedPins.count(keyOf(p)))
					return true;
				return std::any_of(whole.begin(), whole.end(), [&](Id w) { return onWire(p, block.wire(w)->points); });
			};
			// A wire whose ends all sit on moved things moves as a whole; that can take further wires along.
			for (bool grown = true; grown;)
			{
				grown = false;
				for (const Wire& w : s.wires())
					if (!whole.count(w.id()) && !w.points.empty() && attached(w.points.front()) && attached(w.points.back()))
						grown = whole.insert(w.id()).second || grown;
			}
			struct Follow
			{
				Id wire;
				bool back;	// the last point follows, else the first
			};
			std::vector<Follow> follows;
			std::set<Id> touched = whole;
			for (const Wire& w : s.wires())
			{
				if (whole.count(w.id()) || w.points.size() < 2)
					continue;
				const bool front = attached(w.points.front());
				if (front || attached(w.points.back()))
				{
					follows.push_back({ w.id(), !front });
					touched.insert(w.id());
				}
			}

			for (Id w : whole)
				for (QPoint& p : block.wire(w)->points)
					p = transform(p);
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
		}

		// The listed instances and wires, by sheet.
		struct Selection
		{
			std::set<Id> instances;
			std::set<Id> wires;
		};

		// Refused for an empty list or an id that is neither an instance nor a wire of the block.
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
				const auto sheet = std::find_if(block.sheets().begin(), block.sheets().end(), [id](const Sheet& s) {
					return std::any_of(s.instances().begin(), s.instances().end(), [id](const Instance& i) { return i.id() == id; })
						|| std::any_of(s.wires().begin(), s.wires().end(), [id](const Wire& w) { return w.id() == id; });
				});
				if (id == 0 || sheet == block.sheets().end())
				{
					transaction.refuse(QStringLiteral("edit.notMovable"), { QString::number(id) });
					return std::nullopt;
				}
				Selection& selection = sheets[sheet->id()];
				(block.instance(id) ? selection.instances : selection.wires).insert(id);
			}
			return sheets;
		}

		// Rotate and mirror turn about the origin of the selection's first instance (lowest id), else the first point
		// of its first wire. The pivot stays put, so four quarter turns or two mirrors give the selection back exactly.
		QPoint pivotOf(const Definition& block, const Selection& selection)
		{
			if (!selection.instances.empty())
				return block.instance(*selection.instances.begin())->position;
			const Wire& first = *block.wire(*selection.wires.begin());
			return first.points.empty() ? QPoint() : first.points.front();
		}

		// Moves the listed elements of each sheet by the transform `transformOf` gives for that sheet's selection.
		template<typename TransformOf>
		bool transformElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, TransformOf transformOf)
		{
			Definition* target = edited(transaction, block);
			if (!target)
				return false;
			const std::optional<std::map<Id, Selection>> sheets = selectionOf(transaction, *target, elements);
			if (!sheets)
				return false;
			for (const auto& [sheet, selection] : *sheets)
				transformSheet(transaction.project(), *target, sheet, selection.instances, selection.wires, transformOf(*target, selection));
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
		const Definition* placedDefinition = transaction.project().definition(instance.definition);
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
		const Id id = target->addInstance(sheet, added);
		if (id != 0 && instance.device() == 0 && !placedDefinition->tagLetter.isEmpty())
			target->setDevice(id, target->addDevice(freeTag(*target, placedDefinition->tagLetter)));
		if (id != 0)
			splitAtPins(*target, sheet, pinPoints(transaction.project(), *target->instance(id)), {});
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
		if (!source || source->sheets().empty() || (source->sheets().front().instances().empty() && source->sheets().front().wires().empty()))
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
					const Definition* definition = project.definition(instance.definition);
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
			const Id id = addWire(transaction, block, sheet, wire);
			if (id == 0)
			{
				*target = before;
				return {};
			}
			wires.insert(id);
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
		instances.insert(instances.end(), wires.begin(), wires.end());
		return instances;
	}

	bool moveElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, const QPoint& offset)
	{
		return transformElements(transaction, block, elements, [&offset](const Definition&, const Selection&) {
			Transform transform;
			transform.offset = offset;
			return transform;
		});
	}

	bool rotateElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, int steps)
	{
		return transformElements(transaction, block, elements, [steps](const Definition& target, const Selection& selection) {
			Transform transform;
			transform.pivot = pivotOf(target, selection);
			transform.turns = (steps % 4 + 4) % 4;
			return transform;
		});
	}

	bool mirrorElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements)
	{
		return transformElements(transaction, block, elements, [](const Definition& target, const Selection& selection) {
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

		// The points that move (old -> new position): the vertex, and each neighbour that slides across with it.
		std::vector<std::pair<QPoint, QPoint>> moved{ { from, to } };
		// One side of the vertex, its points listed from the vertex outwards. The neighbour slides across when it is a
		// corner whose other segment runs across the moved one (that segment only gets longer or shorter); a wire end,
		// or a point the wire runs straight through, stays put and gets a bend towards the vertex instead (returned).
		const auto followSide = [&](std::vector<QPoint>& side) -> std::optional<QPoint> {
			if (side.empty())
				return std::nullopt;
			const QPoint neighbour = side.front();
			const bool horizontal = neighbour.y() == from.y();
			const QPoint across = horizontal ? QPoint(neighbour.x(), to.y()) : QPoint(to.x(), neighbour.y());
			if (across == neighbour)
				return std::nullopt;
			const bool corner = side.size() >= 2
				&& (horizontal ? side[1].x() == neighbour.x() && side[1].y() != neighbour.y()
							   : side[1].y() == neighbour.y() && side[1].x() != neighbour.x());
			if (!corner)
				return across;
			moved.push_back({ neighbour, across });
			side.front() = across;
			return std::nullopt;
		};
		std::vector<QPoint> before(old.rbegin() + (count - vertex), old.rend());	// vertex - 1 down to 0
		std::vector<QPoint> after(old.begin() + vertex + 1, old.end());
		const std::optional<QPoint> bendBefore = followSide(before);
		const std::optional<QPoint> bendAfter = followSide(after);
		std::vector<QPoint> points(before.rbegin(), before.rend());
		if (bendBefore)
			points.push_back(*bendBefore);
		points.push_back(to);
		if (bendAfter)
			points.push_back(*bendAfter);
		points.insert(points.end(), after.begin(), after.end());

		// A moved point on a pin is the wire's connection to the part (placing splits wires there, so such a point is
		// a wire end): it is not dragged off the pin; moving the part moves it.
		std::set<std::pair<int, int>> pins;
		for (const Instance& i : home->instances())
			for (const QPoint& p : pinPoints(transaction.project(), i))
				pins.insert(keyOf(p));
		for (const auto& move : moved)
			if (pins.count(keyOf(move.first)))
			{
				const auto index = std::find(old.begin(), old.end(), move.first) - old.begin();
				transaction.refuse(QStringLiteral("edit.wireVertexOnPin"), { QString::number(wire), QString::number(index) });
				return false;
			}

		simplify(points, 0);
		if (std::all_of(points.begin(), points.end(), [&points](const QPoint& p) { return p == points.front(); }))
		{
			transaction.refuse(QStringLiteral("edit.wireTooShort"), { QStringLiteral("1") });
			return false;
		}

		// Ends of other wires keep their connection: one on a moved point goes with it, one inside a segment next to the
		// vertex goes across with that segment (where a bend was added, onto the part of the segment that moved).
		const auto newPlace = [&](const QPoint& p) -> std::optional<QPoint> {
			for (const auto& move : moved)
				if (p == move.first)
					return move.second;
			for (int side : { -1, 1 })
			{
				const int other = vertex + side;
				if (other < 0 || other >= count || !onSegment(p, old[std::size_t(other)], from))
					continue;
				return old[std::size_t(other)].y() == from.y() ? QPoint(p.x(), to.y()) : QPoint(to.x(), p.y());
			}
			return std::nullopt;
		};
		struct Follow
		{
			Id wire;
			bool back;	// the last point follows, else the first
			QPoint to;
		};
		std::vector<Follow> follows;
		for (const Wire& w : home->wires())
		{
			if (w.id() == wire || w.points.size() < 2)
				continue;
			if (const std::optional<QPoint> front = newPlace(w.points.front()); front && *front != w.points.front())
				follows.push_back({ w.id(), false, *front });
			if (const std::optional<QPoint> back = newPlace(w.points.back()); back && *back != w.points.back())
				follows.push_back({ w.id(), true, *back });
		}

		target->wire(wire)->points = points;
		for (const Follow& follow : follows)
		{
			std::vector<QPoint>& others = target->wire(follow.wire)->points;
			if (follow.back)
				std::reverse(others.begin(), others.end());
			reroute(others, follow.to, others[1] - others[0]);
			if (follow.back)
				std::reverse(others.begin(), others.end());
		}
		return true;
	}

	Id addWire(Transaction& transaction, const QUuid& block, Id sheet, const Wire& wire)
	{
		// D-037: at least two points, every segment horizontal or vertical.
		if (wire.points.size() < 2)
		{
			transaction.refuse(QStringLiteral("edit.wireTooShort"), { QString::number(wire.points.size()) });
			return 0;
		}
		for (std::size_t k = 1; k < wire.points.size(); ++k)
		{
			const QPoint& a = wire.points[k - 1];
			const QPoint& b = wire.points[k];
			if (a.x() != b.x() && a.y() != b.y())
			{
				transaction.refuse(QStringLiteral("edit.wireNotOrthogonal"),
								   { QString::number(a.x()), QString::number(a.y()), QString::number(b.x()), QString::number(b.y()) });
				return 0;
			}
		}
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
		return target->addWire(sheet, wire);
	}

	bool deleteElement(Transaction& transaction, const QUuid& block, Id element)
	{
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		if (element != 0 && target->device(element))
			for (const Sheet& s : target->sheets())
				for (const Instance& i : s.instances())
					if (i.device() == element)
						target->setDevice(i.id(), 0);
		// The model's other refusal, a device in use, cannot happen after unbinding.
		if (target->remove(element))
			return true;
		refuseUnknownElement(transaction, element);
		return false;
	}

	bool deleteElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements)
	{
		if (elements.empty())
		{
			transaction.refuse(QStringLiteral("edit.noElements"));
			return false;
		}
		const Definition* target = edited(transaction, block);
		if (!target)
			return false;
		const Definition before = *target;
		for (Id element : elements)
		{
			if (!deleteElement(transaction, block, element))
			{
				*transaction.edit(block) = before;	// a refused operation leaves the document unchanged
				return false;
			}
		}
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
		if (value)
			i->parameters[key] = *value;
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

		// Sets the appearance image; the resource of the image it replaces goes (only the image uses resources so far).
		void replaceImage(Definition& block, const QString& image)
		{
			const QString old = block.appearance.image;
			block.appearance.image = image;
			if (old.isEmpty() || old == image)
				return;
			block.resources.erase(std::remove_if(block.resources.begin(), block.resources.end(),
												 [&old](const Resource& resource) { return resource.id == old; }),
								  block.resources.end());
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
