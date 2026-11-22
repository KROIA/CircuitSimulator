// @file TST_starDeltaDoc.h
// @brief The M4 example "star-delta documentation project" (T-121, :/examples/stardelta-doc.csim): it loads and
// round-trips with three A3 sheets and a filled title block; S1 starts in star, the timer K1 changes over to delta
// and the star and delta contactors are never on together; S0 stops everything; the stimulus file passes; erc.run
// finds no warning or error; the contact mirrors list the contacts on all three sheets; the BOM groups the articles;
// the CLI exports the three sheets plus the BOM and wire list pages with the mirror texts.
// The example: root "Star-delta starter (documentation)", sheets Power (mains X1 on the potentials L1 L2 L3 N PE,
// main contactor Q1, delta Q3, star Q2, motor M1, 24 V supply G1 to the page references L+ and M-), Control (S0, S1
// with the self-hold of Q1, the coils Q1, K1, Q2 and Q3 with their interlocks) and Lamps (P1 stopped through Q1's
// NC, P2 star through Q2, P3 delta through Q3).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_docSlice.h"
#include "tests/TST_pageExport.h"
#include <QFile>
#include <QTemporaryDir>

namespace StarDeltaDocTestHelpers
{
	using namespace CircuitSimulator;

	const QString kPath = QStringLiteral(":/examples/stardelta-doc.csim");
	const QString kStimuli = QStringLiteral(":/examples/stardelta-doc.stim.json");

	inline bool flag(ProjectSession& session, const QString& signal)
	{
		return DocSliceTestHelpers::flag(session, signal);
	}

	inline bool press(ProjectSession& session, const QString& button, bool down)
	{
		return session.run(QStringLiteral("sim.input"), { { "target", button + QStringLiteral(".switchManual") }, { "kind", "set" }, { "value", down } }).ok;
	}

	// The mirror rows under the coils (sheet.column and terminals; main contacts on Power, the auxiliary contacts on
	// Control and Lamps).
	const QStringList kMirrorQ1 = { "1.2 1-2", "1.2 3-4", "1.2 5-6", "2.3 13-14", "3.2 21-22" };
	const QStringList kMirrorQ2 = { "1.2 1-2", "1.2 3-4", "1.2 5-6", "3.3 23-24", "2.5 11-12" };
	const QStringList kMirrorQ3 = { "1.4 1-2", "1.4 3-4", "1.4 5-6", "3.4 23-24", "2.4 11-12" };
	const QStringList kMirrorK1 = { "2.5 27-28", "2.4 15-16" };
}

class TST_starDeltaDoc : public UnitTest::Test
{
	TEST_CLASS(TST_starDeltaDoc)
public:
	TST_starDeltaDoc()
		: Test("TST_starDeltaDoc")
	{
		ADD_TEST(TST_starDeltaDoc::loadsAndRoundTrips);
		ADD_TEST(TST_starDeltaDoc::starThenDeltaNeverBoth);
		ADD_TEST(TST_starDeltaDoc::stopSwitchesEverythingOff);
		ADD_TEST(TST_starDeltaDoc::stimuliPass);
		ADD_TEST(TST_starDeltaDoc::checkFindsNoWarning);
		ADD_TEST(TST_starDeltaDoc::contactMirrors);
		ADD_TEST(TST_starDeltaDoc::bomGroupsArticles);
		ADD_TEST(TST_starDeltaDoc::cliExportsSheetsAndReports);
	}

private:
	// Format v2; three A3-landscape sheets Power, Control, Lamps with the aspects =SD1 +CAB1; the title-block fields
	// are filled; every device has an article with manufacturer and order number; reading and writing gives the same
	// bytes (except "writtenBy").
	TEST_FUNCTION(loadsAndRoundTrips)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StarDeltaDocTestHelpers;

