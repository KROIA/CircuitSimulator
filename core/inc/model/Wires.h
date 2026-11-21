// @file Wires.h
// @brief Wire segments (T-129, KiCad style): every wire of a schematic sheet is one straight 2-point segment. The
// loader and every edit operation that adds or changes wires keep that invariant with normalizeWires; the model-level
// Definition::addWire stays permissive (a polyline is still read and connects as before).
//
// Connectivity does not change: a point inside a segment still connects (rule 1), junctions are computed, never
// stored, and segments that only cross stay apart. Splitting or merging segments changes no net and, since wires are
// ideal (T-130, D-053), no simulation result.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include <vector>

namespace CircuitSimulator
{
	// Brings the wires of one schematic sheet of `definition` into segment form. Repeats these steps, in this order,
	// until nothing changes:
	//   1. a polyline is split into its segments; the first piece keeps the id (repeated points are dropped first);
	//   2. a zero-length segment is dropped;
	//   3. a segment is broken wherever an end of another segment lies strictly inside it;
	//   4. identical segments become one, and two collinear horizontal or vertical segments that touch end to end are
	//      merged, unless a pin, a label or a third segment end sits at the shared point. The lower id survives (with
	//      its extras) and keeps its direction.
	// New pieces are numbered from the definition's counter in a fixed order (wire id, then along the wire), so the
	// result depends only on the sheet's content. Pins are the pins of the sheet's instances (pinsOf of `project`).
	// A sheet of an unknown kind, or a missing one, is left alone. Returns true when anything changed; the definition
	// is only touched then.
	CIRCUIT_SIMULATOR_API bool normalizeWires(const Project& project, Definition& definition, Id sheet);
	// normalizeWires for every schematic sheet of `definition`, in sheet order.
	CIRCUIT_SIMULATOR_API bool normalizeWires(const Project& project, Definition& definition);

	// The segments of the connection that holds `wire` (edit.selectConnection's double-click stage): from that wire across
	// every end where exactly two wire ends meet with no pin and no label there, up to junctions, pins, labels and free
	// ends. Ids in ascending order; empty when `definition` has no such wire.
	CIRCUIT_SIMULATOR_API std::vector<Id> connectedSegments(const Project& project, const Definition& definition, Id wire);
	// The wires of the net of `wire` that lie on its sheet (edit.selectConnection, U): the net of Definition::nets(), so labels of
	// the same name join, cut down to that sheet. Ids in ascending order; empty when there is no such wire.
	CIRCUIT_SIMULATOR_API std::vector<Id> sheetNetWires(const Project& project, const Definition& definition, Id wire);

	// The part of one net that lies on one sheet (T-132, view.highlightNet): its wire segments, the pins of the sheet's
	// instances on it and its labels on the sheet (net labels, page references and potentials of the same name join
	// the net, Definition::nets()). Each list in ascending order.
	struct SheetNet
	{
		std::vector<Id> wires;
		std::vector<PinRef> pins;
		std::vector<Id> labels;

		bool empty() const { return wires.empty() && pins.empty() && labels.empty(); }
	};
	// The net of the wire or label `element`, cut down to the sheet that holds it. An element no net holds (a label of
	// an unknown kind) comes back alone; empty when `element` is no wire or label of `definition`. sheetNetWires is
	// its `wires`.
	CIRCUIT_SIMULATOR_API SheetNet sheetNet(const Project& project, const Definition& definition, Id element);
	// The same for the pin `pin` of an instance of `definition`, cut down to the instance's sheet; a pin on no net comes
	// back alone; empty when `definition` has no such instance.
	CIRCUIT_SIMULATOR_API SheetNet sheetNet(const Project& project, const Definition& definition, const PinRef& pin);
}
