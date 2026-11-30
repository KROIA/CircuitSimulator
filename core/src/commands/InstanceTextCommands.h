// @file InstanceTextCommands.h
// @brief edit.setInstanceText (T-116): moves or hides one text of a placed instance (B4), e.g. a symbol text field or
// the cross-reference text `xref` (T-111). Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (one undo step; none when nothing changes):
	//   edit.setInstanceText {instance, key, x?, y?, hidden?, shown?}
	//     Instance::texts[key] of instance id `instance` of the current block: `x`, `y` the offset in grid units
	//     on the sheet (added to the text's place), `hidden` hides it; arguments not given stay. `shown` (T-220) shows
	//     or hides it: hidden = !shown, and InstanceText::shown is set where the part's symbol hides its contact mirror
	//     by default (SymbolMirror::shown false), so the mirror shows anyway. An entry with offset (0, 0), neither
	//     hidden nor shown and no unknown keys is removed, so the text is back where its symbol puts it. `key` is a
	//     symbol text field key, or `xref` for the contact mirror of a driver and the "/1.3" text of a follower (T-111).
	// Refused: command.badArgument (command id, argument name) for an unknown instance, an empty key or an offset that
	// is not a finite number within +-1000 grid; edit.readOnlyDefinition for a library block (Transaction::commit).
	void addInstanceTextCommands(CommandRegistry& registry);
}
