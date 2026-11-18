// @file ExportCommands.h
// @brief Page export (T-110, A15, D-045 Q4/Q5; report pages T-112): file.exportPdf, file.exportSvg and file.exportPng. Registered by
// addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (any mode, a project open; render/PageRenderer.h, print theme, 1:1 on paper, edit-mode look):
	//   file.exportPdf {file, scope?, reports?, language?} -> {pages, files}
	//     one PDF; scope all (default: documentPages(), footer "Page n of N") or sheet (the shown sheet)
	//   file.exportSvg {file, scope?, reports?, language?} -> {pages, files}
	//   file.exportPng {file, scope?, dpi?, reports?, language?} -> {pages, files}
	//     scope sheet (default: the shown sheet) or all; dpi 10..1200, default 150
	//     One page goes to `file`; several pages go to one file each, named <base>-<n>.<ext> with n 1-based and
	//     zero-padded to the digits of the page count, next to `file`.
	// `reports` (default true in every format, T-112): the document ends with the report pages (reportPages(): BOM, then
	// wire list), so scope all exports them (SVG and PNG: one file each, like the sheets) and every footer counts them;
	// scope sheet never exports one. False: the sheets only.
	// `language` is that of block names, the title block and the report texts (default en). `files` lists the paths written, `pages`
	// their page count. PDF footers number the pages of the file. An SVG or PNG page of scope all is numbered as in the
	// document; with scope sheet it carries the sheet's place in documentPages() (no footer when it is not there).
	// Every file is written all or nothing and tried again while an old file is held (writeFileBytes(), I-015).
	// Refused: command.badArgument (command id, argument name) for a file without the matching extension (.pdf, .svg,
	// .png), an unknown scope, a dpi out of range, or scope sheet without a shown schematic sheet; file.writeFailed
	// (path, reason) when a file cannot be written (the files written before it stay).
	void addExportCommands(CommandRegistry& registry);
}
