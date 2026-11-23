// @file InstanceTextCommands.h
// @brief edit.setInstanceText (T-116): moves or hides one text of a placed instance (B4), e.g. a symbol text field or
// the cross-reference text `xref` (T-111). Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (one undo step; none when nothing changes):
	//   edit.setInstanceText {instance, key, x?, y?, hidden?}
	//     Instance::texts[key] of instance id `instance` of the current block: `x`, `y` the offset in grid units
	//     on the sheet (added to the text's place), `hidden` hides it; arguments not given stay. An entry with offset
	//     (0, 0), not hidden and no unknown keys is removed, so the text is back where its symbol puts it. `key` is a
	//     symbol text field key, or `xref` for the contact mirror of a driver and the "/1.3" text of a follower (T-111).
	// Refused: command.badArgument (command id, argument name) for an unknown instance, an empty key or an offset that
	// is not a finite number within +-1000 grid; edit.readOnlyDefinition for a library block (Transaction::commit).
	void addInstanceTextCommands(CommandRegistry& registry);
}
