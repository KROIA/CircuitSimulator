// @file BusCommands.h
// @brief Bus type commands (T-079; design-planning "Buses", D-042 Q6): define, edit and delete a bus type together
// with its generated fan-out part (model/Bus.h). Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (a bus type is named by its id text or its name, any case; each is one undoable step):
	//   bus.define {name, members} -> {id, fanOut}
	//     members: [{name, domain?}] in order (domain default electrical). Adds the bus type and its fan-out part
	//     (fanOut: the part's id text).
	//   bus.edit {id, name?, members?}
	//     A partial update; new members replace the list. The fan-out part is regenerated: its instances keep their id,
	//     a kept member name keeps its pin id, wires on the pin of a removed member are left dangling (ERC). A missing
	//     fan-out part is added again.
	//   bus.delete {id}
	//     Removes the bus type and its fan-out part; refused while a block port has the bus type or a fan-out of it is
	//     placed: edit.busTypeInUse (id, number of uses).
	// Refusals (source Edit): edit.unknownBusType (the text), edit.busTypeNameTaken (name), edit.busTypeInUse (id, uses).
	// An empty or multi-line name, an empty member list, a member without a name, a member name twice (any case), an
	// unknown member field and a domain outside knownDomains() are command.badArgument (command, argument).
	void addBusCommands(CommandRegistry& registry);
}
