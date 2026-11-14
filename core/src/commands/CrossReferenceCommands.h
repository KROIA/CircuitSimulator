// @file CrossReferenceCommands.h
// @brief Cross-references (T-107, C1, C2, D-045 Q2): query.crossReferences. Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (any mode; model/CrossReferences.h):
	//   query.crossReferences {definition?} -> {block, devices, pageReferences} of a block (default: the current one)
	//     devices: [{device, tag, designation, driverLocation, mirror (list of "1.5 13-14"),
	//                drivers: [{instance, sheet, location, terminals}],
	//                contacts: [{instance, pole, kind (NO | NC | main), sheet, location, terminals, text}]}]
	//     pageReferences: [{label, name, sheet, location, partners: [{label, sheet, location}]}]
	//     `location` is "sheet.column" (no row letter); `designation` is deviceDesignation() on the sheet of the first
	//     driver, else of the first contact.
	// Refused: command.badArgument (command id, argument name) for a `definition` that is no block of the project.
	void addCrossReferenceCommands(CommandRegistry& registry);
}
