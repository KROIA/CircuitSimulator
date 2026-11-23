// @file Reports.h
// @brief Report data (T-105, H1, D-045 Q8): the bill of materials (BOM) and the wire list of a project, derived from
// the model, never stored. ReportWriter (file/) writes them as CSV or XLSX; ReportPages (render/) draws them as
// table pages of the PDF (T-112).
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include <QString>
#include <QStringList>
#include <QVariant>
#include <vector>

namespace CircuitSimulator
{
	// How billOfMaterials() groups its items.
	enum class BomGrouping
	{
		Article,	// by manufacturer + order number where the device states an order number, else by part name
		Part		// by part name only
	};

	// One row of the BOM: a group of placed devices.
	struct BomEntry
	{
		int quantity = 0;
		QStringList tags;		// designation of every device of the group, natural order, e.g. "-K1", "A1/A3/-T1"
		QString part;			// part name(s); distinct names joined by ", "
		QString manufacturer;	// the article texts of the group's devices; distinct non-empty ones joined by ", "
		QString orderNumber;
		QString description;
	};

	// The BOM of the project: one item per device of each placed block instance, counted through nested block
	// instances from the root (a block placed twice lists its devices twice). An item is a device bound to at least one
	// part instance; its part is the first bound part (instance id order) that has a tag letter, else the first bound
	// part. Not listed: devices of block instances (the block's content is), devices without placed parts, and part
	// instances without a device (ports, earth, fan-outs, unbound contacts). A terminal strip (a device of terminals,
	// T-164) is one item per terminal, tagged with its number: "-X1:1". A block already open on the walk is not
	// entered again. Tags: the instance path of the block occurrence as tags joined by "/" (else "#<id>"), then
	// deviceDesignation() on the sheet of the item's part, e.g. "A1/A3/-T1". Rows come in the natural order of their
	// first tag; names in `language`, else English.
	CIRCUIT_SIMULATOR_API std::vector<BomEntry> billOfMaterials(const Project& project, BomGrouping grouping,
																 const QString& language = QStringLiteral("en"));

	// One row of the wire list: a connection between two pins of one net.
	struct WireListEntry
	{
		QString block;			// name of the block definition whose sheets hold the connection
		QString net;			// the names of the net's labels, distinct, sorted, joined by ", "; empty when unnamed
		QString from;			// "designation:terminal", e.g. "-K1:13"
		QString fromLocation;	// "sheet.column" of the pin, e.g. "1.4" (referenceText)
		QString to;
		QString toLocation;
	};

	// The wire list of the project as a connection list (D-045 Q8), per block definition: the root first, then every
	// block definition the root reaches, once, in walk order (depth-first, instances in id order, as the PDF lists the
	// sheets, Q5); locked blocks are left out. Each net (Definition::nets(), labels joined across the block's sheets)
	// with at least two pins gives a chain of connections through its pins in drawing order (sheet number, then x,
	// then y, then text): n pins, n - 1 rows. A pin reads "designation:terminal" (deviceDesignation on its sheet, then the
	// terminal designation, else the pin's name); a port reads its port name; another pin without a device reads
	// "<part name>:<pin>".
	CIRCUIT_SIMULATOR_API std::vector<WireListEntry> wireList(const Project& project, const QString& language = QStringLiteral("en"));

	// A report as a table. A cell is a QString or an int (a number in XLSX).
	struct ReportTable
	{
		QString name;			// the XLSX sheet name: "BOM", "Wire list" (translated, context CircuitSimulator::Reports)
		QStringList headers;	// column titles (translated)
		std::vector<QVariantList> rows;
	};

	// The report tables (T-105; here since T-112, so the report pages in render/ show the columns of the CSV and XLSX
	// files). BOM columns: Quantity, Device tags (joined by ", "), Part, Manufacturer, Order number, Description.
	CIRCUIT_SIMULATOR_API ReportTable bomTable(const std::vector<BomEntry>& entries);
	// Wire list columns: Block, Net, From, From location, To, To location.
	CIRCUIT_SIMULATOR_API ReportTable wireListTable(const std::vector<WireListEntry>& entries);

	// Natural order of two texts: digit runs compare by value ("K2" < "K10"), the rest case-insensitively, then
	// exactly, so the order is total and deterministic.
	CIRCUIT_SIMULATOR_API bool naturalLess(const QString& a, const QString& b);
}
