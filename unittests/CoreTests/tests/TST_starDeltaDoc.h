// @file TST_starDeltaDoc.h
// @brief The M4 example "star-delta documentation project" (T-121, :/examples/stardelta-doc.csim) with the protection
// of T-174: it loads and round-trips with three A3 sheets, a filled title block and the saved Scope lanes; once F1 and
// Q0 are switched on, S1 starts in star, the timer K1 changes over to delta and the star and delta contactors are never
// on together; S0 stops everything; the stimulus file passes; erc.run finds no warning or error; the contact mirrors
// list the contacts on all three sheets; the BOM groups the articles; the CLI exports the three sheets plus the BOM and
// wire list pages with the mirror texts. T-174: an overload of 1.5 x In in delta trips Q0 about 200 s later (class 10)
// and the CLI's timing diagram has the trip edge (M5 done-when); a control-circuit short trips F1.
// The example: root "Star-delta starter (documentation)", sheets Power (mains X1 on the potentials L1 L2 L3 N PE, motor
// protection switch Q0 (Ir 21.5 A), main contactor Q1, delta Q3, star Q2, motor M1 (11 kW, 21.5 A), 24 V supply G1
// through the MCB F1 (C 2 A) to the page references L+ and M-), Control (Q0 13-14, S0, S1 with the self-hold of Q1,
// the coils Q1, K1, Q2 and Q3 with their interlocks) and Lamps (P1 stopped through Q1's NC, P2 star through Q2, P3
// delta through Q3, P4 fault through Q0's NC). The protective devices start open (rest position), so F1 and Q0 are
// switched on first.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_docSlice.h"
#include "tests/TST_pageExport.h"
#include "tests/TST_timingDiagram.h"
#include <QFile>
#include <QTemporaryDir>
#include <cmath>

namespace StarDeltaDocTestHelpers
{
	using namespace CircuitSimulator;

	const QString kPath = QStringLiteral(":/examples/stardelta-doc.csim");
	const QString kStimuli = QStringLiteral(":/examples/stardelta-doc.stim.json");
	const QString kTripStimuli = QStringLiteral(":/examples/stardelta-doc-trip.stim.json");
	const QString kShortPath = QStringLiteral(CS_FIXTURES_DIR "/stardelta-short.csim");
	// The lanes of the trip run's timing diagram (T-174): the saved Scope lanes plus the analog M1.current.
	const QStringList kScopeLanes = { "S1.closed", "Q1.output", "Q2.output", "Q3.output", "K1.output", "M1.mode", "M1.current", "Q0.tripped" };
	// The lanes the example saves for the Scope panel: logic and bool signals only (T-231), so no M1.current.
	const QStringList kSavedLanes = { "S1.closed", "Q1.output", "Q2.output", "Q3.output", "K1.output", "M1.mode", "Q0.tripped" };

	inline bool flag(ProjectSession& session, const QString& signal)
	{
		return DocSliceTestHelpers::flag(session, signal);
	}

	inline QVariant value(ProjectSession& session, const QString& signal)
	{
		return session.run(QStringLiteral("query.signal"), { { "signal", signal } }).data;
	}

	inline bool press(ProjectSession& session, const QString& button, bool down)
	{
		return session.run(QStringLiteral("sim.input"), { { "target", button + QStringLiteral(".switchManual") }, { "kind", "set" }, { "value", down } }).ok;
	}

	// Switches on the MCB F1 and the motor protection switch Q0 (a click each; they start open): 20 ms.
	inline bool switchOnProtection(ProjectSession& session)
	{
		return press(session, "F1", true) && press(session, "Q0", true) && session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok
			&& press(session, "F1", false) && press(session, "Q0", false) && session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok
			&& flag(session, "F1.closed") && flag(session, "Q0.closed");
	}

	// The mirror rows under the coils (sheet.column and terminals; main contacts on Power, the auxiliary contacts on
	// Control and Lamps).
	const QStringList kMirrorQ1 = { "1.2 1-2", "1.2 3-4", "1.2 5-6", "2.3 13-14", "3.2 21-22" };
	const QStringList kMirrorQ2 = { "1.2 1-2", "1.2 3-4", "1.2 5-6", "3.3 23-24", "2.5 11-12" };
	const QStringList kMirrorQ3 = { "1.4 1-2", "1.4 3-4", "1.4 5-6", "3.4 23-24", "2.4 11-12" };
	const QStringList kMirrorK1 = { "2.5 27-28", "2.4 15-16" };
	const QStringList kMirrorQ0 = { "2.2 13-14", "3.5 21-22" };	// right of Q0 on Power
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
		ADD_TEST(TST_starDeltaDoc::overloadTripsQ0);
		ADD_TEST(TST_starDeltaDoc::shortTripsF1);
	}

