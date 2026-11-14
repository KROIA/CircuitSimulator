// @file ExportCommands.h
// @brief Page export (T-110, A15, D-045 Q4/Q5): file.exportPdf, file.exportSvg and file.exportPng. Registered by
// addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (any mode, a project open; render/PageRenderer.h, print theme, 1:1 on paper, edit-mode look):
	//   file.exportPdf {file, scope?, language?} -> {pages, files}
	//     one PDF; scope all (default: documentPages(), footer "Page n of N") or sheet (the shown sheet)
	//   file.exportSvg {file, scope?, language?} -> {pages, files}
	//   file.exportPng {file, scope?, dpi?, language?} -> {pages, files}
	//     scope sheet (default: the shown sheet) or all; dpi 10..1200, default 150
	//     One page goes to `file`; several pages go to one file each, named <base>-<n>.<ext> with n 1-based and
	//     zero-padded to the digits of the page count, next to `file`.
	// `language` is that of block names and the title block (default en). `files` lists the paths written, `pages`
	// their page count. PDF footers number the pages of the file. An SVG or PNG page of scope all is numbered as in the
	// document; with scope sheet it carries the sheet's place in documentPages() (no footer when it is not there).
	// Every file is written all or nothing and tried again while an old file is held (writeFileBytes(), I-015).
	// Refused: command.badArgument (command id, argument name) for a file without the matching extension (.pdf, .svg,
	// .png), an unknown scope, a dpi out of range, or scope sheet without a shown schematic sheet; file.writeFailed
	// (path, reason) when a file cannot be written (the files written before it stay).
	void addExportCommands(CommandRegistry& registry);
}
