// @file Bus.cpp
// @brief Fan-out parts of bus types, bus type lookup and uses (T-079).
#include "model/Bus.h"
#include "model/Keys.h"

namespace CircuitSimulator
{
	namespace
	{
		// Namespace of the fan-out part ids (UUID v5). Changing it changes the id of every fan-out part.
		const QUuid kFanOutNamespace(QStringLiteral("6f2b8d1e-5c47-4a39-9e0d-b3a1c7f40e58"));

		constexpr Id kBusPin = 1;
		const QPoint kBusPinAt(-2, 0);
		constexpr int kMemberX = 2;
		constexpr int kMemberPitch = 2;
	}

	const QStringList& knownDomains()
	{
		static const QStringList domains = { Keys::kElectrical, QStringLiteral("logic"), QStringLiteral("pneumatic"), QStringLiteral("hydraulic"),
											 QStringLiteral("mechanical"), QStringLiteral("electronics") };
		return domains;
	}

	QUuid fanOutId(const QUuid& busType)
	{
		return QUuid::createUuidV5(kFanOutNamespace, busType.toString(QUuid::WithoutBraces));
	}

	Definition fanOutDefinition(const BusType& bus, const Definition* previous)
	{
		Definition part(Definition::Kind::Part, fanOutId(bus.id));
		part.behaviour = Keys::kFanOut;
		part.name = { { QStringLiteral("en"), QStringLiteral("Fan-out %1").arg(bus.name) }, { QStringLiteral("de"), QStringLiteral("Busabzweig %1").arg(bus.name) } };
		part.category = QStringLiteral("buses");
		part.categoryName = { { QStringLiteral("en"), QStringLiteral("Buses") }, { QStringLiteral("de"), QStringLiteral("Busse") } };
		part.description = { { QStringLiteral("en"), QStringLiteral("Breaks the bus %1 out into its members.").arg(bus.name) },
							 { QStringLiteral("de"), QStringLiteral("Teilt den Bus %1 in seine Leiter auf.").arg(bus.name) } };
		std::map<QString, Id> kept;	// member name -> its pin id in the previous part
		if (previous)
		{
			part.setNextId(previous->nextId());
			part.revision = previous->revision;
			part.changeNotes = previous->changeNotes;
			part.origin = previous->origin;
			part.symbols = previous->symbols;
			part.extra = previous->extra;
			for (const PinDecl& pin : previous->pins())
				if (pin.id() != kBusPin)
					kept.emplace(pin.name, pin.id());
		}
		PinDecl busPin;
		busPin.name = QStringLiteral("bus");
		busPin.position = kBusPinAt;
		busPin.busType = bus.id.toString(QUuid::WithoutBraces);
		part.addPin(busPin, kBusPin);
		// Kept ids first, so a new member never takes the number of a kept one.
		std::vector<PinDecl> pins(bus.members.size());
		std::vector<Id> ids(bus.members.size(), 0);
		for (std::size_t k = 0; k < bus.members.size(); ++k)
		{
			pins[k].name = bus.members[k].name;
			pins[k].domain = bus.members[k].domain;
			pins[k].position = QPoint(kMemberX, kMemberPitch * int(k));
			const auto it = kept.find(bus.members[k].name);
			if (it != kept.end())
				ids[k] = it->second;
		}
		for (std::size_t k = 0; k < pins.size(); ++k)
			if (ids[k] != 0)
				part.addPin(pins[k], ids[k]);
		for (std::size_t k = 0; k < pins.size(); ++k)
			if (ids[k] == 0)
				part.addPin(pins[k]);
		return part;
	}

	const BusType* findBusType(const Project& project, const QString& text)
	{
		const QUuid id = QUuid::fromString(text.trimmed());
		if (!id.isNull())
			if (const BusType* bus = project.busType(id))
				return bus;
		for (const BusType& bus : project.busTypes)
			if (bus.name.compare(text.trimmed(), Qt::CaseInsensitive) == 0)
				return &bus;
		return nullptr;
	}

	int busTypeUses(const Project& project, const QUuid& busType)
	{
		const QString idText = busType.toString(QUuid::WithoutBraces);
		const QUuid fanOut = fanOutId(busType);
		int uses = 0;
		for (const auto& [id, definition] : project.definitions())
		{
			if (definition.kind() != Definition::Kind::Block)
				continue;
			for (const PinDecl& pin : pinsOf(project, definition))	// one per Port instance
				if (pin.busType == idText)
					++uses;
			for (const Sheet& sheet : definition.sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.definition == fanOut)
						++uses;
		}
		return uses;
	}
}
