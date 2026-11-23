// @file BlockLockCommands.h
// @brief Locking a block (T-085; A17, 04 section 8, D-042 Q4): block.lock and block.unlock. Registered by
// addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// A locked block (Definition::locked) keeps its body (sheets, devices) in the file as a compressed base64 blob;
	// compile, copy, paste and library.export carry it along unchanged. Its sheets cannot be opened: view.open into it
	// is refused with edit.locked (definition id, English name), and so is a push-in in the UI. The current location may
	// stay in a block locked while it is shown. Anyone can unlock (D-042 Q4; M8 roles hide it in student mode).
	// Adds (definitions are named by id text or English name; default: the block placed by the single selected
	// instance, else the current block, T-096):
	//   block.lock {definition?, recursive?}    one undo step; a block locked already stays as it is (no step)
	//   block.unlock {definition?, recursive?}  one undo step; a block not locked stays as it is (no step)
	// With recursive (default false) every block the named one places, directly or nested, is changed in the same step,
	// except library (read-only) definitions and the root; ones already in the wanted state stay as they are.
	// Refused: edit.unknownDefinition (the text), edit.notBlock (id) for a part or unknown kind, edit.rootDefinition (id)
	// for the project's root, edit.readOnlyDefinition for a library definition (Transaction::commit).
	void addBlockLockCommands(CommandRegistry& registry);
}
