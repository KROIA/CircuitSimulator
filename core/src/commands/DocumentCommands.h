// @file DocumentCommands.h
// @brief Sheet documentation data (T-100; D-045 Q3, D-046): sheet.setFormat and sheet.setFields. Registered by
// addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (`sheet`: a sheet id of the current block; one undo step, none when nothing changes):
	//   sheet.setFormat {sheet, format} (format: isSheetFormat(), `none` or A0..A4 with -portrait / -landscape)
	//   sheet.setFields {sheet, function?, location?, fields?} (arguments not given stay)
	//     function, location: IEC 81346 aspects of the sheet without their sign, one line without `=`, `+` or `-`
	//     fields: custom title-block fields [{key, text}], replace all; key not empty, both one line, keys unique
	// Refused: command.badArgument (command id, argument name) for a bad value or a sheet of an unknown kind,
	// edit.unknownElement (sheet id) for a sheet the block lacks, edit.readOnlyDefinition for a library block
	// (Transaction::commit).
	void addDocumentCommands(CommandRegistry& registry);
}
