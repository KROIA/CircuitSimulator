// @file Clipboard.h
// @brief The system clipboard for the clipboard commands (B8): fragments under their MIME type, copy as image.
#pragma once

#include "ui/ActionHub.h"

namespace CircuitSimulator
{
	// Pixels per grid of copy as image: twice the screen's 100 %, sharp enough for a worksheet.
	constexpr double kCopyImagePixelsPerGrid = 40;

	// Makes the hub's clipboard actions use the system clipboard (QClipboard), so a fragment pastes into another
	// sheet, project or app instance:
	//   - edit.copy and edit.cut put the fragment the command returns on it as kFragmentMimeType;
	//   - edit.paste passes the fragment found there; it is enabled only while the clipboard has one;
	//   - edit.copy, edit.cut and edit.duplicate are enabled only with a selection.
	// Also adds to the hub's session registry (absent in the CLI; edit and simulation mode):
	//   edit.copyImage (Ctrl+Shift+C) -> image   the selection's box (no selection: the whole sheet) with a margin of
	//     2 grid, in the print theme, as PNG-able image and as SVG (image/svg+xml) on the clipboard; while simulating
	//     with the live state of the shown instance (the latest frame; contacts as switched, energised colours, value
	//     texts; no flow dots), unlike export and print, which always draw the rest position (D-061 G4)
	CIRCUIT_SIMULATOR_API void setUpClipboard(ActionHub& hub);
}
