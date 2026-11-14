// @file ReportWriter.h
// @brief Report files (T-105, H1, D-045 Q8): the BOM and the wire list (model/Reports.h) as tables, written as CSV or
// as an XLSX workbook (OpenXLSX).
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Diagnostic.h"
#include "model/Reports.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <vector>

namespace CircuitSimulator
{
	// A report as a table. A cell is a QString or an int (a number in XLSX).
	struct ReportTable
	{
		QString name;			// the XLSX sheet name: "BOM", "Wire list" (translated, context CircuitSimulator::Reports)
		QStringList headers;	// column titles (translated)
		std::vector<QVariantList> rows;
	};

	// BOM columns: Quantity, Device tags (joined by ", "), Part, Manufacturer, Order number, Description.
	CIRCUIT_SIMULATOR_API ReportTable bomTable(const std::vector<BomEntry>& entries);
	// Wire list columns: Block, Net, From, From location, To, To location.
	CIRCUIT_SIMULATOR_API ReportTable wireListTable(const std::vector<WireListEntry>& entries);

	// The table as CSV: UTF-8 with a byte order mark (Excel reads the encoding from it), `;` between cells, CRLF after
	// every line, the header line first. A cell holding `;`, `"`, CR or LF is quoted, its `"` doubled. Deterministic:
	// the same table gives the same bytes.
	CIRCUIT_SIMULATOR_API QByteArray reportCsv(const ReportTable& table);
	// Writes reportCsv() to `path` (writeFileBytes(): all or nothing, tried again while the old file is held, I-015). Fails with file.writeFailed (path, reason).
	CIRCUIT_SIMULATOR_API bool writeReportCsv(const QString& path, const ReportTable& table, Diagnostic& error);
	// Writes an XLSX workbook with one worksheet per table, in order, named by the table: the header row, then the rows;
	// int cells as numbers. An existing file is replaced (tried again while it is held, I-015). Fails with file.writeFailed (path, reason).
	CIRCUIT_SIMULATOR_API bool writeReportXlsx(const QString& path, const std::vector<ReportTable>& tables, Diagnostic& error);
}
