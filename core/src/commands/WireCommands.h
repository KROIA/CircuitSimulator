// @file WireCommands.h
// @brief Wire points and connections (T-093, T-129): edit.moveWireVertex and edit.selectConnection. Registered by
// addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds:
	//   edit.moveWireVertex {wire, vertex, to}
	//     Moves point `vertex` (0-based index into the wire's points; a segment has 0 and 1) of a wire of the current
	//     block to the grid point `to`, in one undo step, with the end of every segment that ends there ("move the
	//     point", moveWireVertex in edit/Operations.h): free corners slide, other segments become an L, a pin or label
	//     at the point stays behind (dragging an end off a pin disconnects it). Returns the index `to` has in `wire`
	//     afterwards, or -1 when `wire` no longer ends there (it merged into a lower id or was split).
	//     Refusals (source Edit): edit.unknownElement (wire id), edit.badWireVertex (wire id, index), edit.wireTooShort (1).
	//   edit.selectConnection {wire?, connection?} (key U, title "Select Net"; no undo step, edit and simulation mode)
	//     Selects every wire of the net of `wire` (default: the first wire of the selection) on its sheet
	//     (sheetNetWires) at once (I-037). With connection: true (the select tool's double click, T-129) it selects
	//     the segments connected to `wire` up to junctions, pins, labels and free ends first (connectedSegments,
	//     model/Wires.h); called so again while the selection is still what the last call selected, or when the
	//     selection already is that connection (I-034), it selects the net on the sheet. Returns the selected ids
	//     (ascending); they become context.selection. Refusals (source Edit): edit.noElements (no wire selected),
	//     edit.unknownElement (wire id).
	void addWireCommands(CommandRegistry& registry);
}
