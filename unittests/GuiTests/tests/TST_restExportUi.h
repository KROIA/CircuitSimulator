// @file TST_restExportUi.h
// @brief Print at rest, Copy as Image live (T-191, D-061 G4) on the latch: printed through the test hook to a
// PDF-format QPrinter while K1 holds itself in a simulation, the document equals the one printed in edit mode (page
// count and streams) and the simulation keeps its time; Copy as Image while simulating shows the live state (another
// image than at rest, the same as the sheet drawn with the latest frame), and at rest again after the stop. No real
// print dialog, no printer, no sleeps, no synthetic input.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QFile>
#include <QImage>
#include <QPrinter>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace RestExportUiTestHelpers
{
	// The content of a file; empty when it cannot be read.
	inline QByteArray contentOf(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	// The page objects of a PDF.
	inline int pdfPageCount(const QByteArray& pdf)
	{
		return int(QString::fromLatin1(pdf).count(QRegularExpression(QStringLiteral("/Type\\s*/Page(?![a-zA-Z])"))));
	}

	// The streams of a PDF (page contents, fonts) in file order, without the XMP metadata (creation time, document id).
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
}

class TST_restExportUi : public UnitTest::Test
{
	TEST_CLASS(TST_restExportUi)
public:
	TST_restExportUi()
		: Test("TST_restExportUi")
	{
		ADD_TEST(TST_restExportUi::printAtRestCopyLive);
	}

private:
	TEST_FUNCTION(printAtRestCopyLive)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace RestExportUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		window.session().setThreaded(false);
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		ActionHub& hub = window.actionHub();
		PrintTools* tools = window.findChild<PrintTools*>(QStringLiteral("printTools"));
		TEST_ASSERT(tools != nullptr);
		if (!tools)
			return;
		QString output;
		tools->setPrintPrompt([&output](QPrinter& printer, int, int) {
			printer.setOutputFormat(QPrinter::PdfFormat);
			printer.setOutputFileName(output);
			printer.setPrintRange(QPrinter::AllPages);
			return true;
		});
		const auto print = [&hub, &output, &dir](const QString& name) {
			output = dir.filePath(name);
			return hub.run(QStringLiteral("file.print")).ok ? contentOf(output) : QByteArray();
		};
		const auto copy = [&hub]() { return qvariant_cast<QImage>(hub.run(QStringLiteral("edit.copyImage")).data); };

		const QByteArray printedAtRest = print(QStringLiteral("rest.pdf"));
		TEST_ASSERT(pdfPageCount(printedAtRest) >= 1);
		const QImage copiedAtRest = copy();
		TEST_ASSERT(!copiedAtRest.isNull());

		// S2 pressed and released: K1 pulls in and holds itself.
		ProjectSession& session = window.session();
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S2.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S2.switchManual" }, { "value", false } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("query.signal"), { { "signal", "K1.output" } }).data == QVariant(true));
		const SimulationRunner* runner = session.context().runner.get();
		TEST_ASSERT(runner != nullptr);
		if (!runner)
			return;
		const double time = runner->frame()->time;

		// Print: the rest position, and the simulation goes on untouched.
		const QByteArray printedLive = print(QStringLiteral("simulating.pdf"));
		TEST_COMPARE(pdfPageCount(printedLive), pdfPageCount(printedAtRest));
		const QStringList streams = pdfStreams(printedLive);
		TEST_ASSERT(!streams.isEmpty() && streams == pdfStreams(printedAtRest));
		TEST_ASSERT(session.context().runner.get() == runner);
		TEST_COMPARE(runner->frame()->time, time);
		TEST_ASSERT(session.run(QStringLiteral("query.signal"), { { "signal", "K1.output" } }).data == QVariant(true));

		// Copy as Image: the live state (K1's contacts closed, energised colours), as the sheet drawn with the frame.
		const QImage copiedLive = copy();
		TEST_ASSERT(!copiedLive.isNull() && copiedLive.size() == copiedAtRest.size());
		TEST_ASSERT(copiedLive != copiedAtRest);
		const CommandContext& context = session.context();
		const Definition& block = *context.project.definition(context.block);
		QRectF area = contentBounds(context.project, block, context.sheet);
		area.adjust(-2, -2, 2, 2);
		TEST_ASSERT(copiedLive == renderSheetImage(context.project, block, context.sheet, area, kCopyImagePixelsPerGrid, false, runner->frame().get()));
		TEST_COMPARE(runner->frame()->time, time);

		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(copy() == copiedAtRest);
	}
};

TEST_INSTANTIATE(TST_restExportUi);
