// @file TST_docSlice.h
// @brief The M4 documentation vertical slice (T-115, unittests/fixtures/docSlice.csim; D-045 Q2, Q5): the fixture
// loads and round-trips; pressing S1 energizes Q1 and its main contacts close and run the motor; the contact mirror
// under Q1 lists the main contacts at 1.3 (crossReferences() and the rendered SVG text); the CLI exports two
// schematic pages as PDF and as SVG with the mirror and reference texts; the project check finds nothing.
// The fixture: root "Documentation slice" with two A3-landscape sheets. Power (sheet 1): mains X1 -> main contacts
// Q1 (40, 40) -> motor M1, PE of X1 and M1 on the potential PE, X1's N on the potential N; the 24 V supply G1 feeds
// the page references L+ and M- at (108, 34) and (108, 46). Control (sheet 2): L+ (56, 24) -> pushbutton S1 ->
// coil Q1 (40, 50) -> M- (56, 52).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_pageExport.h"
#include <QFile>
#include <QTemporaryDir>

namespace DocSliceTestHelpers
{
	using namespace CircuitSimulator;

	inline QString fixturePath()
	{
		return QStringLiteral(CS_FIXTURES_DIR "/docSlice.csim");
	}

	inline bool flag(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok && result.data.toBool();
	}

	// The device tagged `tag` in `block`; 0 when none.
	inline Id deviceTagged(const Definition& block, const QString& tag)
	{
		for (const Device& device : block.devices())
			if (device.tag == tag)
				return device.id();
		return 0;
	}

	// The texts of an SVG's <text> elements, trimmed.
	inline QStringList svgTexts(const QString& svg)
	{
		static const QRegularExpression text(QStringLiteral("<text[^>]*>(.*?)</text>"), QRegularExpression::DotMatchesEverythingOption);
		QStringList texts;
		for (QRegularExpressionMatchIterator it = text.globalMatch(svg); it.hasNext();)
			texts.append(it.next().captured(1).trimmed());
		return texts;
	}

	// The schematic pages of the document (report pages, T-112, have no sheet).
	inline int schematicPages(const std::vector<DocumentPage>& pages)
	{
		return int(std::count_if(pages.begin(), pages.end(), [](const DocumentPage& page) { return page.sheet != 0; }));
	}

	// `bytes` without the "writtenBy" value.
	inline QByteArray withoutWriter(QByteArray bytes)
	{
		static const QRegularExpression writer(QStringLiteral("\"writtenBy\": \"[^\"]*\""));
		return QString::fromUtf8(bytes).replace(writer, QString()).toUtf8();
	}

	const QStringList kMirror = { "1.3 1-2", "1.3 3-4", "1.3 5-6" };
}

class TST_docSlice : public UnitTest::Test
{
	TEST_CLASS(TST_docSlice)
public:
	TST_docSlice()
		: Test("TST_docSlice")
	{
		ADD_TEST(TST_docSlice::loadsAndRoundTrips);
		ADD_TEST(TST_docSlice::pushbuttonClosesMainContacts);
		ADD_TEST(TST_docSlice::contactMirror);
		ADD_TEST(TST_docSlice::mirrorInRenderedSvg);
		ADD_TEST(TST_docSlice::cliExportsTwoPages);
		ADD_TEST(TST_docSlice::checkFindsNothing);
	}

private:
	// Format v2; two A3-landscape sheets Power and Control; reading the file and writing it again gives the same bytes
	// (except "writtenBy", the writer's own version, so the fixture survives a release bump).
	TEST_FUNCTION(loadsAndRoundTrips)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocSliceTestHelpers;

		QFile file(fixturePath());
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		const QByteArray bytes = file.readAll();
		TEST_ASSERT(bytes.contains("\"formatVersion\": 2"));
		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(bytes, project, error), (error.code + QLatin1Char(' ') + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(withoutWriter(writeProject(project)) == withoutWriter(bytes));

		Project loaded;
		int migratedFrom = -1;
		TEST_ASSERT(loadProject(fixturePath(), loaded, error, &migratedFrom));
		const Definition* root = loaded.definition(loaded.root);
		TEST_ASSERT(root && root->sheets().size() == 2);
		if (!root || root->sheets().size() != 2)
			return;
		TEST_COMPARE(root->sheets()[0].name, QString("Power"));
		TEST_COMPARE(root->sheets()[1].name, QString("Control"));
		for (const Sheet& sheet : root->sheets())
			TEST_COMPARE(sheet.format, QString("A3-landscape"));
		for (const auto& entry : loaded.definitions())
			for (const Sheet& sheet : entry.second.sheets())
				for (const Instance& instance : sheet.instances())
					TEST_ASSERT(loaded.definition(instance.definition) != nullptr);
		// Page references L+ and M- on both sheets, the potential PE on Power.
		QStringList power;
		QStringList control;
		for (const Label& label : root->sheets()[0].labels())
			power.append(label.name);
		for (const Label& label : root->sheets()[1].labels())
			control.append(label.name);
		TEST_ASSERT(power.contains("L+") && power.contains("M-") && power.count("PE") == 2);
		TEST_ASSERT(control.contains("L+") && control.contains("M-"));
	}

