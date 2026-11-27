// @file ReportWriter.h
// @brief Report files (T-105, H1, D-045 Q8): the BOM and the wire list as tables (ReportTable, model/Reports.h),
// written as CSV or as an XLSX workbook (OpenXLSX).
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Diagnostic.h"
#include "model/Reports.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <vector>

namespace CircuitSimulator
{
	// The table as CSV: UTF-8 with a byte order mark (Excel reads the encoding from it), `;` between cells, CRLF after
	// every line, the header line first. A cell holding `;`, `"`, CR or LF is quoted, its `"` doubled. Deterministic:
	// the same table gives the same bytes.
	CIRCUIT_SIMULATOR_API QByteArray reportCsv(const ReportTable& table);
	// Writes reportCsv() to `path` (writeFileBytes(): all or nothing, tried again while the old file is held, I-015). Fails with file.writeFailed (path, reason).
	CIRCUIT_SIMULATOR_API bool writeReportCsv(const QString& path, const ReportTable& table, Diagnostic& error);
	// Writes an XLSX workbook with one worksheet per table, in order, named by the table: the header row, then the rows;
	// int and double cells as numbers. An existing file is replaced (tried again while it is held, I-015). Fails with file.writeFailed (path, reason).
	CIRCUIT_SIMULATOR_API bool writeReportXlsx(const QString& path, const std::vector<ReportTable>& tables, Diagnostic& error);
}
