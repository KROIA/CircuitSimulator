// @file BlockCommands.h
// @brief Navigation and structure commands (T-064; 05-editor-architecture sections 2 and 3, 06-ui-layout section 3):
// the view location, sheets, block definitions and where-used. Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (definitions are named by id text or English name; paths are block instances from the root):
	//   view.open {definition?, path?, sheet?} -> {block, sheet, path}
	//     path: a list of steps or text `A1/A2`; a step is an instance id, `#17` or the tag of a block instance.
	//     With a path the block is the path's definition (`definition`, when also given, must be it). With
	//     `definition` only the path is the first instance of it in walk order (blocks depth-first, instances in id
	//     order), or empty when it has none; the current block keeps its path. `sheet` defaults to the current sheet
	//     when the block stays, else to the block's first. A changed block clears the selection. Unknown ids, a part
	//     or a step that names nothing: command.badArgument (view.open, the argument). Moving into a locked block
	//     (T-085) is refused: edit.locked (definition id, English name); staying in the current block is not.
	//   sheet.add {name?} -> sheet id (in the current block; default name "Sheet <n>"; format settings.defaultSheetFormat)
	//   sheet.rename {sheet, name}
	//   sheet.delete {sheet} (the last sheet is refused: edit.lastSheet; the current sheet moves to the first one)
	//   block.new {name} -> definition id (a block with one sheet "Main" of format settings.defaultSheetFormat and tag
	//     letter A; the location stays)
	//   block.rename {definition, name} (the name becomes the English one, other languages are dropped)
	//   definition.delete {definition} (refused while placed anywhere: edit.definitionInUse; the root:
	//     edit.rootDefinition; the current block moves to the root)
	//   query.sheets {definition?} -> [{id, name}] (default: the current block)
	//   query.definitions -> [{id, kind (part, block or the unknown kind's text), name, root, instances}]
	//     (instances: how often the project's blocks place it directly)
	//   query.whereUsed {definition} -> [{definition, sheet, instance, tag, path?}]
	//     One entry per instance in the tree under the root (a nested use appears once per path; `path` ends with the
	//     instance), then one per direct use in a block the root does not reach (no `path`).
	//   block.setAppearance {definition, size?, title?, description?, image?, pins?} (T-068; setAppearance)
	//     A partial update: size [width, height] (0 to 10000; 0 = sized from the ports); title and description as
	//     English text (other languages dropped; empty clears); image a resource id of the block (empty removes the
	//     image and its resource); pins [{port, side, offset}] replaces those ports' placements, the others stay.
	//   block.setImage {definition?, file} -> resource id (T-068; setImage; default: the current block)
	//     Reads an image file and embeds it as a resource ("image<n>", type image/<format>); the replaced image's
	//     resource goes. Refusals (source File): file.readFailed (path, message), file.notImage (path),
	//     file.tooLarge (path, cap: kMaxResourceBytes or kMaxImagePixels).
	// Refusals of the edits (source Edit): edit.unknownDefinition (id), edit.notBlock (id), edit.unknownElement (sheet
	// or port id), edit.lastSheet (sheet id), edit.rootDefinition (id), edit.definitionInUse (id, number of placements),
	// edit.unknownResource (image id), edit.pinPositionTaken (side, offset).
	// Empty names, bad sizes, offsets and pin records are command.badArgument.
	void addBlockCommands(CommandRegistry& registry);
}
