// @file Definition.cpp
// @brief Ids and hard invariants, connectivity and terminal designations of a definition.
#include "model/Definition.h"
#include "model/Keys.h"
#include "model/Project.h"
#include <atomic>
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

	quint64 Definition::newRevision()
	{
		static std::atomic<quint64> last{ 0 };
		return ++last;
	}

	bool Definition::isUsed(Id id) const
	{
		return pin(id) || sheet(id) || device(id) || instance(id) || wire(id);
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
		if (m_kind != Kind::Block || !(id = claim(id)))
			return 0;
		m_devices.emplace_back();
		m_devices.back().m_id = id;
		m_devices.back().tag = tag;
		touch();
		return id;
	}

	Id Definition::addWire(Id sheetId, const Wire& wire, Id id)
	{
		Sheet* target = sheet(sheetId);
		if (!target || !(id = claim(id)))
			return 0;
		target->m_wires.push_back(wire);
		target->m_wires.back().m_id = id;
		return id;
	}

	Id Definition::addInstance(Id sheetId, const Instance& instance, Id id)
	{
		Sheet* target = sheet(sheetId);
		if (!target || (instance.device() != 0 && !device(instance.device())) || !(id = claim(id)))
			return 0;
		target->m_instances.push_back(instance);
		target->m_instances.back().m_id = id;
		return id;
	}

	bool Definition::remove(Id id)
	{
		if (id == 0)
			return false;
		touch();
		if (eraseById(m_sheets, id))
			return true;
		for (Sheet& s : m_sheets)
			if (eraseById(s.m_instances, id) || eraseById(s.m_wires, id))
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

	std::vector<Net> Definition::nets(const Project& project) const
	{
		CS_MODEL_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		std::vector<Net> result;
		for (const Sheet& s : m_sheets)
		{
			// Items: the pins of all instances, then the wires. Union-find over item indexes.
			std::vector<PinRef> pins;
			std::vector<QPoint> pinPoints;
			for (const Instance& i : s.instances())
			{
				if (const Definition* definition = project.definition(i.definition))
				{
					for (const PinDecl& p : definition->pins())
					{
						pins.push_back({ i.id(), p.id() });
						pinPoints.push_back(i.pinPosition(p));
					}
				}
			}
			const std::vector<Wire>& wires = s.wires();
			std::vector<std::size_t> parent(pins.size() + wires.size());
			std::iota(parent.begin(), parent.end(), std::size_t(0));
			auto find = [&parent](std::size_t item)
			{
				while (parent[item] != item)
					item = parent[item] = parent[parent[item]];
				return item;
			};
			auto unite = [&](std::size_t a, std::size_t b) { parent[find(a)] = find(b); };

			// Everything on the same grid point connects.
			std::map<std::pair<int, int>, std::size_t> atPoint;
			auto place = [&](const QPoint& point, std::size_t item)
			{
				const auto [it, isNew] = atPoint.emplace(std::make_pair(point.x(), point.y()), item);
				if (!isNew)
					unite(it->second, item);
			};
			for (std::size_t p = 0; p < pins.size(); ++p)
				place(pinPoints[p], p);
			for (std::size_t w = 0; w < wires.size(); ++w)
				for (const QPoint& point : wires[w].points)
					place(point, pins.size() + w);

			// A pin or wire point inside a segment connects to that wire (T-junction).
			// Segments that only cross share no such point and stay apart.
			// ponytail: every point against every segment, O(points x segments); a spatial index if sheets get large.
			for (std::size_t w = 0; w < wires.size(); ++w)
			{
				const std::vector<QPoint>& points = wires[w].points;
				for (std::size_t k = 1; k < points.size(); ++k)
					for (const auto& [key, item] : atPoint)
						if (onSegment(QPoint(key.first, key.second), points[k - 1], points[k]))
							unite(item, pins.size() + w);
			}

			std::map<std::size_t, std::size_t> netOfRoot;
			for (std::size_t item = 0; item < parent.size(); ++item)
			{
				const auto [it, isNew] = netOfRoot.emplace(find(item), result.size());
				if (isNew)
					result.emplace_back();
				Net& net = result[it->second];
				if (item < pins.size())
					net.pins.push_back(pins[item]);
				else
					net.wires.push_back(wires[item - pins.size()].id());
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
		for (const auto& [i, definition] : bound)
		{
			timer = timer || isTimer(*definition, *i);
			for (const PinDecl& p : definition->pins())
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
		int ordinal = 1;
		for (const auto& entry : bound)
		{
			const Instance* i = entry.first;
			const Definition* definition = entry.second;
			if (definition->behaviour != Keys::kContact)
				continue;
			const bool normallyOpen = isNormallyOpen(*definition, *i);
			const char digits[2] = { normallyOpen ? (timer ? '7' : '3') : (timer ? '5' : '1'),
									 normallyOpen ? (timer ? '8' : '4') : (timer ? '6' : '2') };
			const std::vector<PinDecl>& pins = definition->pins();
			for (std::size_t first = 0; first < pins.size(); first += 2)
			{
				auto isOpen = [&](std::size_t k) { return k < pins.size() && !result.count({ i->id(), pins[k].id() }); };
				if (!isOpen(first) && !isOpen(first + 1))
					continue;
				auto designation = [&](int k) { return QString::number(ordinal) + QLatin1Char(digits[k]); };
				while (taken.count(designation(0)) || taken.count(designation(1)))
					++ordinal;
				for (int k = 0; k < 2; ++k)
					if (isOpen(first + std::size_t(k)))
						result[{ i->id(), pins[first + std::size_t(k)].id() }] = designation(k);
				++ordinal;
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
		const PinDecl* p = definition ? definition->pin(ref.pin) : nullptr;
		return p ? p->designation : QString();
	}

	bool Definition::setTerminalOverride(const Project& project, PinRef ref, const QString& designation)
	{
		Instance* i = instance(ref.instance);
		const Definition* definition = i ? project.definition(i->definition) : nullptr;
		if (!definition || !definition->pin(ref.pin))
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
}