	// S1 pressed: the coil Q1 (Control) is fed through L+ and M-, pulls in, and its main contacts on Power close and
	// run the motor. Released: all drop out again.
	TEST_FUNCTION(pushbuttonClosesMainContacts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocSliceTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", fixturePath() } }).ok);
		const CommandResult start = session.run(QStringLiteral("sim.start"));
		TEST_ASSERT_M(start.ok, start.diagnostics.empty() ? std::string() : diagnosticLine(start.diagnostics.front()).toStdString());
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(!flag(session, "Q1.output"));
		TEST_ASSERT(!flag(session, "Q1.1.closed"));
		TEST_ASSERT(!flag(session, "M1.on"));

		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "kind", "set" }, { "value", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(flag(session, "S1.closed"));
		TEST_ASSERT(flag(session, "Q1.output"));
		TEST_ASSERT(flag(session, "Q1.1.closed"));
		TEST_ASSERT(flag(session, "Q1.3.closed"));
		TEST_ASSERT(flag(session, "Q1.5.closed"));
		TEST_ASSERT(flag(session, "M1.on"));

		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "kind", "set" }, { "value", false } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(!flag(session, "Q1.output"));
		TEST_ASSERT(!flag(session, "Q1.1.closed"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Q1: driver (coil A1-A2) at 2.3, the three main poles at 1.3 (EPLAN style, Q2); the page references pair across
	// the sheets: L+ and M- on Power (column 7) and on Control (column 4).
	TEST_FUNCTION(contactMirror)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocSliceTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(fixturePath(), project, error));
		const Definition& root = *project.definition(project.root);
		const std::shared_ptr<const CrossReferences> references = crossReferences(project, project.root);
		const DeviceCrossReference* q1 = references->device(deviceTagged(root, QStringLiteral("Q1")));
		TEST_ASSERT(q1);
		if (!q1)
			return;
		TEST_COMPARE(q1->drivers.size(), std::size_t(1));
		TEST_COMPARE(q1->drivers.front().terminals, QString("A1-A2"));
		TEST_COMPARE(q1->driverLocation(), QString("2.3"));
		TEST_COMPARE(q1->mirror(), kMirror);
		for (const CrossReferenceContact& contact : q1->contacts)
		{
			TEST_ASSERT(contact.kind == CrossReferenceContact::Kind::Main);
			TEST_COMPARE(contact.place.sheetNumber, 1);
		}

		TEST_COMPARE(references->pageReferences.size(), std::size_t(4));
		for (const PageReferenceCrossReference& reference : references->pageReferences)
		{
			TEST_COMPARE(reference.partners.size(), std::size_t(1));
			const PageReferenceCrossReference* partner = references->pageReference(reference.partners.front());
			TEST_ASSERT(partner && partner->name == reference.name && partner->place.sheetNumber != reference.place.sheetNumber);
			TEST_COMPARE(reference.place.location, QString(reference.place.sheetNumber == 1 ? "1.7" : "2.4"));
		}

		// query.crossReferences reports the same mirror.
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", fixturePath() } }).ok);
		const CommandResult query = session.run(QStringLiteral("query.crossReferences"));
		TEST_ASSERT(query.ok);
		bool found = false;
		for (const QVariant& device : query.data.toMap().value("devices").toList())
			if (device.toMap().value("tag").toString() == QLatin1String("Q1"))
			{
				found = true;
				TEST_COMPARE(device.toMap().value("mirror").toStringList(), kMirror);
				TEST_COMPARE(device.toMap().value("driverLocation").toString(), QString("2.3"));
			}
		TEST_ASSERT(found);
	}

