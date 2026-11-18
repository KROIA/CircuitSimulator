// @file BlockOperations.cpp
// @brief Create a block from a selection and dissolve a block instance (T-076).
//
// Both edits keep the connectivity of the sheet. They build the result on a scratch copy of the block, check it against
// the nets before (each net of the result joins items of one net before only, and with `complete` each net before is
// one net again) and try the next position when a new pin or wire touches a foreign net.
#include "edit/BlockOperations.h"
#include "edit/Operations.h"
#include "model/Keys.h"
#include "model/Wires.h"
#include <algorithm>
#include <cstdlib>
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

		constexpr int kSearchRadius = 4;	// grid steps the search for a free position moves away from the first choice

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

		// The nets of one sheet of `block`: each net of the block cut down to the pins and wires of that sheet (a net that
		// labels join across sheets keeps only its part here).
		std::vector<Net> sheetNets(const Project& project, const Definition& block, Id sheet)
		{
			std::set<Id> here;
			if (const Sheet* s = block.sheet(sheet))
			{
				for (const Instance& instance : s->instances())
					here.insert(instance.id());
				for (const Wire& wire : s->wires())
					here.insert(wire.id());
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
				if (!part.pins.empty() || !part.wires.empty())
					result.push_back(std::move(part));
			}
			return result;
		}

		// The net each pin and wire is meant to belong to (an index); items without one are not checked.
		struct Groups
		{
			std::map<PinRef, int> pins;
			std::map<Id, int> wires;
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

		// Adds the first route from `from` to a point of `targets` that keeps the groups; the new wire gets `group`.
		// Returns its id, 0 when none does.
		Id addRoute(const Project& project, Definition& block, Id sheet, Groups& groups, int group, const QPoint& from, const Points& targets,
					const QPoint& leave)
		{
			for (const QPoint& to : targets)
			{
				for (const Points& route : routes(from, to, leave))
				{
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

		// Shortens the wires `trimmed` of a sheet at loose ends (touching no pin and no other wire) back to the last point
		// something touches; a wire with nothing left goes. Repeats until no listed wire has a loose end.
		void trimLooseEnds(const Project& project, Definition& block, Id sheet, const std::set<Id>& trimmed)
		{
			std::vector<QPoint> pins;
			for (const auto& pin : sheetPins(project, *block.sheet(sheet)))
				pins.push_back(pin.second);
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

		// The instance origins, pin points and wire points of the listed elements of a sheet (all for an empty filter).
		Extent extentOf(const Project& project, const Sheet& sheet, const std::set<Id>* instances, const std::set<Id>* wires)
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
			double along = 0;						// centre of the cut along the side
			QString name;
			Id port = 0;							// port instance id in the new block
		};

		QString portNameOf(const QString& tag, const QString& pin)
		{
			QString name = tag.isEmpty() ? pin : tag + QLatin1Char('_') + pin;
			name.replace(QLatin1Char('/'), QLatin1Char('_'));
			name.replace(QLatin1Char('.'), QLatin1Char('_'));
			return name.trimmed();
		}
	}

	Id createBlockFromSelection(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, const QString& name,
								const std::vector<Project>& libraries)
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
		for (Id id : elements)
		{
			const auto holder = std::find_if(source->sheets().begin(), source->sheets().end(), [id](const Sheet& s) {
				return std::any_of(s.instances().begin(), s.instances().end(), [id](const Instance& i) { return i.id() == id; })
					|| std::any_of(s.wires().begin(), s.wires().end(), [id](const Wire& w) { return w.id() == id; });
			});
			if (id == 0 || holder == source->sheets().end())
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
			(source->instance(id) ? instances : wires).insert(id);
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
		}
		std::vector<bool> inner(nets.size(), false);
		for (std::size_t n = 0; n < nets.size(); ++n)
			inner[n] = std::any_of(nets[n].pins.begin(), nets[n].pins.end(), [&](const PinRef& p) { return instances.count(p.instance) != 0; })
				|| std::any_of(nets[n].wires.begin(), nets[n].wires.end(), [&](Id w) { return wires.count(w) != 0; });

		// The rest of the sheet: its pieces of a cut net that have no pin move into the block too.
		Definition rest = *source;
		for (Id id : instances)
			rest.remove(id);
		for (Id id : wires)
			rest.remove(id);
		std::vector<Net> pieces = sheetNets(project, rest, sheet);
		std::map<int, Cut> cuts;
		for (std::size_t k = 0; k < pieces.size(); ++k)
		{
			const Net& piece = pieces[k];
			const int n = !piece.pins.empty() ? before.pins.at(piece.pins.front()) : before.wires.at(piece.wires.front());
			if (!inner[std::size_t(n)])
				continue;
			if (piece.pins.empty())
			{
				for (Id wire : piece.wires)
				{
					wires.insert(wire);
					rest.remove(wire);
				}
				continue;
			}
			cuts[n].net = n;
			cuts[n].pieces.push_back(k);
		}

		// Where the cut nets touch the selection; the wires outside that ran to it are trimmed later.
		const Sheet& content = *source->sheet(sheet);
		std::map<PinRef, QPoint> pinPoint;
		for (const auto& [pin, point] : sheetPins(project, content))
			pinPoint[pin] = point;
		std::set<Id> touchedOutside;
		for (auto& [n, cut] : cuts)
		{
			std::vector<Item> insideItems;
			std::vector<Item> outsideItems;
			for (const PinRef& pin : nets[std::size_t(n)].pins)
				(instances.count(pin.instance) ? insideItems : outsideItems).push_back(Item{ nullptr, pinPoint[pin], 0 });
			for (Id wire : nets[std::size_t(n)].wires)
				(wires.count(wire) ? insideItems : outsideItems).push_back(Item{ &source->wire(wire)->points, QPoint(), wire });
			std::set<std::pair<int, int>> found;
			for (const Item& outside : outsideItems)
			{
				std::set<std::pair<int, int>> mine;
				for (const Item& item : insideItems)
					touches(item, outside, mine);
				if (!mine.empty() && outside.wire)
					touchedOutside.insert(outside.wireId);
				found.insert(mine.begin(), mine.end());
			}
			for (const auto& [x, y] : found)
				cut.points.push_back(QPoint(x, y));
		}

		const Extent box = extentOf(project, content, &instances, &wires);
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
			const auto nearest = std::min_element(std::begin(distances), std::end(distances),
												  [](const auto& a, const auto& b) { return a.first < b.first; });
			cut.side = nearest->second;
			cut.along = cut.side == PinSide::Left || cut.side == PinSide::Right ? y : x;
		}

		// Ports: one per cut net, ordered by side and along it; names from the outer terminals, else the inner ones.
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
			for (const std::vector<PinRef>* list : { &outerPins, &innerPins })
			{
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
		normalizeWires(project, created, inside);	// segment form (T-129)
		if (!transaction.addDefinition(created))
			return giveUp({});
		const Definition& placedBlock = *project.definition(created.id());
		const std::vector<PinDecl> blockPins = pinsOf(project, placedBlock);

		// The sheet without the elements and their devices.
		Definition base = rest;
		for (const auto& [device, unused] : deviceMap)
		{
			CS_UNUSED(unused);
			base.remove(device);
		}
		const QString tag = freeTag(base, created.tagLetter);
		Groups outerGroups;
		for (const auto& [pin, n] : before.pins)
			if (!instances.count(pin.instance))
				outerGroups.pins[pin] = n;
		for (const auto& [wire, n] : before.wires)
			if (!wires.count(wire))
				outerGroups.wires[wire] = n;

		for (const QPoint& shift : shifts(kSearchRadius))
		{
			Definition scratch = base;
			Instance placed;
			placed.definition = created.id();
			placed.position = box.topLeft() + shift;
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
					if (addRoute(project, scratch, sheet, groups, cut->net, from, targets, outward(cut->side)) == 0)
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
			trimLooseEnds(project, scratch, sheet, touchedOutside);
			if (!keepsGroups(project, scratch, sheet, groups, true))
				continue;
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
			if (s.instances().empty() && s.wires().empty())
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
		// A side is open when its net has nothing but the block's pins or the ports.
		const auto outerOpen = [&](int n) {
			const Net& net = outerNets[std::size_t(n)];
			return net.wires.empty() && std::all_of(net.pins.begin(), net.pins.end(), [instance](const PinRef& p) { return p.instance == instance; });
		};
		const auto innerOpen = [&](int n) {
			const Net& net = innerNets[std::size_t(n)];
			return net.wires.empty() && std::all_of(net.pins.begin(), net.pins.end(), [&ports](const PinRef& p) { return ports.count(p.instance) != 0; });
		};

		// The content's top-left corner goes to the instance's position.
		std::set<Id> contentInstances;
		std::set<Id> contentWires;
		if (content)
		{
			for (const Instance& i : content->instances())
				if (!ports.count(i.id()))
					contentInstances.insert(i.id());
			for (const Wire& w : content->wires())
				contentWires.insert(w.id());
		}
		const Extent inside = content ? extentOf(project, *content, &contentInstances, &contentWires) : Extent();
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
		const Extent around = extentOf(project, *rest.sheet(sheet), nullptr, nullptr);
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
		}
		std::map<PinRef, int> innerPinGroups;
		std::map<Id, int> innerWireGroups;
		for (std::size_t n = 0; n < innerNets.size(); ++n)
		{
			for (const PinRef& pin : innerNets[n].pins)
				innerPinGroups[pin] = find(int(outerNets.size() + n));
			for (Id wire : innerNets[n].wires)
				innerWireGroups[wire] = find(int(outerNets.size() + n));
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
			return added;
		}
		transaction.refuse(QStringLiteral("edit.noFreePlacement"), { QString::number(instance) });
		return {};
	}
}
