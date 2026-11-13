// @file WireCommands.h
// @brief Moving one corner or end of a wire (T-093): edit.moveWireVertex. Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds:
	//   edit.moveWireVertex {wire, vertex, to}
	//     Moves point `vertex` (0-based index into the wire's points: a corner or an end) of a wire of the current block
	//     to the grid point `to`, in one undo step; the wire stays orthogonal and the wires attached there follow
	//     (moveWireVertex, edit/Operations.h). Returns the index the point has in the wire afterwards, or -1 when it
	//     was dropped (the wire runs straight through it now).
	// Refusals (source Edit): edit.unknownElement (wire id), edit.badWireVertex (wire id, index), edit.wireVertexOnPin
	// (wire id, index): a point on a pin stays, edit.wireTooShort (1).
	void addWireCommands(CommandRegistry& registry);
}
