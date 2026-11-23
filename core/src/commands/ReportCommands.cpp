// @file ReportCommands.cpp
// @brief query.bom, query.wireList and report.export (T-105).
#include "ReportCommands.h"
#include "file/ReportWriter.h"
#include "model/Reports.h"
#include <QFileInfo>
#include <optional>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kAnyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;

		CommandResult failure(const Diagnostic& diagnostic)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		CommandResult badArgument(const QString& command, const QString& argument)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Command;
			diagnostic.code = QStringLiteral("command.badArgument");
			diagnostic.arguments = QStringList{ command, argument };
			return failure(diagnostic);
		}

		CommandResult success(const QVariant& data)
		{
			CommandResult result;
			result.data = data;
			return result;
		}

		std::optional<BomGrouping> groupingOf(const Args& args)
		{
			const QString text = args.value(QStringLiteral("grouping"), QStringLiteral("article")).toString();
			if (text == QLatin1String("article"))
				return BomGrouping::Article;
			if (text == QLatin1String("part"))
				return BomGrouping::Part;
			return std::nullopt;
		}

		QString languageOf(const Args& args)
		{
			const QString language = args.value(QStringLiteral("language")).toString();
			return language.isEmpty() ? QStringLiteral("en") : language;
		}

		ArgumentInfo groupingArgument()
		{
			return { QStringLiteral("grouping"), Type::Text, false, QStringLiteral("article (default: manufacturer + order number, else part name) or part") };
		}

		ArgumentInfo languageArgument()
		{
			return { QStringLiteral("language"), Type::Text, false, QStringLiteral("language of part and block names, e.g. de; default en") };
		}
	}

	void addReportCommands(CommandRegistry& registry)
	{
		const unsigned query = kAnyMode | CommandFlag::Query;

		registry.add({ QStringLiteral("query.bom"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The bill of materials of the project: quantity, device tags, part, manufacturer, order number, description.")),
					   { groupingArgument(), languageArgument() }, query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Bill of Materials")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const std::optional<BomGrouping> grouping = groupingOf(args);
						 if (!grouping)
							 return badArgument(QStringLiteral("query.bom"), QStringLiteral("grouping"));
						 QVariantList rows;
						 for (const BomEntry& entry : billOfMaterials(context.project, *grouping, languageOf(args)))
							 rows.append(QVariantMap{ { QStringLiteral("quantity"), entry.quantity },
													  { QStringLiteral("tags"), entry.tags },
													  { QStringLiteral("part"), entry.part },
													  { QStringLiteral("manufacturer"), entry.manufacturer },
													  { QStringLiteral("orderNumber"), entry.orderNumber },
													  { QStringLiteral("description"), entry.description } });
						 return success(rows);
					 });

		registry.add({ QStringLiteral("query.wireList"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The wire list of the project: per block, each connection from pin to pin with its net name and locations.")),
					   { languageArgument() }, query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Wire List")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 QVariantList rows;
						 for (const WireListEntry& entry : wireList(context.project, languageOf(args)))
							 rows.append(QVariantMap{ { QStringLiteral("block"), entry.block },
													  { QStringLiteral("net"), entry.net },
													  { QStringLiteral("from"), entry.from },
													  { QStringLiteral("fromLocation"), entry.fromLocation },
													  { QStringLiteral("to"), entry.to },
													  { QStringLiteral("toLocation"), entry.toLocation } });
						 return success(rows);
					 });

		registry.add({ QStringLiteral("report.export"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Writes the bill of materials or the wire list as a CSV or Excel file; the format comes from the file extension.")),
					   { { QStringLiteral("kind"), Type::Text, true, QStringLiteral("bom, wireList, or all (both sheets, .xlsx only)") },
						 { QStringLiteral("file"), Type::Text, true, QStringLiteral("path ending in .csv or .xlsx") },
						 groupingArgument(),
						 languageArgument() },
					   kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export Report")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("report.export");
						 const QString kind = args.value(QStringLiteral("kind")).toString();
						 const QString path = args.value(QStringLiteral("file")).toString();
						 const QString suffix = QFileInfo(path).suffix().toLower();
						 const bool xlsx = suffix == QLatin1String("xlsx");
						 if (!xlsx && suffix != QLatin1String("csv"))
							 return badArgument(id, QStringLiteral("file"));
						 const bool bom = kind == QLatin1String("bom") || kind == QLatin1String("all");
						 const bool wires = kind == QLatin1String("wireList") || kind == QLatin1String("all");
						 if ((!bom && !wires) || (bom && wires && !xlsx))
							 return badArgument(id, QStringLiteral("kind"));
						 const std::optional<BomGrouping> grouping = groupingOf(args);
						 if (!grouping)
							 return badArgument(id, QStringLiteral("grouping"));
						 std::vector<ReportTable> tables;
						 if (bom)
							 tables.push_back(bomTable(billOfMaterials(context.project, *grouping, languageOf(args))));
						 if (wires)
							 tables.push_back(wireListTable(wireList(context.project, languageOf(args))));
						 Diagnostic error;
						 if (!(xlsx ? writeReportXlsx(path, tables, error) : writeReportCsv(path, tables.front(), error)))
							 return failure(error);
						 int rows = 0;
						 for (const ReportTable& table : tables)
							 rows += int(table.rows.size());
						 return success(rows);
					 });
	}
}
