// @file Definition.cpp
// @brief Ids and hard invariants, connectivity and terminal designations of a definition.
#include "model/Definition.h"
#include "model/Binding.h"
#include "model/Keys.h"
#include "model/Project.h"
#include <QRegularExpression>
#include <atomic>
#include <functional>
#include <numeric>
#include <set>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		template <typename Items>
		auto findById(Items& items, Id id) -> decltype(&items.front())
		{
			for (auto& item : items)
				if (item.id() == id)
					return &item;
			return nullptr;
		}

		template <typename Items>
		bool eraseById(Items& items, Id id)
		{
			const auto it = std::find_if(items.begin(), items.end(), [id](const auto& item) { return item.id() == id; });
			if (it == items.end())
				return false;
			items.erase(it);
			return true;
		}

		// The instance's value, else the definition's default; nullptr when the definition has no such parameter.
		const ParameterValue* parameterValue(const Definition& definition, const Instance& instance, const QString& key)
		{
			const auto it = instance.parameters.find(key);
			if (it != instance.parameters.end())
				return &it->second;
			const ParameterDecl* decl = definition.parameter(key);
			return decl ? &decl->defaultValue : nullptr;
		}

		bool isTimer(const Definition& definition, const Instance& instance)
		{
			if (definition.behaviour != Keys::kCoil)
				return false;
			const ParameterValue* timing = parameterValue(definition, instance, Keys::kTiming);
			return timing && std::holds_alternative<QString>(*timing) && std::get<QString>(*timing) != Keys::kNoTiming;
		}

		bool isNormallyOpen(const Definition& definition, const Instance& instance)
		{
			const ParameterValue* value = parameterValue(definition, instance, Keys::kNormallyOpen);
			return !value || !std::holds_alternative<bool>(*value) || std::get<bool>(*value);
		}

		// p lies on the segment a-b (end points included).
		bool onSegment(const QPoint& p, const QPoint& a, const QPoint& b)
		{
			const qint64 cross = qint64(p.x() - a.x()) * (b.y() - a.y()) - qint64(p.y() - a.y()) * (b.x() - a.x());
			return cross == 0
				&& p.x() >= std::min(a.x(), b.x()) && p.x() <= std::max(a.x(), b.x())
				&& p.y() >= std::min(a.y(), b.y()) && p.y() <= std::max(a.y(), b.y());
		}
	}

	const ParameterDecl* Definition::parameter(const QString& key) const
	{
		for (const ParameterDecl& decl : parameters)
			if (decl.key == key)
				return &decl;
		return nullptr;
	}

	quint64 Definition::newStamp()
	{
		static std::atomic<quint64> last{ 0 };
		return ++last;
	}

	bool Definition::isUsed(Id id) const
	{
		return pin(id) || sheet(id) || device(id) || sheetOf(id);
	}

	Id Definition::claim(Id id)
	{
		if (id == 0)
			id = m_nextId;
		else if (isUsed(id))
			return 0;
		m_nextId = std::max(m_nextId, id + 1);
		return id;
	}

	Id Definition::addPin(const PinDecl& pin, Id id)
	{
		if (m_kind != Kind::Part || !(id = claim(id)))
			return 0;
		m_pins.push_back(pin);
		m_pins.back().m_id = id;
		touch();
		return id;
	}

	bool Definition::setPins(const std::vector<std::pair<Id, PinDecl>>& pins)
	{
		if (m_kind != Kind::Part)
			return false;
		std::set<Id> listed;
		for (const auto& [id, pin] : pins)
			if (id != 0 && (!this->pin(id) || !listed.insert(id).second))
				return false;
		std::vector<PinDecl> replaced;
		replaced.reserve(pins.size());
		for (const auto& [id, pin] : pins)
		{
			replaced.push_back(pin);
			replaced.back().m_id = id != 0 ? id : m_nextId++;
		}
		m_pins = std::move(replaced);
		touch();
		return true;
	}

	Id Definition::addSheet(const QString& name, Id id)
	{
		if (m_kind != Kind::Block || !(id = claim(id)))
			return 0;
		m_sheets.emplace_back();
		m_sheets.back().m_id = id;
		m_sheets.back().name = name;
		touch();
		return id;
	}

	Id Definition::addDevice(const QString& tag, Id id)
	{
		Device device;
		device.tag = tag;
		return addDevice(device, id);
	}

	Id Definition::addDevice(const Device& device, Id id)
	{
		if (m_kind != Kind::Block || !(id = claim(id)))
			return 0;
		m_devices.push_back(device);
		m_devices.back().m_id = id;
		touch();
		return id;
	}

	bool isSheetFormat(const QString& name)
	{
		static const QRegularExpression paper(QStringLiteral("^A[0-4]-(portrait|landscape)$"));
		return name == QLatin1String("none") || paper.match(name).hasMatch();
	}

	QString titleBlockStyleName(TitleBlockStyle style)
	{
		switch (style)
		{
		case TitleBlockStyle::None:
			return QStringLiteral("none");
		case TitleBlockStyle::Compact:
			return QStringLiteral("compact");
		case TitleBlockStyle::Iso:
			break;
		}
		return QStringLiteral("iso");
	}

	std::optional<TitleBlockStyle> titleBlockStyleOf(const QString& name)
	{
		for (const TitleBlockStyle style : { TitleBlockStyle::None, TitleBlockStyle::Compact, TitleBlockStyle::Iso })
			if (name == titleBlockStyleName(style))
				return style;
		return std::nullopt;
	}

	Id Definition::addWire(Id sheetId, const Wire& wire, Id id)
	{
		Sheet* target = sheet(sheetId);
		if (!target || target->kind != Sheet::Kind::Schematic || !(id = claim(id)))
			return 0;
		target->m_wires.push_back(wire);
		target->m_wires.back().m_id = id;
		return id;
	}

	Id Definition::addInstance(Id sheetId, const Instance& instance, Id id)
	{
		Sheet* target = sheet(sheetId);
		if (!target || target->kind != Sheet::Kind::Schematic || (instance.device() != 0 && !device(instance.device())) || !(id = claim(id)))
			return 0;
		target->m_instances.push_back(instance);
		target->m_instances.back().m_id = id;
		return id;
	}

	Id Definition::addLabel(Id sheetId, const Label& label, Id id)
	{
		Sheet* target = sheet(sheetId);
		if (!target || target->kind != Sheet::Kind::Schematic || !(id = claim(id)))
			return 0;
		target->m_labels.push_back(label);
		target->m_labels.back().m_id = id;
		return id;
	}

	Id Definition::addGraphic(Id sheetId, const Graphic& graphic, Id id)
	{
		Sheet* target = sheet(sheetId);
		if (!target || target->kind != Sheet::Kind::Schematic || !(id = claim(id)))
			return 0;
		target->m_graphics.push_back(graphic);
		target->m_graphics.back().m_id = id;
		return id;
	}

	bool Definition::setGraphicOrder(Id sheetId, const std::vector<Id>& order)
	{
		Sheet* target = sheet(sheetId);
		if (!target || order.size() != target->m_graphics.size())
			return false;
		std::vector<Graphic> sorted;
		sorted.reserve(order.size());
		for (Id id : order)
		{
			const Graphic* found = findById(target->m_graphics, id);
			if (!found || std::any_of(sorted.begin(), sorted.end(), [id](const Graphic& g) { return g.id() == id; }))
				return false;
			sorted.push_back(*found);
		}
		target->m_graphics = std::move(sorted);
		return true;
	}

	bool Definition::remove(Id id)
	{
		if (id == 0)
			return false;
		touch();
		if (eraseById(m_sheets, id))
			return true;
		for (Sheet& s : m_sheets)
			if (eraseById(s.m_instances, id) || eraseById(s.m_wires, id) || eraseById(s.m_labels, id) || eraseById(s.m_graphics, id))
				return true;
		for (const Sheet& s : m_sheets)
			for (const Instance& i : s.m_instances)
				if (i.device() == id)
					return false;	// device in use
		return eraseById(m_devices, id);
	}

	bool Definition::setDevice(Id instanceId, Id deviceId)
	{
		Instance* target = instance(instanceId);
		if (!target || (deviceId != 0 && !device(deviceId)))
			return false;
		target->m_device = deviceId;
		return true;
	}

	const PinDecl* Definition::pin(Id id) const { return findById(m_pins, id); }
	const Sheet* Definition::sheet(Id id) const { return findById(m_sheets, id); }
	const Device* Definition::device(Id id) const { return findById(m_devices, id); }
	// The non-const accessors hand out the element to change: they renew the stamp.
	Sheet* Definition::sheet(Id id)
	{
		touch();
		return findById(m_sheets, id);
	}

	Device* Definition::device(Id id)
	{
		touch();
		return findById(m_devices, id);
	}

	const Instance* Definition::instance(Id id) const
	{
		for (const Sheet& s : m_sheets)
			if (const Instance* found = findById(s.m_instances, id))
				return found;
		return nullptr;
	}

	const Wire* Definition::wire(Id id) const
	{
		for (const Sheet& s : m_sheets)
			if (const Wire* found = findById(s.m_wires, id))
				return found;
		return nullptr;
	}

	Instance* Definition::instance(Id id)
	{
		touch();
		return const_cast<Instance*>(std::as_const(*this).instance(id));
	}

	Wire* Definition::wire(Id id)
	{
		touch();
		return const_cast<Wire*>(std::as_const(*this).wire(id));
	}

	const Label* Definition::label(Id id) const
	{
		for (const Sheet& s : m_sheets)
			if (const Label* found = findById(s.m_labels, id))
				return found;
		return nullptr;
	}

	const Graphic* Definition::graphic(Id id) const
	{
		for (const Sheet& s : m_sheets)
			if (const Graphic* found = findById(s.m_graphics, id))
				return found;
		return nullptr;
	}

	Label* Definition::label(Id id)
	{
		touch();
		return const_cast<Label*>(std::as_const(*this).label(id));
	}

	Graphic* Definition::graphic(Id id)
	{
		touch();
		return const_cast<Graphic*>(std::as_const(*this).graphic(id));
	}

	const Sheet* Definition::sheetOf(Id element) const
	{
		if (element == 0)
			return nullptr;
		for (const Sheet& s : m_sheets)
			if (findById(s.m_instances, element) || findById(s.m_wires, element) || findById(s.m_labels, element) || findById(s.m_graphics, element))
				return &s;
		return nullptr;
	}

	bool usesResource(const Definition& definition, const QString& resource)
	{
		if (resource.isEmpty())
			return false;
		if (definition.appearance.image == resource)
			return true;
		const std::function<bool(const std::vector<SymbolShape>&)> inShapes = [&](const std::vector<SymbolShape>& shapes) {
			return std::any_of(shapes.begin(), shapes.end(), [&](const SymbolShape& shape) {
				return (shape.type == SymbolShape::Type::Image && shape.resource == resource) || inShapes(shape.shapes);
			});
		};
		for (const auto& [standard, symbol] : definition.symbols)
			if (inShapes(symbol.shapes))
				return true;
		for (const Sheet& s : definition.sheets())
			for (const Graphic& g : s.graphics())
				if (inShapes({ g.shape }))
					return true;
		return false;
	}

	std::vector<QString> imageResources(const SymbolShape& shape)
	{
		std::vector<QString> resources;
		if (shape.type == SymbolShape::Type::Image && !shape.resource.isEmpty())
			resources.push_back(shape.resource);
		for (const SymbolShape& child : shape.shapes)
			for (const QString& resource : imageResources(child))
				resources.push_back(resource);
		return resources;
	}

	void dropUnusedResource(Definition& definition, const QString& resource)
	{
		if (resource.isEmpty() || usesResource(definition, resource))
			return;
		std::vector<Resource>& resources = definition.resources;
		resources.erase(std::remove_if(resources.begin(), resources.end(), [&resource](const Resource& r) { return r.id == resource; }), resources.end());
	}

	std::vector<Net> Definition::nets(const Project& project) const
	{
		CS_MODEL_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		// Items of the whole block, sheet by sheet: the pins of its instances, then its wires, then its labels.
		// Union-find over item indexes.
		enum class ItemKind
		{
			Pin,
			Wire,
			Label
		};
		struct Item
		{
			ItemKind kind;
			PinRef pin;		// Pin
			Id id = 0;		// Wire, Label
		};
		std::vector<Item> items;
		std::vector<std::size_t> parent;
		auto find = [&parent](std::size_t item)
		{
			while (parent[item] != item)
				item = parent[item] = parent[parent[item]];
			return item;
		};
		auto unite = [&](std::size_t a, std::size_t b) { parent[find(a)] = find(b); };
		auto add = [&](const Item& item)
		{
			items.push_back(item);
			parent.push_back(parent.size());
			return items.size() - 1;
		};
		std::map<QString, std::size_t> labelOfName;	// first label item of each name

		for (const Sheet& s : m_sheets)
		{
			// Everything on the same grid point of this sheet connects.
			std::map<std::pair<int, int>, std::size_t> atPoint;
			auto place = [&](const QPoint& point, std::size_t item)
			{
				const auto [it, isNew] = atPoint.emplace(std::make_pair(point.x(), point.y()), item);
				if (!isNew)
					unite(it->second, item);
			};
			for (const Instance& i : s.instances())
				if (const Definition* definition = project.definition(i.definition))
					for (const PinDecl& p : pinsOf(project, *definition))
						place(i.pinPosition(p), add({ ItemKind::Pin, { i.id(), p.id() }, 0 }));
			std::vector<std::pair<std::size_t, const Wire*>> wires;
			for (const Wire& w : s.wires())
			{
				const std::size_t item = add({ ItemKind::Wire, {}, w.id() });
				wires.emplace_back(item, &w);
				for (const QPoint& point : w.points)
					place(point, item);
			}
			for (const Label& l : s.labels())
			{
				const std::size_t item = add({ ItemKind::Label, {}, l.id() });
				if (l.kind == Label::Kind::Unknown)
					continue;	// connects nothing
				place(l.position, item);
				const auto [it, isNew] = labelOfName.emplace(l.name.trimmed(), item);
				if (!isNew)
					unite(it->second, item);
			}

			// A pin, wire point or label point inside a segment connects to that wire (T-junction).
			// Segments that only cross share no such point and stay apart.
			// ponytail: every point against every segment, O(points x segments); a spatial index if sheets get large.
			for (const auto& [wireItem, wire] : wires)
			{
				const std::vector<QPoint>& points = wire->points;
				for (std::size_t k = 1; k < points.size(); ++k)
					for (const auto& [key, item] : atPoint)
						if (onSegment(QPoint(key.first, key.second), points[k - 1], points[k]))
							unite(item, wireItem);
			}
		}

		std::vector<Net> result;
		std::map<std::size_t, std::size_t> netOfRoot;
		for (std::size_t item = 0; item < items.size(); ++item)
		{
			const auto [it, isNew] = netOfRoot.emplace(find(item), result.size());
			if (isNew)
				result.emplace_back();
			Net& net = result[it->second];
			switch (items[item].kind)
			{
			case ItemKind::Pin:
				net.pins.push_back(items[item].pin);
				break;
			case ItemKind::Wire:
				net.wires.push_back(items[item].id);
				break;
			case ItemKind::Label:
				net.labels.push_back(items[item].id);
				break;
			}
		}
		return result;
	}

	std::map<PinRef, QString> Definition::terminals(const Project& project, Id deviceId) const
	{
		CS_MODEL_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		std::map<PinRef, QString> result;
		if (deviceId == 0)
			return result;

		// The bound instances with a known definition, in id order (the web app numbers contacts by placement order).
		std::vector<std::pair<const Instance*, const Definition*>> bound;
		for (const Sheet& s : m_sheets)
			for (const Instance& i : s.instances())
				if (i.device() == deviceId)
					if (const Definition* definition = project.definition(i.definition))
						bound.emplace_back(&i, definition);
		std::sort(bound.begin(), bound.end(), [](const auto& a, const auto& b) { return a.first->id() < b.first->id(); });

		// Manual designations first: overrides and pin defaults.
		std::set<QString> taken;
		bool timer = false;
		bool driven = false;		// the device has a driver
		bool manualOnly = true;		// and every driver is operated by hand (T-216)
		for (const auto& [i, definition] : bound)
		{
			timer = timer || isTimer(*definition, *i);
			if (isDriver(*definition))
			{
				driven = true;
				manualOnly = manualOnly && isManualDriver(*definition);
			}
			for (const PinDecl& p : pinsOf(project, *definition))
			{
				const auto over = i->terminalOverrides().find(p.id());
				const QString& manual = over != i->terminalOverrides().end() ? over->second : p.designation;
				if (!manual.isEmpty())
				{
					result[{ i->id(), p.id() }] = manual;
					taken.insert(manual);
				}
			}
		}

		// Then the contact pins without one: a pole is a pair of pins in declared order and takes the next free ordinal.
		// A device operated only by hand (pushbutton, switch, position switch, and the contacts bound to it) numbers
		// its poles in order instead, NO and NC alike: 1-2, 3-4, 5-6 ... (T-216, Review 3 item 6). A coil keeps the
		// ordinal scheme.
		const bool sequential = driven && manualOnly;
		int ordinal = 1;	// ordinal scheme: the sequence digit of the next pole
		int next = 1;		// sequential scheme: the first number of the next pole
		auto skip = [&]()
		{
			if (sequential)
				next += 2;
			else
				++ordinal;
		};
		for (const auto& entry : bound)
		{
			const Instance* i = entry.first;
			const Definition* definition = entry.second;
			if (definition->behaviour != Keys::kContact)
				continue;
			const bool normallyOpen = isNormallyOpen(*definition, *i);
			const char digits[2] = { normallyOpen ? (timer ? '7' : '3') : (timer ? '5' : '1'),
									 normallyOpen ? (timer ? '8' : '4') : (timer ? '6' : '2') };
			const std::vector<PinDecl> pins = pinsOf(project, *definition);
			for (std::size_t first = 0; first < pins.size(); first += 2)
			{
				auto isOpen = [&](std::size_t k) { return k < pins.size() && !result.count({ i->id(), pins[k].id() }); };
				if (!isOpen(first) && !isOpen(first + 1))
					continue;
				auto designation = [&](int k) { return sequential ? QString::number(next + k) : QString::number(ordinal) + QLatin1Char(digits[k]); };
				while (taken.count(designation(0)) || taken.count(designation(1)))
					skip();
				for (int k = 0; k < 2; ++k)
					if (isOpen(first + std::size_t(k)))
						result[{ i->id(), pins[first + std::size_t(k)].id() }] = designation(k);
				skip();
			}
		}
		return result;
	}

	QString Definition::terminal(const Project& project, PinRef ref) const
	{
		const Instance* i = instance(ref.instance);
		if (!i)
			return {};
		if (i->device() != 0)
		{
			const std::map<PinRef, QString> all = terminals(project, i->device());
			const auto it = all.find(ref);
			return it == all.end() ? QString() : it->second;
		}
		const auto over = i->terminalOverrides().find(ref.pin);
		if (over != i->terminalOverrides().end())
			return over->second;
		const Definition* definition = project.definition(i->definition);
		const std::optional<PinDecl> p = definition ? pinOf(project, *definition, ref.pin) : std::nullopt;
		return p ? p->designation : QString();
	}

	bool Definition::setTerminalOverride(const Project& project, PinRef ref, const QString& designation)
	{
		Instance* i = instance(ref.instance);
		const Definition* definition = i ? project.definition(i->definition) : nullptr;
		if (!definition || !pinOf(project, *definition, ref.pin))
			return false;
		if (designation.isEmpty())
		{
			i->m_terminalOverrides.erase(ref.pin);
			return true;
		}
		for (const auto& [other, shown] : terminals(project, i->device()))
			if (!(other == ref) && shown == designation)
				return false;
		i->m_terminalOverrides[ref.pin] = designation;
		return true;
	}

	// Numbers the derived pins of a block (friend of Element).
	struct ElementIds
	{
		static void set(Element& element, Id id) { element.m_id = id; }
	};

	namespace
	{
		// A Port instance of a block with its resolved parameters (01 rule 5).
		struct Port
		{
			const Instance* instance = nullptr;
			QString name;
			QString direction;
			QString domain;
			QString busType;
			QString signalType;
		};

		// A text parameter of an instance: its own value where the definition lets it have one, else the default.
		QString textOf(const Definition& part, const Instance& instance, const QString& key)
		{
			const ParameterDecl* decl = part.parameter(key);
			const auto own = instance.parameters.find(key);
			const ParameterValue* value = decl ? &decl->defaultValue : nullptr;
			if (own != instance.parameters.end() && (!decl || decl->exposure == Exposure::Editable))
				value = &own->second;
			const QString* text = value ? std::get_if<QString>(value) : nullptr;
			return text ? *text : QString();
		}

		QString portPrefix(const QString& direction)
		{
			if (direction == Keys::kIn)
				return QStringLiteral("IN");
			if (direction == Keys::kOut)
				return QStringLiteral("OUT");
			return QStringLiteral("IO");
		}

		// Prefix plus the lowest number not in `taken` (case-folded names).
		QString freeName(const QString& prefix, const std::set<QString>& taken)
		{
			for (int number = 1;; ++number)
			{
				const QString name = prefix + QString::number(number);
				if (!taken.count(name.toCaseFolded()))
					return name;
			}
		}

		// The ports of a block in instance id order; an empty name gets its default (freePortName) in that order.
		std::vector<Port> portsOf(const Project& project, const Definition& block)
		{
			std::vector<Port> ports;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
				{
					const Definition* part = project.definition(instance.definition);
					if (!part || part->kind() != Definition::Kind::Part || part->behaviour != Keys::kPort)
						continue;
					Port port;
					port.instance = &instance;
					port.name = textOf(*part, instance, Keys::kName).trimmed();
					port.direction = textOf(*part, instance, Keys::kDirection);
					// Domain and bus from the parameters, else from the port part's own pin.
					const std::vector<PinDecl>& partPins = part->pins();
					const PinDecl* own = partPins.empty() ? nullptr : &partPins.front();
					port.domain = textOf(*part, instance, Keys::kDomain);
					if (port.domain.isEmpty())
						port.domain = own ? own->domain : QString(Keys::kElectrical);
					port.busType = textOf(*part, instance, Keys::kBusType);
					if (port.busType.isEmpty() && own)
						port.busType = own->busType;
					// Signal type (T-196): the parameter (also an instance value the port part does not declare yet),
					// else the port part's own pin.
					port.signalType = textOf(*part, instance, Keys::kSignalType);
					if (port.signalType.isEmpty())
						port.signalType = own ? own->signalType : QString(Keys::kBit);
					ports.push_back(port);
				}
			std::sort(ports.begin(), ports.end(), [](const Port& a, const Port& b) { return a.instance->id() < b.instance->id(); });
			std::set<QString> taken;
			for (const Port& port : ports)
				if (!port.name.isEmpty())
					taken.insert(port.name.toCaseFolded());
			for (Port& port : ports)
				if (port.name.isEmpty())
				{
					port.name = freeName(portPrefix(port.direction), taken);
					taken.insert(port.name.toCaseFolded());
				}
			return ports;
		}

		PinSide defaultSide(const QString& direction)
		{
			if (direction == Keys::kIn)
				return PinSide::Left;
			if (direction == Keys::kOut)
				return PinSide::Right;
			return PinSide::Bottom;
		}

		bool vertical(PinSide side)
		{
			return side == PinSide::Left || side == PinSide::Right;
		}

		// Body size and outer pin positions of a block (see pinsOf).
		struct Layout
		{
			QSize size;
			std::map<Id, QPoint> positions;	// port instance id -> pin
			std::map<Id, std::pair<PinSide, int>> placements;	// port instance id -> side and offset
		};

		Layout layoutOf(const Definition& block, const std::vector<Port>& ports)
		{
			constexpr int kMinSide = 4;
			constexpr int kPitch = 2;
			const BlockAppearance& appearance = block.appearance;
			std::map<PinSide, std::vector<Id>> unplaced;
			std::map<PinSide, std::set<int>> taken;
			std::map<PinSide, int> count;
			std::map<PinSide, int> farthest;
			std::map<Id, std::pair<PinSide, int>> placement;
			for (const Port& port : ports)
			{
				const Id id = port.instance->id();
				const auto placed = appearance.pins.find(id);
				if (placed != appearance.pins.end())
				{
					const PinSide side = placed->second.side;
					placement[id] = { side, placed->second.offset };
					taken[side].insert(placed->second.offset);
					farthest[side] = std::max(farthest[side], placed->second.offset);
					++count[side];
				}
				else
				{
					const PinSide side = defaultSide(port.direction);
					unplaced[side].push_back(id);
					++count[side];
				}
			}

			const auto fit = [&](PinSide a, PinSide b) {
				return std::max({ kMinSide, kPitch * count[a] + kPitch, kPitch * count[b] + kPitch, farthest[a] + kPitch, farthest[b] + kPitch });
			};
			Layout layout;
			layout.size = QSize(appearance.size.width() > 0 ? appearance.size.width() : fit(PinSide::Top, PinSide::Bottom),
								appearance.size.height() > 0 ? appearance.size.height() : fit(PinSide::Left, PinSide::Right));

			for (auto& [side, ids] : unplaced)
			{
				const int length = vertical(side) ? layout.size.height() : layout.size.width();
				std::set<int>& used = taken[side];
				const bool even = used.empty();
				const int n = int(ids.size());
				for (int k = 0; k < n; ++k)
				{
					int offset = (length * (k + 1) + (n + 1) / 2) / (n + 1);	// evenly spaced, rounded
					if (!even || used.count(offset))
					{
						// The first free offset: on the pitch first, then any grid point, else past the last one.
						offset = -1;
						for (int start : { kPitch, 1 })
							for (int candidate = start; offset < 0 && candidate < length; candidate += start == kPitch ? kPitch : 1)
								if (!used.count(candidate))
									offset = candidate;
						if (offset < 0)
							offset = *used.rbegin() + kPitch;
					}
					used.insert(offset);
					placement[ids[std::size_t(k)]] = { side, offset };
				}
			}

			for (const auto& [id, at] : placement)
			{
				const int offset = at.second;
				switch (at.first)
				{
				case PinSide::Left:
					layout.positions[id] = QPoint(-1, offset);
					break;
				case PinSide::Right:
					layout.positions[id] = QPoint(layout.size.width() + 1, offset);
					break;
				case PinSide::Top:
					layout.positions[id] = QPoint(offset, -1);
					break;
				case PinSide::Bottom:
					layout.positions[id] = QPoint(offset, layout.size.height() + 1);
					break;
				}
			}
			layout.placements = std::move(placement);
			return layout;
		}
	}

	std::vector<PinDecl> pinsOf(const Project& project, const Definition& definition)
	{
		if (definition.kind() == Definition::Kind::Part)
			return definition.pins();
		if (definition.kind() != Definition::Kind::Block)
			return {};
		const std::vector<Port> ports = portsOf(project, definition);
		const Layout layout = layoutOf(definition, ports);
		std::vector<PinDecl> pins;
		pins.reserve(ports.size());
		for (const Port& port : ports)
		{
			PinDecl pin;
			ElementIds::set(pin, port.instance->id());
			pin.name = port.name;
			pin.position = layout.positions.at(port.instance->id());
			pin.domain = port.domain;
			pin.busType = port.busType;
			pin.signalType = port.signalType;
			pins.push_back(pin);
		}
		return pins;
	}

	std::optional<PinDecl> pinOf(const Project& project, const Definition& definition, Id pin)
	{
		if (definition.kind() == Definition::Kind::Part)
		{
			const PinDecl* declared = definition.pin(pin);
			return declared ? std::optional<PinDecl>(*declared) : std::nullopt;
		}
		for (const PinDecl& candidate : pinsOf(project, definition))
			if (candidate.id() == pin)
				return candidate;
		return std::nullopt;
	}

	QSize blockSize(const Project& project, const Definition& block)
	{
		return block.kind() == Definition::Kind::Block ? layoutOf(block, portsOf(project, block)).size : QSize();
	}

	std::map<Id, PinPlacement> pinPlacements(const Project& project, const Definition& block)
	{
		std::map<Id, PinPlacement> placements;
		if (block.kind() != Definition::Kind::Block)
			return placements;
		for (const auto& [id, at] : layoutOf(block, portsOf(project, block)).placements)
		{
			const auto stored = block.appearance.pins.find(id);
			PinPlacement placement = stored != block.appearance.pins.end() ? stored->second : PinPlacement();
			placement.side = at.first;
			placement.offset = at.second;
			placements[id] = placement;
		}
		return placements;
	}

	QString freePortName(const Project& project, const Definition& block, const QString& direction)
	{
		std::set<QString> taken;
		for (const Port& port : portsOf(project, block))
			taken.insert(port.name.toCaseFolded());
		return freeName(portPrefix(direction), taken);
	}
}
