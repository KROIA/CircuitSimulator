// @file Bus.h
// @brief Bus types (T-079): the generated fan-out part of each bus type and the checks of names, members and uses.
//
// A fan-out part breaks a bus out into its members (design-planning "Buses", D-042 Q6). There is one per bus type,
// stored in the project like any part; the bus commands generate it and regenerate it when the members change, so its
// instances keep their id. Its pins:
//   - id 1 "bus" at (-2, 0): the bus side, busType = the bus type's id;
//   - one pin per member in member order at (2, 2 * index), named and with the domain of the member. A member keeps
//     its pin id while its name stays; a new member takes the next number of the part's counter.
// Wires attach by geometry (01 rule 1): a wire end on the pin of a removed member is left dangling (erc.danglingWireEnd).
// Compiling a bus (T-080) and drawing the fan-out (T-081) are not part of this.
#pragma once

#include "model/Project.h"
#include <QStringList>

namespace CircuitSimulator
{
	// The domains of 01: electrical, logic, pneumatic, hydraulic, mechanical, electronics.
	CIRCUIT_SIMULATOR_API const QStringList& knownDomains();

	// Id of the fan-out part of a bus type: a UUID v5 of the bus type id, the same in every project and run.
	CIRCUIT_SIMULATOR_API QUuid fanOutId(const QUuid& busType);

	// The fan-out part of `bus` (see above). `previous` is its current part, nullptr for a new one: its pin ids,
	// counter, revision, change notes, origin, symbols and unknown keys carry over.
	CIRCUIT_SIMULATOR_API Definition fanOutDefinition(const BusType& bus, const Definition* previous = nullptr);

	// The bus type named by `text`: its id text, else its name (case-insensitive); nullptr when none.
	CIRCUIT_SIMULATOR_API const BusType* findBusType(const Project& project, const QString& text);

	// How often `busType` is used: block ports whose bus type it is (one per Port instance) and placed instances of its
	// fan-out part, in every definition of the project.
	CIRCUIT_SIMULATOR_API int busTypeUses(const Project& project, const QUuid& busType);
}
