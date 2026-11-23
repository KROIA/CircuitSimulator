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
#include <QRectF>
#include <vector>

namespace CircuitSimulator
{
	// Moves the selected instances, wires, labels and graphics of one sheet of `block` into a new block definition named
	// `name` (English name; tag letter A, one sheet "Main"; the elements get new ids and keep their places relative to
	// each other, moved as one group so that their bounding box is centred, on the grid, in the inner sheet's drawing
	// area above the title block, or in the whole drawing area when taller, I-033; their devices keep their tags,
	// graphics their drawing order) and places an instance of it, bound to a new device A<n>. The instance goes at the
	// top-left corner of the selection (graphics count only when nothing else is selected, I-023) when that is clear,
	// else at the nearest clear grid position, ring by ring (I-031): clear means the body (with a gap of 1/4 grid) and
	// its pin leads lie in the drawing area and meet no part, part text or label that stays, the body meets no wire
	// that stays, and the joining wires stay in the drawing area, run through neither the body nor another part and
	// cross no staying wire. When no clear position is near, the nets-only search of before picks the nearest
	// position where pins and wires touch only their own nets. A cut's side is the side of the selection nearest to
	// the cut; on a tie (a corner, a selection one part wide) the first of top, bottom, left, right the outer wires
	// do not run back from. The body is one pitch taller when a left or right pin would sit on its middle row, and
	// wider when the title needs it (I-030). The image resources of the moved graphics are copied into the new block;
	// one that nothing in `block` shows any more goes (dropUnusedResource).
	// A wire or label of the sheet that touches only selected elements (no pin outside) moves along with them; one that
	// joins them by name only (a lone same-name label elsewhere on the sheet) stays and is cut by name (I-023).
	// Each net the selection cuts (selected elements and an outer pin on it) gets one bidirectional Port inside, named
	// after the net's first outer terminal (`<tag>_<pin>`, e.g. G1_L+, else the pin name; a used name falls back to the
	// next terminal, then to IO<n>). Its pin sits on the side of the block that faces the cut, the sides' pins in the
	// order of the cut along the side. Inside, the port sits at the cut; the outer wires that joined inner pieces of the
	// net are copied in and their loose ends trimmed. Outside, new wires join each piece of the net to the block pin and
	// the outer wires that ran to the selection lose their loose ends.
	// Labels are local to their block (01 rule 6), so a label that goes into the block takes its name with it: when a
	// label that stays in `block` (on any sheet) has the same name, the name cuts the net too (I-014). The net then gets
	// a port (one per net, as for wires) named after that label, with its pin at the label's point, and outside a label
	// of the same name and kind sits on the block pin, so every same-name label outside still joins the net.
	// A Port part comes from the project (one whose direction is bidir first), else is embedded from `libraries`.
	// `keepClear`: more boxes on the sheet a clear position stays out of, the texts of the parts that stay as drawn
	// (block.fromSelection passes their instanceLabels(); text sizes are the render module's business).
	// Returns the new instance id; its definition is the new block. Refused:
	//   edit.noElements, edit.notMovable (id): as moveElements (a label of an unknown kind is not moved);
	//   edit.multipleSheets (block id): the elements lie on more than one sheet;
	//   edit.portSelected (port instance id): a Port is selected (it would change the interface of `block`);
	//   edit.deviceSplit (the tags, sorted): an instance of a selected device stays outside (D-042 Q5);
	//   edit.noPortDefinition: the selection cuts a net and neither the project nor a library has a Port part;
	//   edit.noFreePlacement: no position near the selection where the pins and joining wires touch only their own net.
	CIRCUIT_SIMULATOR_API Id createBlockFromSelection(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements,
													  const QString& name, const std::vector<Project>& libraries = {},
													  const std::vector<QRectF>& keepClear = {});

	// Inlines the block instance `instance` of `block`: the content of its definition's sheet (instances, wires, labels
	// and graphics), without the ports, comes in with new ids and its top-left corner (graphics count only for a
	// content of graphics alone, I-023) at the instance's position (unrotated); the instance goes, with its device when
	// nothing else is bound to it. Each port joins the outer net at its block pin to the inner net at the port by a new
	// wire (none when either side is open).
	// A device tag the block uses already gets the next free number of its letters (K1 -> the lowest free K<n>).
	// A label name `block` uses already keeps itself only where that changes no net: for a potential (compile joins it
	// across the tree anyway; its nets join the outer net of that name on the sheet), or when the outer label of that
	// name on the sheet is on the net the inner one joins through the ports anyway. Otherwise the inner name is renamed
	// to its letters plus the lowest number no label inside or outside uses (X -> X1, X1 -> X2) (I-014). An image
	// graphic shows the outer block's resource of the same id when it has the same type and bytes, else a copy (under
	// the lowest free "image<n>" when the id is taken), as pasteFragment does. The definition stays in the project.
	// Returns the new instance ids, then the new wire ids (the segments the sheet lacked before, ascending), then the
	// new label ids and the new graphic ids. Refused:
	//   edit.unknownElement (id) for an instance the block lacks; edit.unknownDefinition for a placeholder;
	//   edit.notBlock (definition id): the instance places a part;
	//   edit.multipleSheets (definition id): the block has content (labels and graphics count) on more than one sheet;
	//   edit.labelKindClash (name, block id, block name): an inner potential's name is used in `block` only by net labels
	//   or page references whose net does not join it through the ports already; that local net would become part of
	//   the global potential (I-023);
	//   edit.noFreePlacement (instance id): no position near the instance where the content and joining wires touch only
	//   their own net.
	CIRCUIT_SIMULATOR_API std::vector<Id> dissolveInstance(Transaction& transaction, const QUuid& block, Id instance);
}
