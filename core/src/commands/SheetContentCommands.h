// @file SheetContentCommands.h
// @brief Labels and graphics of a sheet (T-099): edit.placeLabel, edit.renameLabel, edit.addGraphic, edit.setGraphic,
// edit.setGraphicOrder. Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (one undo step each; ids are of the current block; edit/SheetContentOperations.h does the work):
	//   edit.placeLabel {name, kind?, x?, y?, rotation?, sheet?} -> label id
	//     kind net (default), pageReference or potential; x, y default the cursor; rotation 0, 90, 180 or 270.
	//   edit.renameLabel {label, name}
	//   edit.addGraphic {shape, image?, sheet?} -> graphic id
	//     shape: one shape object as the file stores it (04 section 2b; e.g. {type: rect, points: "0,0 4,2"}),
	//     sheet grid units. image: path of an image file to embed; image shapes without a resource show it.
	//   edit.setGraphic {graphic, shape, image?}
	//   edit.setGraphicOrder {graphics?, to} with to front, back, forward or backward; graphics default the selection.
	// Refusals: command.badArgument (command, argument) for a kind, `to` or graphic list it does not know; edit.badShape
	// (JSON pointer in the shape) for a shape that does not read; the image file as block.setImage
	// (file.readFailed, file.tooLarge, file.notImage); the refusals of the operations.
	void addSheetContentCommands(CommandRegistry& registry);

	// Reads the image file `path` into `image` (data and media type, no id) as edit.addGraphic embeds it; false with
	// `refused` set (file.readFailed, file.tooLarge above kMaxResourceBytes or kMaxImagePixels, file.notImage).
	bool readImageFile(const QString& path, Resource& image, CommandResult& refused);
}
