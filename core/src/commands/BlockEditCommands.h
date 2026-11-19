// @file BlockEditCommands.h
// @brief Create a block from the selection and dissolve a block instance (T-076; B6). Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (both in the current block; edit/BlockOperations.h has the rules and refusals):
	//   block.fromSelection {elements?, name?} -> {definition, instance}
	//     Moves the elements (default: the selection) into a new block named `name` (default "Block <n>", the lowest n
	//     no definition is named; its one sheet "Main" has settings.defaultSheetFormat, D-046) and places it there; the
	//     new instance becomes the selection. A Port part the project lacks is taken from the libraries.
	//   block.dissolve {instance?} -> new ids (instances, then wires)
	//     Inlines a block instance (default: the only selected instance); the new elements become the selection.
	// Refusals of the edits (source Edit): edit.noElements, edit.notMovable (id), edit.multipleSheets (definition id),
	// edit.portSelected (id), edit.deviceSplit (tags), edit.noPortDefinition, edit.noFreePlacement (instance id or none),
	// edit.unknownElement (id), edit.notBlock (definition id), edit.labelKindClash (name, block id, block name). An empty or multi-line name, an instance notation that
	// names nothing and a dissolve without instance and without exactly one selected element are command.badArgument.
	void addBlockEditCommands(CommandRegistry& registry);
}
