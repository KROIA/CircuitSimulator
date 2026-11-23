// @file SheetContentOperations.h
// @brief Edit operations on the labels and graphics of a sheet (T-099): place and rename labels, add and change graphics,
// change the drawing order. Move, rotate, mirror, delete and paste of them are in edit/Operations.h.
//
// Refusals besides the common ones of edit/Operations.h (edit.unknownDefinition, edit.unknownElement: also an id that is
// no label or graphic of the block, edit.unsupportedSheet):
//   edit.badLabelName (name): a label name that is empty after trimming;
//   edit.badRotation (rotation): a label rotation other than 0, 90, 180 or 270;
//   edit.unsupportedLabel (id, kind text): a label of a kind this version does not know is kept but not edited;
//   edit.badShape (JSON pointer in the shape, e.g. "/shapes/1"): a shape of an unknown type, or the reason the command
//   layer could not read the shape;
//   edit.unknownResource (id): an image shape names a resource the block does not have;
//   edit.resourceIdTaken (id): the image to embed has the id of a resource of the block.
#pragma once

#include "edit/Transaction.h"
#include <optional>

namespace CircuitSimulator
{
	// Places a label (net label, page reference or potential) on `sheet`; the name is trimmed. A label point connects
	// like a pin: wires that end on it or run through it join its net, and same-name labels of the block join theirs
	// (Definition::nets). Placing splits no wire. Returns the new label id.
	CIRCUIT_SIMULATOR_API Id placeLabel(Transaction& transaction, const QUuid& block, Id sheet, const Label& label);
	// Renames a label (trimmed): a net it joined by name splits off, a net of the new name joins.
	CIRCUIT_SIMULATOR_API bool renameLabel(Transaction& transaction, const QUuid& block, Id label, const QString& name);

	// Adds a graphic on top of the sheet's others. With `image` the resource is embedded first (an empty id gets
	// "image<n>", the lowest n the block does not use) and every image shape with an empty resource shows it. Each
	// image shape must then name a resource of the block. Returns the new graphic id.
	CIRCUIT_SIMULATOR_API Id addGraphic(Transaction& transaction, const QUuid& block, Id sheet, const Graphic& graphic,
										const std::optional<Resource>& image = std::nullopt);
	// Replaces the shape of a graphic, with `image` as for addGraphic. A resource the old shape showed goes when nothing
	// shows it any more (dropUnusedResource).
	CIRCUIT_SIMULATOR_API bool setGraphic(Transaction& transaction, const QUuid& block, Id graphic, const SymbolShape& shape,
										  const std::optional<Resource>& image = std::nullopt);

	// Where setGraphicOrder takes graphics in the drawing order of their sheet (the last is drawn on top).
	enum class GraphicOrder
	{
		Front,		// on top of all others, in their order
		Back,		// below all others, in their order
		Forward,	// one step up each (past the next graphic not in the list)
		Backward	// one step down each
	};
	// Changes the drawing order of graphics of one sheet. Refused for an empty list (edit.noElements), an id that is no
	// graphic of the block (edit.unknownElement) and graphics of different sheets (edit.notMovable, the first id of
	// another sheet).
	CIRCUIT_SIMULATOR_API bool setGraphicOrder(Transaction& transaction, const QUuid& block, const std::vector<Id>& graphics, GraphicOrder to);
}
