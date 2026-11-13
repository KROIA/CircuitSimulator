// @file ParameterValueCommands.h
// @brief Dropping an instance's own parameter value, typically an orphan (T-078; A9, 04 section 5).
// Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds:
	//   block.removeParameterValue {instance?, key}
	//     Removes the value an instance of the current block keeps for `key`, in one undo step. Meant for orphaned
	//     values (a key its definition no longer declares, erc.orphanedParameterValue), which edit.setParameter cannot
	//     reach; for a declared key the instance returns to the default. `instance`: an id, `#17` or the tag of the
	//     device bound to exactly one instance; default: the only selected instance.
	// Refusals: an instance that names nothing is command.badArgument (block.removeParameterValue, instance); a key the
	// instance keeps no value for is edit.unknownKey (the key).
	void addParameterValueCommands(CommandRegistry& registry);
}
