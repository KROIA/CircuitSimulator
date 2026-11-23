// @file ReportCommands.h
// @brief Reports (T-105, H1, D-045 Q8): query.bom, query.wireList and report.export. Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (any mode; the whole project from its root, model/Reports.h; `language` of part and block names, default en):
	//   query.bom {grouping?, language?} -> [{quantity, tags (list), part, manufacturer, orderNumber, description}]
	//     grouping article (default: manufacturer + order number where stated, else part name) or part (part name)
	//   query.wireList {language?} -> [{block, net, from, fromLocation, to, toLocation}]
	//   report.export {kind, file, grouping?, language?} -> number of rows written
	//     kind bom, wireList or all (XLSX only: both sheets); the format comes from the extension of `file`: .csv
	//     (UTF-8 with BOM, `;`) or .xlsx (sheets "BOM" and "Wire list"); file/ReportWriter.h.
	// Refused: command.badArgument (command id, argument name) for an unknown grouping or kind, a file without a .csv or
	// .xlsx extension, or kind all to CSV; file.writeFailed (path, reason) when the file cannot be written.
	void addReportCommands(CommandRegistry& registry);
}