		QFile file(kPath);
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		const QByteArray bytes = file.readAll();
		TEST_ASSERT(bytes.contains("\"formatVersion\": 2"));
		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(bytes, project, error), (error.code + QLatin1Char(' ') + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(DocSliceTestHelpers::withoutWriter(writeProject(project)) == DocSliceTestHelpers::withoutWriter(bytes));

		const ProjectProperties& properties = project.properties;
		for (const QString* text : { &properties.title, &properties.author, &properties.company, &properties.customer, &properties.drawingNumber,
									 &properties.documentRevision, &properties.plant, &properties.location, &properties.checkedBy })
			TEST_ASSERT(!text->isEmpty());
		TEST_ASSERT(properties.modified.isValid());

		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root && root->sheets().size() == 3);
		if (!root || root->sheets().size() != 3)
			return;
		const QStringList names = { "Power", "Control", "Lamps" };
		for (std::size_t k = 0; k < 3; ++k)
		{
			const Sheet& sheet = root->sheets()[k];
			TEST_COMPARE(sheet.name, names[int(k)]);
			TEST_COMPARE(sheet.format, QString("A3-landscape"));
			TEST_COMPARE(sheet.function, QString("SD1"));
			TEST_COMPARE(sheet.location, QString("CAB1"));
		}
		TEST_COMPARE(root->devices().size(), std::size_t(12));
		for (const Device& device : root->devices())
		{
			TEST_ASSERT_M(!device.article.manufacturer.isEmpty() && !device.article.orderNumber.isEmpty() && !device.article.description.isEmpty(),
						  device.tag.toStdString());
		}
		for (const auto& entry : project.definitions())
			for (const Sheet& sheet : entry.second.sheets())
				for (const Instance& instance : sheet.instances())
					TEST_ASSERT(project.definition(instance.definition) != nullptr);

