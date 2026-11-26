// @file TST_restExport.h
// @brief Documents show the rest position (T-191, D-061 G4): PDF, SVG and PNG export of the documentation slice
// (unittests/fixtures/docSlice.csim) while a threaded simulation runs with S1 held (Q1 energised, its contacts
// closed), and again paused, equal the export with the simulation stopped (the PDF's page count, MediaBoxes and
// streams, the SVG bytes, the PNG pixels); the export neither pauses the run nor moves its time. The same sheets drawn
// with the live frame (copy as image, renderSheetImage) differ, so the comparison would see live state.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_docSlice.h"
#include "tests/TST_pageExport.h"
#include <QDir>
#include <QImage>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <algorithm>

namespace RestExportTestHelpers
{
	using namespace CircuitSimulator;

	// The streams of a PDF (page contents, fonts) in file order, without the XMP metadata, which holds the creation
	// time and a new document id on every export.
	inline QStringList pdfStreams(const QByteArray& pdf)
	{
		static const QRegularExpression stream(QStringLiteral("(?<!end)stream\\r?\\n(.*?)endstream"), QRegularExpression::DotMatchesEverythingOption);
		QStringList streams;
		for (QRegularExpressionMatchIterator it = stream.globalMatch(QString::fromLatin1(pdf)); it.hasNext();)
		{
			const QString content = it.next().captured(1);
			if (!content.contains(QLatin1String("xmpmeta")))
				streams.append(content);
		}
		return streams;
	}

	// The whole document (scope all, with the report pages) as PDF, SVG and PNG (50 dpi) through the export commands.
	struct Exports
	{
		bool ok = false;
		QByteArray pdf;
		QList<QByteArray> svg;
		QList<QImage> png;
	};

	inline Exports exportAll(ProjectSession& session, const QString& folder, const QString& name)
	{
		Exports exports;
		const QString base = QDir(folder).filePath(name);
		const CommandResult pdf = session.run(QStringLiteral("file.exportPdf"), { { "file", base + ".pdf" } });
		const CommandResult svg = session.run(QStringLiteral("file.exportSvg"), { { "file", base + ".svg" }, { "scope", "all" } });
		const CommandResult png = session.run(QStringLiteral("file.exportPng"), { { "file", base + ".png" }, { "scope", "all" }, { "dpi", 50 } });
		exports.ok = pdf.ok && svg.ok && png.ok;
		exports.pdf = PageExportTestHelpers::contentOf(base + ".pdf");
		for (const QString& file : svg.data.toMap().value(QStringLiteral("files")).toStringList())
			exports.svg.append(PageExportTestHelpers::contentOf(file));
		for (const QString& file : png.data.toMap().value(QStringLiteral("files")).toStringList())
			exports.png.append(QImage(file));
		return exports;
	}
}

class TST_restExport : public UnitTest::Test
{
	TEST_CLASS(TST_restExport)
public:
	TST_restExport()
		: Test("TST_restExport")
	{
		ADD_TEST(TST_restExport::exportsShowRestPosition);
	}

private:
	void compareExports(TestResults& results, const RestExportTestHelpers::Exports& expected, const RestExportTestHelpers::Exports& actual,
						const std::string& state)
	{
		using namespace PageExportTestHelpers;
		using namespace RestExportTestHelpers;
		TEST_ASSERT_M(actual.ok, state);
		TEST_ASSERT_M(pdfPageCount(actual.pdf) == pdfPageCount(expected.pdf), state);
		TEST_ASSERT_M(pdfMediaBoxes(actual.pdf) == pdfMediaBoxes(expected.pdf), state);
		const QStringList streams = pdfStreams(actual.pdf);
		TEST_ASSERT_M(!streams.isEmpty() && streams == pdfStreams(expected.pdf), state + ": PDF streams");
		TEST_ASSERT_M(actual.svg.size() == expected.svg.size(), state);
		for (qsizetype k = 0; k < std::min(actual.svg.size(), expected.svg.size()); ++k)
			TEST_ASSERT_M(actual.svg[k] == expected.svg[k], state + ": SVG page " + std::to_string(k + 1));
		TEST_ASSERT_M(actual.png.size() == expected.png.size(), state);
		for (qsizetype k = 0; k < std::min(actual.png.size(), expected.png.size()); ++k)
			TEST_ASSERT_M(!actual.png[k].isNull() && actual.png[k] == expected.png[k], state + ": PNG page " + std::to_string(k + 1));
	}

	TEST_FUNCTION(exportsShowRestPosition)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocSliceTestHelpers;
		using namespace PageExportTestHelpers;
		using namespace RestExportTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", fixturePath() } }).ok);
		const Exports stopped = exportAll(session, dir.path(), QStringLiteral("stopped"));
		TEST_ASSERT(stopped.ok);
		TEST_ASSERT(pdfPageCount(stopped.pdf) >= 4);	// Power, Control, BOM, wire list
		TEST_COMPARE(stopped.svg.size(), qsizetype(pdfPageCount(stopped.pdf)));
		TEST_COMPARE(stopped.png.size(), stopped.svg.size());

		// Running (threaded, real time) with S1 held: Q1 pulls in and its main contacts close.
		TEST_ASSERT(session.run(QStringLiteral("sim.start"), { { "threaded", true }, { "speed", 1.0 } }).ok);
		const SimulationRunner* runner = session.context().runner.get();
		TEST_ASSERT(runner != nullptr);
		if (!runner)
			return;
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "kind", "set" }, { "value", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(flag(session, "Q1.output") && flag(session, "Q1.1.closed"));
		TEST_ASSERT(runner->running());
		const Exports running = exportAll(session, dir.path(), QStringLiteral("running"));
		TEST_ASSERT(runner->running());	// the export does not pause the run
		TEST_ASSERT(flag(session, "Q1.1.closed"));
		compareExports(results, stopped, running, "running");

		// The live frame drawn gives other pictures (copy as image), so the comparisons see live state.
		const Project& project = session.context().project;
		const std::shared_ptr<const Frame> frame = runner->frame();
		int differing = 0;
		for (const DocumentPage& page : documentPages(project))
			if (page.sheet != 0)
			{
				const Definition& block = *project.definition(page.block);
				if (renderSheetImage(project, block, page.sheet, page.area, 4, true, frame.get()) != renderSheetImage(project, block, page.sheet, page.area, 4, true))
					++differing;
			}
		TEST_COMPARE(differing, 2);

		// Paused: the same, and the export does not move the time.
		TEST_ASSERT(session.run(QStringLiteral("sim.pause")).ok);
		TEST_ASSERT(!runner->running());
		const double time = runner->frame()->time;
		const Exports paused = exportAll(session, dir.path(), QStringLiteral("paused"));
		TEST_COMPARE(runner->frame()->time, time);
		TEST_ASSERT(!runner->running());
		TEST_ASSERT(flag(session, "Q1.1.closed"));
		compareExports(results, stopped, paused, "paused");

		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		compareExports(results, stopped, exportAll(session, dir.path(), QStringLiteral("again")), "stopped again");
	}
};

TEST_INSTANTIATE(TST_restExport);
