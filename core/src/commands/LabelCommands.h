// @file LabelCommands.h
// @brief edit.setLabel (T-116): the kind and rotation of a label (B3). Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (one undo step; none when nothing changes):
	//   edit.setLabel {label, kind?, rotation?}
	//     label id of the current block; kind net, pageReference or potential (it then joins the nets of that kind's
	//     scope, D-045 Q9); rotation 0, 90, 180 or 270 (where the text goes). Arguments not given stay.
	// Refused: command.badArgument (command id, argument name) for an unknown kind; edit.unknownElement for an unknown
	// label; edit.unsupportedLabel for a label of a kind this app does not know; edit.badRotation; edit.readOnlyDefinition
	// for a library block (Transaction::commit).
	void addLabelCommands(CommandRegistry& registry);
}
