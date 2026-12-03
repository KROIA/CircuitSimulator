// @file BusNets.cpp
// @brief busNets(): the bus and domain of the pins of each drawn net, the bus wires and the mismatch markers; cached.
#include "model/BusNets.h"
#include "model/Bus.h"
#include "model/Keys.h"
#include <algorithm>
#include <mutex>
#include <optional>

namespace CircuitSimulator
{
	namespace
	{
		QString domainOf(const QString& domain)
		{
			return domain.isEmpty() ? Keys::kElectrical : domain;
		}

		struct NetPin
		{
			QString domain;
			QString busText;	// empty = a single conductor
			const BusType* bus = nullptr;
			QPointF position;
			Id sheet = 0;
			QString signalType;	// a logic pin's (signalTypeOf()); empty on other domains
			PinRef ref;
		};

		BusNets compute(const Project& project, const Definition& block)
		{
			BusNets result;
			std::map<Id, std::pair<Id, const Instance*>> instances;	// id -> (sheet, instance)
			std::map<Id, std::pair<Id, const Wire*>> wires;
			for (const Sheet& sheet : block.sheets())
			{
				for (const Instance& instance : sheet.instances())
					instances[instance.id()] = { sheet.id(), &instance };
				for (const Wire& wire : sheet.wires())
					wires[wire.id()] = { sheet.id(), &wire };
			}

			std::map<QUuid, std::vector<PinDecl>> pinsByPart;
			std::optional<std::vector<PinDecl>> ports;	// the block's own pins: domain and bus of its Port instances
			for (const Net& net : block.nets(project))
			{
				std::vector<NetPin> pins;
				for (const PinRef& ref : net.pins)
				{
					const auto placed = instances.find(ref.instance);
					if (placed == instances.end())
						continue;
					const Instance& instance = *placed->second.second;
					const Definition* part = project.definitionOf(instance);
					if (!part)
						continue;
					auto known = pinsByPart.find(part->id());
					if (known == pinsByPart.end())
						known = pinsByPart.emplace(part->id(), pinsOf(project, *part)).first;
					const auto decl = std::find_if(known->second.begin(), known->second.end(), [&ref](const PinDecl& pin) { return pin.id() == ref.pin; });
					if (decl == known->second.end())
						continue;
					NetPin pin{ domainOf(decl->domain), decl->busType, nullptr, QPointF(instance.pinPosition(*decl)), placed->second.first,
								signalTypeOf(*decl), ref };
					if (part->kind() == Definition::Kind::Part && part->behaviour == Keys::kPort)
					{
						if (!ports)
							ports = pinsOf(project, block);
						for (const PinDecl& port : *ports)
							if (port.id() == instance.id())
							{
								pin.domain = domainOf(port.domain);
								pin.busText = port.busType;
								pin.signalType = signalTypeOf(port);
							}
					}
					if (!pin.busText.isEmpty())
					{
						pin.bus = findBusType(project, pin.busText);
						result.pins.insert(ref);
					}
					pins.push_back(pin);
				}
				if (pins.empty())
					continue;

				// The marker spot: the middle of the first segment of the first wire, else the first pin.
				const auto marker = [&](const QString& code) {
					BusNets::Marker mark{ pins.front().sheet, pins.front().position, code };
					for (const Id id : net.wires)
						if (const auto found = wires.find(id); found != wires.end() && found->second.second->points.size() >= 2)
						{
							const Wire& wire = *found->second.second;
							mark.sheet = found->second.first;
							mark.position = (QPointF(wire.points[0]) + QPointF(wire.points[1])) / 2;
							break;
						}
					result.markers.push_back(mark);
				};

				const auto busPin = std::find_if(pins.begin(), pins.end(), [](const NetPin& pin) { return !pin.busText.isEmpty(); });
				if (busPin != pins.end())
				{
					for (const Id id : net.wires)
						result.wires.emplace(id, busPin->busText);
					const auto first = std::find_if(pins.begin(), pins.end(), [](const NetPin& pin) { return pin.bus != nullptr; });
					if (first == pins.end())
						continue;	// only unknown bus types (compile.unknownBusType)
					const BusType* bus = first->bus;
					if (std::any_of(pins.begin(), pins.end(), [bus](const NetPin& pin) { return pin.busText.isEmpty() || (pin.bus && pin.bus != bus); }))
						marker(QStringLiteral("compile.busMismatch"));
					continue;
				}
				const QString& domain = pins.front().domain;
				if (std::any_of(pins.begin(), pins.end(), [&domain](const NetPin& pin) { return pin.domain != domain; }))
					marker(QStringLiteral("compile.mixedDomains"));
				else if (domain == Keys::kLogic)
				{
					const QString& type = pins.front().signalType;
					for (const Id id : net.wires)
						result.logicWires.emplace(id, type);
					for (const Id id : net.labels)
						result.logicLabels.emplace(id, type);
					BusNets::LogicNet logic;
					for (std::size_t k = 0; k < pins.size(); ++k)
					{
						result.logicPins.emplace(pins[k].ref, type);
						logic.pins.emplace_back(pins[k].ref, pins[k].signalType);
					}
					result.logicNets.push_back(std::move(logic));
				}
			}
			return result;
		}

		// What the result depends on besides the definitions: the bus types (bus.edit may rename one without touching
		// a definition a Port names it by).
		QString busSignature(const Project& project)
		{
			QString signature;
			for (const BusType& bus : project.busTypes)
			{
				signature += bus.id.toString() + bus.name;
				for (const BusMember& member : bus.members)
					signature += QLatin1Char('\x1f') + member.name + QLatin1Char('\x1e') + member.domain;
				signature += QLatin1Char('\x1d');
			}
			return signature;
		}

		struct Entry
		{
			QUuid block;
			std::vector<quint64> revisions;	// `block`, then every definition of the project in map order
			QString buses;
			std::shared_ptr<const BusNets> nets;
		};
		constexpr std::size_t kCacheSize = 8;	// blocks kept; a view draws one, a session has a few open
	}

	BusNets computeBusNets(const Project& project, const Definition& block)
	{
		return compute(project, block);
	}

	std::shared_ptr<const BusNets> busNets(const Project& project, const Definition& block)
	{
		CS_MODEL_PROFILING_FUNCTION(CS_COLOR_STAGE_3);
		std::vector<quint64> revisions;
		revisions.reserve(project.definitions().size() + 1);
		revisions.push_back(block.stamp());
		for (const auto& entry : project.definitions())
			revisions.push_back(entry.second.stamp());
		QString buses = busSignature(project);

		static std::mutex mutex;
		static std::vector<Entry> cache;	// most recently used first
		const std::lock_guard<std::mutex> lock(mutex);
		const auto hit = std::find_if(cache.begin(), cache.end(), [&](const Entry& entry)
									  { return entry.block == block.id() && entry.revisions == revisions && entry.buses == buses; });
		if (hit != cache.end())
		{
			std::rotate(cache.begin(), hit, hit + 1);
			return cache.front().nets;
		}

		CS_MODEL_PROFILING_BLOCK("compute bus nets", CS_COLOR_STAGE_4);
		auto nets = std::make_shared<const BusNets>(compute(project, block));
		cache.erase(std::remove_if(cache.begin(), cache.end(), [&](const Entry& entry) { return entry.block == block.id(); }), cache.end());
		cache.insert(cache.begin(), Entry{ block.id(), std::move(revisions), std::move(buses), nets });
		if (cache.size() > kCacheSize)
			cache.pop_back();
		return nets;
	}
}