private:
	// Format v2; three A3-landscape sheets Power, Control, Lamps with the aspects =SD1 +CAB1; the title-block fields
	// are filled; every device has an article with manufacturer and order number; reading and writing gives the same
	// bytes (except "writtenBy"); the saved Scope (T-174) has the seven lanes of kSavedLanes over the whole run.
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
		TEST_COMPARE(root->devices().size(), std::size_t(15));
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

		// The saved Scope lanes, in order, and the window "All".
		TEST_COMPARE(project.scope.traces.size(), std::size_t(kSavedLanes.size()));
		TEST_COMPARE(project.scope.window, 0.0);
		for (std::size_t k = 0; k < project.scope.traces.size() && int(k) < kSavedLanes.size(); ++k)
		{
			const ScopeTrace& trace = project.scope.traces[k];
			TEST_ASSERT(trace.kind == ScopeTrace::Kind::Signal && trace.path.empty());
			const SignalLookup expected = signalFromText(project, project.root, kSavedLanes[int(k)]);
			TEST_ASSERT_M(expected.ref.instance == trace.instance && expected.ref.name == trace.name, kSavedLanes[int(k)].toStdString());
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
		TEST_ASSERT(switchOnProtection(session));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.08 } }).ok);
		TEST_ASSERT(!flag(session, "Q1.output") && !flag(session, "Q2.output") && !flag(session, "Q3.output") && !flag(session, "M1.on"));
		TEST_ASSERT(flag(session, "P1.on") && !flag(session, "P2.on") && !flag(session, "P3.on"));

		TEST_ASSERT(press(session, "S1", true));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(press(session, "S1", false));

		double starAt = -1;
		double deltaAt = -1;
		double starCurrent = -1;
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
			if (step == 400)	// 2.2 s, in star
				starCurrent = value(session, "M1.current").toDouble();
		}
		TEST_COMPARE(both, 0);
		TEST_ASSERT_M(starAt > 0 && starAt < 0.3, std::to_string(starAt));
		TEST_ASSERT_M(deltaAt > 3.0 && deltaAt < 3.4, std::to_string(deltaAt));
		TEST_ASSERT(flag(session, "Q1.output") && flag(session, "K1.output") && flag(session, "Q3.output") && !flag(session, "Q2.output"));
		TEST_ASSERT(flag(session, "M1.on"));
		// The line current in star is a third of the one in delta (rated 21.5 A at load 1).
		const double deltaCurrent = value(session, "M1.current").toDouble();
		TEST_COMPARE_F(deltaCurrent, 21.5, 0.01);
		TEST_COMPARE_F(starCurrent, deltaCurrent / 3.0, 0.01);
		TEST_ASSERT(flag(session, "Q0.closed") && !flag(session, "Q0.tripped") && !flag(session, "P4.on"));
		const CommandResult mode = session.run(QStringLiteral("query.signal"), { { "signal", "M1.mode" } });
		TEST_ASSERT(mode.ok && mode.data.toString() == QLatin1String("delta"));
		TEST_ASSERT(!flag(session, "P1.on") && !flag(session, "P2.on") && flag(session, "P3.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// S0 in star and in delta: every contactor, the timer and the motor go off, P1 lights again; the motor does not
	// restart when S0 is released. Q0 and F1 stay closed.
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
			TEST_ASSERT(switchOnProtection(session));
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
			TEST_ASSERT(flag(session, "Q0.closed") && flag(session, "F1.closed") && !flag(session, "P4.on"));
			TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		}
	}

	// CircuitSimCli --project ... --stimuli ...: every expectation passes (the 32 of M4 and 10 of T-174 on F1, Q0, P4
	// and the motor current).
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
		TEST_COMPARE(output.count(QStringLiteral(": pass\n")), qsizetype(42));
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
	// K1 its two contacts on Control; the motor protection switch Q0 (Power) its NO 13-14 on Control and NC 21-22 on
	// Lamps. Every follower points back to its driver.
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
		const std::pair<const char*, const QStringList*> expected[] = { { "Q1", &kMirrorQ1 }, { "Q2", &kMirrorQ2 }, { "Q3", &kMirrorQ3 }, { "K1", &kMirrorK1 }, { "Q0", &kMirrorQ0 } };
		for (const auto& [tag, mirror] : expected)
		{
			const DeviceCrossReference* device = references->device(DocSliceTestHelpers::deviceTagged(root, QString::fromLatin1(tag)));
			TEST_ASSERT_M(device, tag);
			if (!device)
				continue;
			TEST_COMPARE(device->drivers.size(), std::size_t(1));
			TEST_ASSERT_M(device->driverLocation().startsWith(QLatin1String(qstrcmp(tag, "Q0") == 0 ? "1." : "2.")), device->driverLocation().toStdString());
			TEST_ASSERT_M(device->mirror() == *mirror, (QString::fromLatin1(tag) + QStringLiteral(": ") + device->mirror().join('|')).toStdString());
		}
		// L+ and M- pair across the three sheets: each has the two of the other sheets as partners.
		TEST_COMPARE(references->pageReferences.size(), std::size_t(6));
		for (const PageReferenceCrossReference& reference : references->pageReferences)
			TEST_COMPARE(reference.partners.size(), std::size_t(2));
	}

	// The BOM (grouped by article): Q1 and Q3 share one article (quantity 2), every row has manufacturer and order
	// number; 14 rows for the 15 devices (T-174: Q0, F1 and P4 have their own articles).
	TEST_FUNCTION(bomGroupsArticles)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StarDeltaDocTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(kPath, project, error));
		const std::vector<BomEntry> bom = billOfMaterials(project, BomGrouping::Article);
		TEST_COMPARE(bom.size(), std::size_t(14));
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
		TEST_COMPARE(devices, 15);
		TEST_ASSERT(grouped);
		QStringList orders;
		for (const BomEntry& entry : bom)
			orders.append(entry.orderNumber);
		TEST_ASSERT_M(orders.contains("3RV2021-4CA10") && orders.contains("5SY6102-7") && orders.contains("XB4BVB4"), orders.join('|').toStdString());
	}

	// CircuitSimCli --export-pdf/--export-svg: the three sheets (A3 landscape) come first, then the BOM and the wire
	// list pages (on by default, T-112); the page count is the CLI's "export pdf <n> pages". The Control page carries
	// the mirrors of Q1, K1, Q2, Q3; Power the coil references "/2.x" at the main contacts and the mirror of Q0.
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
		for (const QString& row : kMirrorQ0)
			TEST_ASSERT_M(texts[0].count(row) >= 1, (row + " in " + texts[0].join('|')).toStdString());
		TEST_ASSERT_M(texts[2].contains("/2.2") && texts[2].contains("/2.4") && texts[2].contains("/2.5"), texts[2].join('|').toStdString());

		const QStringList bomPage = svgTexts(QString::fromUtf8(contentOf(dir.filePath(QStringLiteral("doc-4.svg")))));
		TEST_ASSERT_M(bomPage.contains("BOM") && bomPage.contains("3RT2026-1BB40"), bomPage.join('|').toStdString());
		const QStringList lastPage = svgTexts(QString::fromUtf8(contentOf(dir.filePath(QStringLiteral("doc-%1.svg").arg(total)))));
		TEST_ASSERT_M(lastPage.contains("Wire list"), lastPage.join('|').toStdString());
	}

	// M5 done-when (T-174): in delta the load rises to 1.5 x (32.25 A at Ir 21.5 A); Q0 (class 10, tau 240 s) trips
	// thermally after tau * ln((2.25 - theta0) / (2.25 - 1.13^2)) (theta0 the heat at the raise), about 201 s; Q1, Q3
	// and K1 drop, the motor stops, P4 lights. CircuitSimCli with the trip stimuli passes its 19 expectations and its
	// timing diagram of the eight Scope lanes has the trip edge in the Q0.tripped lane (+-1 px).
	TEST_FUNCTION(overloadTripsQ0)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StarDeltaDocTestHelpers;
		using namespace TimingDiagramTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		const auto run = [&](const char* name, const QVariantMap& args = {}) { return registry.run(QString::fromLatin1(name), context, args).ok; };
		const auto read = [&](const char* signal) { return registry.run(QStringLiteral("query.signal"), context, { { "signal", signal } }).data; };
		TEST_ASSERT(run("file.open", { { "path", kPath } }) && run("sim.start"));
		for (const char* target : { "F1.switchManual", "Q0.switchManual" })
		{
			TEST_ASSERT(run("sim.input", { { "target", target }, { "value", true }, { "time", 0.0 } }));
			TEST_ASSERT(run("sim.input", { { "target", target }, { "value", false }, { "time", 0.01 } }));
		}
		TEST_ASSERT(run("sim.input", { { "target", "S1.switchManual" }, { "value", true }, { "time", 0.1 } }));
		TEST_ASSERT(run("sim.input", { { "target", "S1.switchManual" }, { "value", false }, { "time", 0.2 } }));
		TEST_ASSERT(run("sim.advance", { { "to", 4.0 } }));
		TEST_COMPARE(read("M1.mode").toString(), QString("delta"));
		const double theta0 = read("Q0.thermal").toDouble() * 1.13 * 1.13;
		TEST_ASSERT_M(theta0 > 0 && theta0 < 0.05, std::to_string(theta0));
		TEST_ASSERT(run("sim.setParameter", { { "target", "M1" }, { "key", "load" }, { "value", 1.5 } }));
		TEST_ASSERT(run("sim.advance", { { "seconds", 0.1 } }));
		TEST_COMPARE_F(read("M1.current").toDouble(), 32.25, 0.01);
		TEST_ASSERT(run("sim.advance", { { "to", 215.0 } }) && context.runner);
		if (!context.runner)
			return;
		TEST_ASSERT(read("Q0.tripped").toBool() && !read("Q0.closed").toBool() && read("Q0.cause").toString() == QLatin1String("thermal"));
		for (const char* signal : { "Q1.output", "Q3.output", "K1.output", "M1.on" })
			TEST_ASSERT_M(!read(signal).toBool(), signal);
		TEST_ASSERT(read("P4.on").toBool() && read("F1.closed").toBool());

		const std::shared_ptr<const Frame> frame = context.runner->frame();
		std::vector<TimingLane> lanes;
		for (const QString& name : kScopeLanes)
			lanes.push_back(timingLane(*frame, signalFromText(context.project, context.project.root, name).ref, name));
		const double tripAt = changeTo(lanes.back().trace, LiteralValue(true), 4.0);
		const double theory = 4.0 + 240.0 * std::log((2.25 - theta0) / (2.25 - 1.13 * 1.13));
		TEST_ASSERT_M(std::abs(tripAt - theory) < 1.0, std::to_string(tripAt) + " vs " + std::to_string(theory));
		TEST_ASSERT_M(tripAt - 4.0 > 195.0 && tripAt - 4.0 < 206.0, std::to_string(tripAt));
		registry.run(QStringLiteral("sim.stop"), context);

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		CliOptions options;
		options.project = kPath;
		options.stimuli = kTripStimuli;
		options.watch = kScopeLanes;
		options.exportTiming = dir.filePath(QStringLiteral("sd.svg"));
		int exitCode = -1;
		const QString output = CommandTestHelpers::cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.endsWith("result pass\n"), output.toStdString());
		TEST_COMPARE(output.count(QStringLiteral(": pass\n")), qsizetype(19));
		TEST_ASSERT_M(output.contains(QStringLiteral("timing 8 lanes ")), output.toStdString());
		QFile written(options.exportTiming);
		TEST_ASSERT(written.open(QIODevice::ReadOnly));
		const QByteArray svg = written.readAll();
		TEST_ASSERT(svg.contains("Q0.tripped") && svg.contains("delta"));

		const TraceRenderer renderer(lanes, Theme::Kind::Print);
		TimingView view;
		view.from = 0.0;
		view.to = 215.0;
		view.end = 215.0;
		const TraceRenderer::Layout layout = renderer.layout(QSizeF(TraceRenderer::kExportWidth, renderer.preferredHeight()), view);
		TEST_ASSERT(layout.lanes.size() == lanes.size());
		if (layout.lanes.size() != lanes.size())
			return;
		const std::vector<QPointF> points = polylinePoints(svg);
		TEST_ASSERT_M(hasPointAt(points, layout.lanes.back(), layout.xOf(tripAt)), std::to_string(layout.xOf(tripAt)));
		TEST_ASSERT(!hasPointAt(points, layout.lanes.back(), layout.xOf(123.4)));	// off the axis ticks
	}

	// The fixture stardelta-short.csim: the test switch S9 shorts L+ to M- in the control circuit; F1 (C 2 A) trips
	// magnetically at once and the control circuit and its lamps go dark; Q0 stays closed.
	TEST_FUNCTION(shortTripsF1)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace StarDeltaDocTestHelpers;

		ProjectSession session;
		const CommandResult opened = session.run(QStringLiteral("file.open"), { { "path", kShortPath } });
		TEST_ASSERT_M(opened.ok, opened.diagnostics.empty() ? std::string() : diagnosticLine(opened.diagnostics.front()).toStdString());
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(switchOnProtection(session));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.3 } }).ok);
		TEST_ASSERT(flag(session, "F1.closed") && flag(session, "P1.on"));
		TEST_ASSERT(press(session, "S9", true));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(flag(session, "F1.tripped") && !flag(session, "F1.closed"));
		TEST_COMPARE(value(session, "F1.cause").toString(), QString("magnetic"));
		TEST_ASSERT(!flag(session, "P1.on"));
		TEST_ASSERT(flag(session, "Q0.closed") && !flag(session, "Q0.tripped"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_starDeltaDoc);
