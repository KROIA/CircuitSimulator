// @file FindCommands.h
// @brief Find (T-087; B9, 06 section 2, D-042 Q7): query.find. Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds:
	//   query.find {text} -> [{kind, text, definition, sheet, element, elements, locked, paths: [{path, text}]}]
	// Searches every block of the project (the root, the blocks it reaches, then the others) for `text`, a
	// case-insensitive substring (surrounding blanks ignored; empty text finds nothing). Per block, sheet by sheet: the
	// sheet's name, then the sheet's instances in order. An instance is one hit at most, the first that matches of:
	//   tag         the tag of its device
	//   notation    the device's notation at an instance path of the block ("A1/K1"; only those paths are listed)
	//   definition  a name (any language) of its definition, e.g. "Lamp"
	// and a sheet is one hit of kind `sheet` (element 0). A device with several parts (a coil and its contacts) is one
	// tag or notation hit (I-012), at its first part in sheet order. Fields: `text` the matched text (for notation: the
	// first listed path's notation), `definition` the id of the block that holds the hit, `sheet` its sheet id,
	// `element` the instance id (of a device: its first part), `elements` the hit's instances on that sheet (of a
	// device: its parts there, in sheet order; empty for a sheet), `locked` whether that block is locked (T-085: its
	// sheets cannot be opened; hits inside it are listed all the same). `paths` lists where the block is shown, from
	// the root in walk order (instancePathsOf): `path` the instance ids, `text` the short form (instancePathText; empty
	// for the root, which has the one empty path). A block the root does not reach has no paths.
	void addFindCommands(CommandRegistry& registry);
}