	// The page of Control, rendered as SVG (PageRenderer), carries the mirror rows under the coil and "/1.7" at its
	// page references; the page of Power "/2.3" at the main contacts and "/2.4" at its page references.
	TEST_FUNCTION(mirrorInRenderedSvg)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocSliceTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(fixturePath(), project, error));
		const Definition& root = *project.definition(project.root);
		const Id power = root.sheets()[0].id();
		const Id control = root.sheets()[1].id();
		const DocumentPage controlPage = sheetPage(project, project.root, control);
		TEST_ASSERT(controlPage.pageMode);
		const QStringList controlTexts = svgTexts(QString::fromUtf8(renderPageSvg(project, controlPage, QStringLiteral("Control"), 2, 2, QStringLiteral("en"))));
		for (const QString& row : kMirror)
			TEST_ASSERT_M(controlTexts.contains(row), (row + " in " + controlTexts.join('|')).toStdString());
		TEST_COMPARE(controlTexts.count("/1.7"), qsizetype(2));
		TEST_ASSERT(controlTexts.contains("-Q1") && controlTexts.contains("-S1"));

		const QStringList powerTexts = svgTexts(QString::fromUtf8(renderPageSvg(project, sheetPage(project, project.root, power), QStringLiteral("Power"), 1, 2, QStringLiteral("en"))));
		TEST_ASSERT_M(powerTexts.contains("/2.3"), powerTexts.join('|').toStdString());
		TEST_COMPARE(powerTexts.count("/2.4"), qsizetype(2));
		for (const QString& row : kMirror)
			TEST_ASSERT(!powerTexts.contains(row));	// the mirror sits under the coil only
	}

	// CircuitSimCli --export-pdf: the two schematic pages (Power, Control; A3 landscape) come first; --export-svg: the
	// same pages, with the mirror texts on page 2 and the follower reference on page 1. Report pages (BOM, wire list;
	// T-112) may follow the schematic pages, so the total is read from the CLI's "export pdf <n> pages" line and only
	// the first two pages are checked as sheets.
	TEST_FUNCTION(cliExportsTwoPages)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace DocSliceTestHelpers;
		using namespace PageExportTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(fixturePath(), project, error));
		TEST_COMPARE(schematicPages(documentPages(project)), 2);

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		CliOptions options;
		options.project = fixturePath();
		options.exportPdf = dir.filePath("doc.pdf");
		options.exportSvg = dir.filePath("doc.svg");
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.endsWith("result pass\n"), output.toStdString());
		static const QRegularExpression pdfLine(QStringLiteral("^export pdf (\\d+) pages "), QRegularExpression::MultilineOption);
		const QRegularExpressionMatch match = pdfLine.match(output);
		TEST_ASSERT_M(match.hasMatch(), output.toStdString());
		const int total = match.captured(1).toInt();
		TEST_ASSERT_M(total >= 2, output.toStdString());
		const QByteArray pdf = contentOf(options.exportPdf);
		TEST_ASSERT(pdf.startsWith("%PDF-"));
		TEST_COMPARE(pdfPageCount(pdf), total);
		const std::vector<QSizeF> boxes = pdfMediaBoxes(pdf);
		TEST_ASSERT(boxes.size() >= 2);
		for (std::size_t k = 0; k < 2 && k < boxes.size(); ++k)
			TEST_ASSERT(sameSize(boxes[k], 1190.55, 841.89));	// Power and Control: A3 landscape

		const QStringList page1 = svgTexts(QString::fromUtf8(contentOf(dir.filePath("doc-1.svg"))));
		const QStringList page2 = svgTexts(QString::fromUtf8(contentOf(dir.filePath("doc-2.svg"))));
		TEST_ASSERT_M(page1.contains("Power") && page1.contains("/2.3") && page1.contains(QStringLiteral("Page 1 of %1").arg(total)), page1.join('|').toStdString());
		TEST_ASSERT_M(page2.contains("Control") && page2.contains(QStringLiteral("Page 2 of %1").arg(total)), page2.join('|').toStdString());
		for (const QString& row : kMirror)
			TEST_ASSERT_M(page2.contains(row), (row + " in " + page2.join('|')).toStdString());
	}

	// erc.run over the project: no compile error and no ERC finding at all (also no warning).
	TEST_FUNCTION(checkFindsNothing)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocSliceTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", fixturePath() } }).ok);
		const CommandResult check = session.run(QStringLiteral("erc.run"), { { "scope", "project" } });
		TEST_ASSERT(check.ok);
		QStringList lines;
		for (const Diagnostic& finding : check.diagnostics)
			if (finding.severity != Diagnostic::Severity::Info)
				lines.append(diagnosticLine(finding));
		TEST_ASSERT_M(lines.isEmpty(), lines.join(" | ").toStdString());
	}
};

TEST_INSTANTIATE(TST_docSlice);
