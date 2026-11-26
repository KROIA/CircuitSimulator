// @file TST_reports.h
// @brief Tests of the reports (T-105, H1, D-045 Q8): BOM grouping by article and by part on the star-delta example,
// nested block instances counted per placement, the star-delta wire list CSV against its golden, CSV quoting, the
// XLSX workbook read back with OpenXLSX, refused arguments and the CLI --export-report run.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_projectSession.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include <OpenXLSX.hpp>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace ReportTestHelpers
{
	using namespace CircuitSimulator;

	const QString kStarDelta = QStringLiteral(":/examples/stardelta.csim");
	const QString kNested = QStringLiteral(":/examples/nested.csim");

	inline QString wireListGoldenPath() { return QStringLiteral(CS_FIXTURES_DIR "/reports/stardelta-wireList.csv"); }

	inline QByteArray contentOf(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	// The row of query.bom whose tags include `tag`; empty when none does.
	inline QVariantMap bomRowWith(const QVariantList& rows, const QString& tag)
	{
		for (const QVariant& row : rows)
			if (row.toMap().value(QStringLiteral("tags")).toStringList().contains(tag))
				return row.toMap();
		return {};
	}

	inline int totalQuantity(const QVariantList& rows)
	{
		int total = 0;
		for (const QVariant& row : rows)
			total += row.toMap().value(QStringLiteral("quantity")).toInt();
		return total;
	}
}

class TST_reports : public UnitTest::Test
{
	TEST_CLASS(TST_reports)
public:
	TST_reports()
		: Test("TST_reports")
	{
		ADD_TEST(TST_reports::starDeltaBomGrouping);
		ADD_TEST(TST_reports::nestedInstancesCounted);
		ADD_TEST(TST_reports::wireListCsvGolden);
		ADD_TEST(TST_reports::csvQuotingAndOrder);
		ADD_TEST(TST_reports::xlsxReadBack);
		ADD_TEST(TST_reports::refusedArguments);
		ADD_TEST(TST_reports::cliExportsReport);
	}

private:
	TEST_FUNCTION(starDeltaBomGrouping)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReportTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kStarDelta } }).ok);

		// By part: the three contactors share the coil part; every one of the 10 devices (with the motor protection
		// switch Q0, T-195) is counted once.
		const QVariantList byPart = session.run(QStringLiteral("query.bom"), { { "grouping", "part" } }).data.toList();
		TEST_COMPARE(totalQuantity(byPart), 10);
		TEST_COMPARE(byPart.size(), 8);
		const QVariantMap coils = bomRowWith(byPart, "-K1");
		TEST_COMPARE(coils.value("quantity").toInt(), 3);
		TEST_COMPARE(coils.value("tags").toStringList(), QStringList({ "-K1", "-K2", "-K3" }));
		TEST_COMPARE(coils.value("part").toString(), QString("Contactor / relay coil"));
		TEST_COMPARE(bomRowWith(byPart, "-T1").value("part").toString(), QString("Timer on-delay"));	// the coil names it, not its contacts
		TEST_COMPARE(byPart.front().toMap().value("tags").toStringList(), QStringList({ "-G1" }));	// rows in tag order

		// By article: K1 and K2 share an order number, K3 has another; the rest stays grouped by part name.
		TEST_ASSERT(session.run(QStringLiteral("device.setArticle"), { { "device", "K1" }, { "manufacturer", "Siemens" }, { "orderNumber", "3RT2015" }, { "description", "Contactor 7 A" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("device.setArticle"), { { "device", "K2" }, { "manufacturer", "Siemens" }, { "orderNumber", "3RT2015" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("device.setArticle"), { { "device", "K3" }, { "manufacturer", "Siemens" }, { "orderNumber", "3RT2016" } }).ok);
		const QVariantList byArticle = session.run(QStringLiteral("query.bom")).data.toList();	// article is the default
		TEST_COMPARE(totalQuantity(byArticle), 10);
		TEST_COMPARE(byArticle.size(), 9);
		const QVariantMap shared = bomRowWith(byArticle, "-K1");
		TEST_COMPARE(shared.value("quantity").toInt(), 2);
		TEST_COMPARE(shared.value("tags").toStringList(), QStringList({ "-K1", "-K2" }));
		TEST_COMPARE(shared.value("manufacturer").toString(), QString("Siemens"));
		TEST_COMPARE(shared.value("orderNumber").toString(), QString("3RT2015"));
		TEST_COMPARE(shared.value("description").toString(), QString("Contactor 7 A"));
		const QVariantMap other = bomRowWith(byArticle, "-K3");
		TEST_COMPARE(other.value("quantity").toInt(), 1);
		TEST_COMPARE(other.value("orderNumber").toString(), QString("3RT2016"));
		TEST_COMPARE(bomRowWith(byArticle, "-M1").value("quantity").toInt(), 1);

		// Grouping by part ignores the article; the article texts are listed.
		const QVariantMap allCoils = bomRowWith(session.run(QStringLiteral("query.bom"), { { "grouping", "part" } }).data.toList(), "-K3");
		TEST_COMPARE(allCoils.value("quantity").toInt(), 3);
		TEST_COMPARE(allCoils.value("orderNumber").toString(), QString("3RT2015, 3RT2016"));
	}

	TEST_FUNCTION(nestedInstancesCounted)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReportTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kNested } }).ok);
		const QVariantList rows = session.run(QStringLiteral("query.bom")).data.toList();
		// G1, S1, S2 in the root; H1 in each of A1 and A2; T1 in the timer stage A3 of each: 7 devices. The block
		// instances A1, A2, A3 are not items.
		TEST_COMPARE(totalQuantity(rows), 7);
		const QVariantMap lamps = bomRowWith(rows, "A1/-H1");
		TEST_COMPARE(lamps.value("quantity").toInt(), 2);
		TEST_COMPARE(lamps.value("tags").toStringList(), QStringList({ "A1/-H1", "A2/-H1" }));
		const QVariantMap timers = bomRowWith(rows, "A2/A3/-T1");
		TEST_COMPARE(timers.value("quantity").toInt(), 2);
		TEST_COMPARE(timers.value("tags").toStringList(), QStringList({ "A1/A3/-T1", "A2/A3/-T1" }));
		TEST_COMPARE(timers.value("part").toString(), QString("Timer on-delay"));
		TEST_ASSERT(bomRowWith(rows, "-A1").isEmpty() && bomRowWith(rows, "A1/-A3").isEmpty());
		TEST_COMPARE(bomRowWith(rows, "-S2").value("quantity").toInt(), 2);

		// The wire list lists each block definition once, the root first; a port reads its port name.
		const QVariantList wires = session.run(QStringLiteral("query.wireList")).data.toList();
		QStringList blocks;
		bool portSeen = false;
		for (const QVariant& wire : wires)
		{
			const QVariantMap row = wire.toMap();
			if (!blocks.contains(row.value("block").toString()))
				blocks.append(row.value("block").toString());
			portSeen = portSeen || (row.value("block").toString() == "Timer stage" && !row.value("from").toString().contains(':'));
		}
		TEST_COMPARE(blocks, QStringList({ "Two delayed lights (nested blocks)", "Delayed light", "Timer stage" }));
		TEST_ASSERT(portSeen);
	}

	TEST_FUNCTION(wireListCsvGolden)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReportTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("wires.csv");
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kStarDelta } }).ok);
		const CommandResult exported = session.run(QStringLiteral("report.export"), { { "kind", "wireList" }, { "file", path } });
		TEST_ASSERT(exported.ok);
		const QByteArray written = contentOf(path);
		TEST_ASSERT(written.startsWith("\xEF\xBB\xBF" "Block;Net;From;From location;To;To location\r\n"));
		TEST_COMPARE(exported.data.toInt(), int(written.count("\r\n")) - 1);
		const QByteArray golden = contentOf(wireListGoldenPath());
		TEST_ASSERT_M(!golden.isEmpty() && written == golden, ("wire list differs from " + wireListGoldenPath() + ":\n" + QString::fromUtf8(written)).toStdString());

		// Deterministic: a second run gives the same bytes; the query gives the same rows.
		TEST_ASSERT(session.run(QStringLiteral("report.export"), { { "kind", "wireList" }, { "file", path } }).ok);
		TEST_ASSERT(contentOf(path) == written);
		TEST_COMPARE(session.run(QStringLiteral("query.wireList")).data.toList().size(), exported.data.toInt());
	}

	TEST_FUNCTION(csvQuotingAndOrder)
	{
		TEST_START;
		using namespace CircuitSimulator;

		ReportTable table;
		table.headers = QStringList{ "A", "B" };
		table.rows.push_back(QVariantList{ 3, QString::fromUtf8("x;y \"z\" \xc3\xa4") });
		table.rows.push_back(QVariantList{ QString("line\nbreak"), QString() });
		TEST_COMPARE(reportCsv(table), QByteArray("\xEF\xBB\xBF" "A;B\r\n3;\"x;y \"\"z\"\" \xc3\xa4\"\r\n\"line\nbreak\";\r\n"));

		TEST_ASSERT(naturalLess("K2", "K10") && !naturalLess("K10", "K2"));
		TEST_ASSERT(naturalLess("-K1", "-k2") && naturalLess("A1/-H1", "A2/-H1") && naturalLess("K01", "K2"));
		TEST_ASSERT(!naturalLess("K1", "K1") && naturalLess("K1", "K1a"));
	}

	TEST_FUNCTION(xlsxReadBack)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReportTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath(QString::fromUtf8("St\xc3\xbc" "ckliste.xlsx"));	// a non-ASCII name
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kStarDelta } }).ok);
		const int bomRows = int(session.run(QStringLiteral("query.bom")).data.toList().size());
		const QVariantList wires = session.run(QStringLiteral("query.wireList")).data.toList();
		const CommandResult exported = session.run(QStringLiteral("report.export"), { { "kind", "all" }, { "file", path } });
		TEST_ASSERT_M(exported.ok, (exported.diagnostics.empty() ? std::string() : exported.diagnostics.front().arguments.join(' ').toStdString()));
		TEST_COMPARE(exported.data.toInt(), bomRows + int(wires.size()));
		TEST_COMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden).size(), qsizetype(1));	// no temporary file left

		std::vector<std::string> names;
		std::string quantityHeader;
		std::string firstTags;
		int64_t firstQuantity = 0;
		bool quantityIsNumber = false;
		uint32_t bomLastRow = 0;
		uint32_t wireLastRow = 0;
		std::string wireFrom;
		try
		{
			OpenXLSX::XLDocument document;
			document.open(path.toStdString());
			OpenXLSX::XLWorkbook workbook = document.workbook();
			names = workbook.worksheetNames();
			OpenXLSX::XLWorksheet bom = workbook.worksheet("BOM");
			quantityHeader = bom.cell("A1").value().getString();
			quantityIsNumber = bom.cell("A2").value().type() == OpenXLSX::XLValueType::Integer;
			firstQuantity = quantityIsNumber ? bom.cell("A2").value().get<int64_t>() : 0;
			firstTags = bom.cell("B2").value().getString();
			bomLastRow = bom.lastCell().row();
			OpenXLSX::XLWorksheet wireSheet = workbook.worksheet("Wire list");
			wireLastRow = wireSheet.lastCell().row();
			wireFrom = wireSheet.cell("C2").value().getString();
			document.close();
		}
		catch (const std::exception& exception)
		{
			TEST_FAIL(std::string("OpenXLSX: ") + exception.what());
		}
		TEST_ASSERT(names == std::vector<std::string>({ "BOM", "Wire list" }));
		TEST_COMPARE(quantityHeader, std::string("Quantity"));
		TEST_ASSERT(quantityIsNumber);
		TEST_COMPARE(firstQuantity, int64_t(1));
		TEST_COMPARE(firstTags, std::string("-G1"));
		TEST_COMPARE(bomLastRow, uint32_t(bomRows + 1));
		TEST_COMPARE(wireLastRow, uint32_t(wires.size() + 1));
		TEST_COMPARE(QString::fromStdString(wireFrom), wires.front().toMap().value("from").toString());

		// One kind writes one sheet; an existing file is replaced.
		TEST_ASSERT(session.run(QStringLiteral("report.export"), { { "kind", "bom" }, { "file", path } }).ok);
		try
		{
			OpenXLSX::XLDocument document;
			document.open(path.toStdString());
			names = document.workbook().worksheetNames();
			document.close();
		}
		catch (const std::exception& exception)
		{
			TEST_FAIL(std::string("OpenXLSX: ") + exception.what());
		}
		TEST_ASSERT(names == std::vector<std::string>({ "BOM" }));
	}

	TEST_FUNCTION(refusedArguments)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace ReportTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kStarDelta } }).ok);
		const auto refusal = [&session](const QVariantMap& args) {
			const CommandResult result = session.run(QStringLiteral("report.export"), args);
			return result.ok || result.diagnostics.empty() ? QString() : result.diagnostics.front().code + " " + result.diagnostics.front().arguments.value(1);
		};
		TEST_COMPARE(refusal({ { "kind", "bom" }, { "file", dir.filePath("bom.txt") } }), QString("command.badArgument file"));
		TEST_COMPARE(refusal({ { "kind", "all" }, { "file", dir.filePath("bom.csv") } }), QString("command.badArgument kind"));
		TEST_COMPARE(refusal({ { "kind", "parts" }, { "file", dir.filePath("bom.csv") } }), QString("command.badArgument kind"));
		TEST_COMPARE(refusal({ { "kind", "bom" }, { "file", dir.filePath("bom.csv") }, { "grouping", "maker" } }), QString("command.badArgument grouping"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("report.export"), { { "kind", "bom" }, { "file", dir.filePath("missing/bom.csv") } })), QString("file.writeFailed"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("report.export"), { { "kind", "bom" }, { "file", dir.filePath("missing/bom.xlsx") } })), QString("file.writeFailed"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("query.bom"), { { "grouping", "maker" } })), QString("command.badArgument"));
		TEST_ASSERT(!QFile::exists(dir.filePath("bom.csv")));
	}

	TEST_FUNCTION(cliExportsReport)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace ReportTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		CliOptions options;
		options.project = kStarDelta;
		options.reportKind = QStringLiteral("bom");
		options.reportFile = dir.filePath("bom.csv");
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.contains("report bom 8 rows") && output.endsWith("result pass\n"), output.toStdString());
		const QByteArray csv = contentOf(options.reportFile);
		TEST_ASSERT(csv.startsWith("\xEF\xBB\xBF" "Quantity;Device tags;Part;Manufacturer;Order number;Description\r\n"));
		TEST_ASSERT(csv.contains("3;-K1, -K2, -K3;Contactor / relay coil;;;\r\n"));

		options.reportFile = dir.filePath("bom.pdf");
		const QString refused = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 1 && refused.contains("command.badArgument") && refused.endsWith("result fail\n"), refused.toStdString());
	}
};

TEST_INSTANTIATE(TST_reports);