		// The potentials on Power, the page references L+ and M- on every sheet.
		QStringList potentials;
		for (const Label& label : root->sheets()[0].labels())
			if (label.kind == Label::Kind::Potential)
				potentials.append(label.name);
		for (const char* name : { "L1", "L2", "L3", "N", "PE" })
			TEST_ASSERT_M(potentials.contains(name), potentials.join(' ').toStdString());
		for (const Sheet& sheet : root->sheets())
		{
			QStringList references;
			for (const Label& label : sheet.labels())
				if (label.kind == Label::Kind::PageReference)
					references.append(label.name);
			references.sort();
			TEST_COMPARE(references, QStringList({ "L+", "M-" }));
		}
	}

	// S1 starts: Q1 and the star contactor Q2 pull in and the motor runs in star; after the timer K1 (3 s) Q2 drops
	// and the delta contactor Q3 pulls in. Stepped at 5 ms from start to 5 s, Q2 and Q3 (coil outputs and main
	// contacts) are never on together, and star comes before delta.
	TEST_FUNCTION(starThenDeltaNeverBoth)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StarDeltaDocTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kPath } }).ok);
		const CommandResult start = session.run(QStringLiteral("sim.start"));
		TEST_ASSERT_M(start.ok, start.diagnostics.empty() ? std::string() : diagnosticLine(start.diagnostics.front()).toStdString());
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(!flag(session, "Q1.output") && !flag(session, "Q2.output") && !flag(session, "Q3.output") && !flag(session, "M1.on"));
		TEST_ASSERT(flag(session, "P1.on") && !flag(session, "P2.on") && !flag(session, "P3.on"));

		TEST_ASSERT(press(session, "S1", true));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(press(session, "S1", false));

		double starAt = -1;
		double deltaAt = -1;
		int both = 0;
		for (int step = 0; step < 1000; ++step)
		{
			TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.005 } }).ok);
			const double now = 0.2 + 0.005 * (step + 1);
			const bool star = flag(session, "Q2.output") || flag(session, "Q2.1.closed");
			const bool delta = flag(session, "Q3.output") || flag(session, "Q3.1.closed");
			if (star && delta)
				++both;
			if (star && starAt < 0)
				starAt = now;
			if (delta && deltaAt < 0)
				deltaAt = now;
		}
		TEST_COMPARE(both, 0);
		TEST_ASSERT_M(starAt > 0 && starAt < 0.3, std::to_string(starAt));
		TEST_ASSERT_M(deltaAt > 3.0 && deltaAt < 3.4, std::to_string(deltaAt));
		TEST_ASSERT(flag(session, "Q1.output") && flag(session, "K1.output") && flag(session, "Q3.output") && !flag(session, "Q2.output"));
		TEST_ASSERT(flag(session, "M1.on"));
		const CommandResult mode = session.run(QStringLiteral("query.signal"), { { "signal", "M1.mode" } });
		TEST_ASSERT(mode.ok && mode.data.toString() == QLatin1String("delta"));
		TEST_ASSERT(!flag(session, "P1.on") && !flag(session, "P2.on") && flag(session, "P3.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// S0 in star and in delta: every contactor, the timer and the motor go off, P1 lights again; the motor does not
	// restart when S0 is released.
	TEST_FUNCTION(stopSwitchesEverythingOff)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StarDeltaDocTestHelpers;

		for (const double runFor : { 1.0, 4.0 })
		{
			ProjectSession session;
			TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kPath } }).ok);
			TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
			TEST_ASSERT(press(session, "S1", true));
			TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
			TEST_ASSERT(press(session, "S1", false));
			TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", runFor } }).ok);
			TEST_ASSERT(flag(session, "M1.on"));
			TEST_ASSERT(flag(session, runFor < 3 ? "Q2.output" : "Q3.output"));

			TEST_ASSERT(press(session, "S0", true));
			TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
			TEST_ASSERT(press(session, "S0", false));
			TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.5 } }).ok);
			for (const char* signal : { "Q1.output", "Q2.output", "Q3.output", "K1.output", "M1.on", "P2.on", "P3.on" })
				TEST_ASSERT_M(!flag(session, signal), signal);
			TEST_ASSERT(flag(session, "P1.on"));
			TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		}
	}

	// CircuitSimCli --project ... --stimuli ...: every expectation passes.
	TEST_FUNCTION(stimuliPass)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace StarDeltaDocTestHelpers;

		CliOptions options;
		options.project = kPath;
		options.stimuli = kStimuli;
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.endsWith("result pass\n"), output.toStdString());
		TEST_COMPARE(output.count(QStringLiteral(": pass\n")), qsizetype(32));
		TEST_ASSERT_M(!output.contains(QStringLiteral(": fail")), output.toStdString());
	}

	// erc.run over the project: no compile error and no ERC warning or error; also no info.
	TEST_FUNCTION(checkFindsNoWarning)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StarDeltaDocTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kPath } }).ok);
		const CommandResult check = session.run(QStringLiteral("erc.run"), { { "scope", "project" } });
		TEST_ASSERT(check.ok);
		QStringList lines;
		for (const Diagnostic& finding : check.diagnostics)
			lines.append(diagnosticLine(finding));
		TEST_ASSERT_M(lines.isEmpty(), lines.join(" | ").toStdString());

		CliOptions options;
		options.project = kPath;
		int exitCode = -1;
		const QString output = CommandTestHelpers::cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.endsWith("result pass\n") && !output.contains(QStringLiteral("erc.")), output.toStdString());
	}

	// The coils Q1, Q2, Q3 (Control) list their main contacts on Power and the auxiliary contacts on Control and Lamps;
	// K1 its two contacts on Control. Every follower points back to its coil on Control.
	TEST_FUNCTION(contactMirrors)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StarDeltaDocTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(kPath, project, error));
		const Definition& root = *project.definition(project.root);
		const std::shared_ptr<const CrossReferences> references = crossReferences(project, project.root);
		const std::pair<const char*, const QStringList*> expected[] = { { "Q1", &kMirrorQ1 }, { "Q2", &kMirrorQ2 }, { "Q3", &kMirrorQ3 }, { "K1", &kMirrorK1 } };
		for (const auto& [tag, mirror] : expected)
		{
			const DeviceCrossReference* device = references->device(DocSliceTestHelpers::deviceTagged(root, QString::fromLatin1(tag)));
			TEST_ASSERT_M(device, tag);
			if (!device)
				continue;
			TEST_COMPARE(device->drivers.size(), std::size_t(1));
			TEST_ASSERT_M(device->driverLocation().startsWith(QStringLiteral("2.")), device->driverLocation().toStdString());
			TEST_ASSERT_M(device->mirror() == *mirror, (QString::fromLatin1(tag) + QStringLiteral(": ") + device->mirror().join('|')).toStdString());
		}
		// L+ and M- pair across the three sheets: each has the two of the other sheets as partners.
		TEST_COMPARE(references->pageReferences.size(), std::size_t(6));
		for (const PageReferenceCrossReference& reference : references->pageReferences)
			TEST_COMPARE(reference.partners.size(), std::size_t(2));
	}

	// The BOM (grouped by article): Q1 and Q3 share one article (quantity 2), every row has manufacturer and order
	// number; 11 rows for the 12 devices.
	TEST_FUNCTION(bomGroupsArticles)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StarDeltaDocTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(kPath, project, error));
		const std::vector<BomEntry> bom = billOfMaterials(project, BomGrouping::Article);
		TEST_COMPARE(bom.size(), std::size_t(11));
		int devices = 0;
		bool grouped = false;
		for (const BomEntry& entry : bom)
		{
			devices += entry.quantity;
			TEST_ASSERT(!entry.manufacturer.isEmpty() && !entry.orderNumber.isEmpty());
			if (entry.orderNumber == QLatin1String("3RT2026-1BB40"))
			{
				grouped = true;
				TEST_COMPARE(entry.quantity, 2);
				TEST_COMPARE(entry.tags.size(), qsizetype(2));
			}
		}
		TEST_COMPARE(devices, 12);
		TEST_ASSERT(grouped);
	}

	// CircuitSimCli --export-pdf/--export-svg: the three sheets (A3 landscape) come first, then the BOM and the wire
	// list pages (on by default, T-112); the page count is the CLI's "export pdf <n> pages". The Control page carries
	// the mirrors of Q1, K1, Q2, Q3; Power the coil references "/2.x" at the main contacts.
	TEST_FUNCTION(cliExportsSheetsAndReports)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace DocSliceTestHelpers;
		using namespace PageExportTestHelpers;
		using namespace StarDeltaDocTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(kPath, project, error));
		const std::vector<DocumentPage> pages = documentPages(project, QString(), true);
		TEST_COMPARE(schematicPages(pages), 3);
		const int reports = int(pages.size()) - 3;
		TEST_ASSERT_M(reports >= 2, std::to_string(reports));

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		CliOptions options;
		options.project = kPath;
		options.exportPdf = dir.filePath("doc.pdf");
		options.exportSvg = dir.filePath("doc.svg");
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.endsWith("result pass\n"), output.toStdString());
		TEST_ASSERT_M(output.contains(QStringLiteral("export pdf %1 pages ").arg(pages.size())), output.toStdString());
		const QByteArray pdf = contentOf(options.exportPdf);
		TEST_ASSERT(pdf.startsWith("%PDF-"));
		TEST_COMPARE(pdfPageCount(pdf), int(pages.size()));
		const std::vector<QSizeF> boxes = pdfMediaBoxes(pdf);
		TEST_COMPARE(boxes.size(), pages.size());
		for (const QSizeF& box : boxes)
			TEST_ASSERT(sameSize(box, 1190.55, 841.89));	// sheets and reports: A3 landscape

		const int total = int(pages.size());
		QStringList texts[3];
		for (int k = 0; k < 3; ++k)
			texts[k] = svgTexts(QString::fromUtf8(contentOf(dir.filePath(QStringLiteral("doc-%1.svg").arg(k + 1)))));
		const QStringList sheetNames = { "Power", "Control", "Lamps" };
		for (int k = 0; k < 3; ++k)
		{
			TEST_ASSERT_M(texts[k].contains(sheetNames[k]) && texts[k].count(QStringLiteral("Page %1 of %2").arg(k + 1).arg(total)) == 2,
						  texts[k].join('|').toStdString());
			TEST_ASSERT_M(texts[k].contains(QStringLiteral("SD-0011-E")) && texts[k].contains(QStringLiteral("Star-delta starter 11 kW")), texts[k].join('|').toStdString());
		}
		for (const QStringList* mirror : { &kMirrorQ1, &kMirrorQ2, &kMirrorQ3, &kMirrorK1 })
			for (const QString& row : *mirror)
				TEST_ASSERT_M(texts[1].count(row) >= 1, (row + " in " + texts[1].join('|')).toStdString());
		TEST_ASSERT_M(texts[0].contains("/2.2") && texts[0].contains("/2.4") && texts[0].contains("/2.5"), texts[0].join('|').toStdString());
		TEST_ASSERT_M(texts[2].contains("/2.2") && texts[2].contains("/2.4") && texts[2].contains("/2.5"), texts[2].join('|').toStdString());

		const QStringList bomPage = svgTexts(QString::fromUtf8(contentOf(dir.filePath(QStringLiteral("doc-4.svg")))));
		TEST_ASSERT_M(bomPage.contains("BOM") && bomPage.contains("3RT2026-1BB40"), bomPage.join('|').toStdString());
		const QStringList lastPage = svgTexts(QString::fromUtf8(contentOf(dir.filePath(QStringLiteral("doc-%1.svg").arg(total)))));
		TEST_ASSERT_M(lastPage.contains("Wire list"), lastPage.join('|').toStdString());
	}
};

TEST_INSTANTIATE(TST_starDeltaDoc);
