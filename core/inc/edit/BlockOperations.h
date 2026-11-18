// @file BlockOperations.h
// @brief Create a block from a selection and dissolve a block instance (T-076; B6, 01 rules 5 and 6, D-042 Q5).
//
// Both are edit operations like those of Operations.h: they work on a transaction, return 0 / empty when refused and
// leave the document unchanged then (the transaction may still hold an unchanged copy). Connectivity is what they
// keep: every net of the sheet stays one net with the same pins, the block pins taking the place of the cut. Where a
// new pin or wire would touch another net, they try another position; when none fits they refuse.
// Both bring the sheets they change into segment form at the end (normalizeWires, model/Wires.h; T-129).
#pragma once

#include "edit/Transaction.h"

namespace CircuitSimulator
{
	// Moves the selected instances and wires of one sheet of `block` into a new block definition named `name` (English
	// name; tag letter A, one sheet "Main"; the elements keep their sheet coordinates and get new ids, their devices keep
	// their tags) and places an instance of it at the top-left corner of the selection, bound to a new device A<n>.
	// A wire of the sheet that joins only selected elements (no pin outside) moves along with them.
	// Each net the selection cuts (selected elements and an outer pin on it) gets one bidirectional Port inside, named
	// after the net's first outer terminal (`<tag>_<pin>`, e.g. G1_L+, else the pin name; a used name falls back to the
	// next terminal, then to IO<n>). Its pin sits on the side of the block that faces the cut, the sides' pins in the
	// order of the cut along the side. Inside, the port sits at the cut; the outer wires that joined inner pieces of the
	// net are copied in and their loose ends trimmed. Outside, new wires join each piece of the net to the block pin and
	// the outer wires that ran to the selection lose their loose ends.
	// A Port part comes from the project (one whose direction is bidir first), else is embedded from `libraries`.
	// Returns the new instance id; its definition is the new block. Refused:
	//   edit.noElements, edit.notMovable (id): as moveElements;
	//   edit.multipleSheets (block id): the elements lie on more than one sheet;
	//   edit.portSelected (port instance id): a Port is selected (it would change the interface of `block`);
	//   edit.deviceSplit (the tags, sorted): an instance of a selected device stays outside (D-042 Q5);
	//   edit.noPortDefinition: the selection cuts a net and neither the project nor a library has a Port part;
	//   edit.noFreePlacement: no position near the selection where the pins and joining wires touch only their own net.
	CIRCUIT_SIMULATOR_API Id createBlockFromSelection(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements,
													  const QString& name, const std::vector<Project>& libraries = {});

	// Inlines the block instance `instance` of `block`: the content of its definition's sheet, without the ports, comes
	// in with new ids and its top-left corner at the instance's position (unrotated); the instance goes, with its device
	// when nothing else is bound to it. Each port joins the outer net at its block pin to the inner net at the port by a
	// new wire (none when either side is open). A device tag the block uses already gets the next free number of its
	// letters (K1 -> the lowest free K<n>). The definition stays in the project. Returns the new instance ids, then the
	// new wire ids (the segments the sheet lacked before, ascending). Refused:
	//   edit.unknownElement (id) for an instance the block lacks; edit.unknownDefinition for a placeholder;
	//   edit.notBlock (definition id): the instance places a part;
	//   edit.multipleSheets (definition id): the block has content on more than one sheet;
	//   edit.noFreePlacement (instance id): no position near the instance where the content and joining wires touch only
	//   their own net.
	CIRCUIT_SIMULATOR_API std::vector<Id> dissolveInstance(Transaction& transaction, const QUuid& block, Id instance);
}
