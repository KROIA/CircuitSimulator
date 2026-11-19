// @file TST_outputUi.h
// @brief The File tab's Output group (T-120): Print, Export... and Export Reports... are on the ribbon; the Export
// dialog writes the PDF of the whole document (with and without the report pages) and a PNG at a chosen resolution;
// Print goes through the test hook to a PDF-format QPrinter (all pages, a page range, the current page, Cancel); the
// report dialog writes an XLSX workbook and refuses both reports to CSV. No real print dialog, no printer, no sleeps,
// no synthetic input.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPrinter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QToolButton>

namespace OutputUiTestHelpers
{
	// The number of pages in a PDF file; -1 when it cannot be read.
	inline int pdfPageCount(const QString& path)
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
			return -1;
		return int(QString::fromLatin1(file.readAll()).count(QRegularExpression(QStringLiteral("/Type\\s*/Page(?![a-zA-Z])"))));
	}

	// Triggers the command `id` and returns the dialog of type T it opens (named `id`), shown; null when none shows.
	template<typename T>
	T* openDialog(CircuitSimulator::MainWindow& window, const QString& id)
	{
		QAction* action = window.actionHub().action(id);
		if (!action || !action->isEnabled() || !UnitTest::Gui::triggerAction(action))
			return nullptr;
		T* dialog = nullptr;
		UnitTest::Gui::waitFor([&window, &dialog, &id]() {
			dialog = window.findChild<T*>(id);
			return dialog && dialog->isVisible();
		});
		return dialog && dialog->isVisible() ? dialog : nullptr;
	}

	// Selects the item with `data` in the combo box `name` of `dialog`; false when there is none.
	inline bool choose(QWidget& dialog, const QString& name, const QString& data)
	{
		QComboBox* box = dialog.findChild<QComboBox*>(name);
		const int index = box ? box->findData(data) : -1;
		if (index < 0)
			return false;
		box->setCurrentIndex(index);
		return true;
	}
}

class TST_outputUi : public UnitTest::Test
{
	TEST_CLASS(TST_outputUi)
public:
	TST_outputUi()
		: Test("TST_outputUi")
	{
		ADD_TEST(TST_outputUi::outputGroup);
		ADD_TEST(TST_outputUi::exportDialog);
		ADD_TEST(TST_outputUi::printToPdf);
		ADD_TEST(TST_outputUi::reportDialog);
	}

private:
	// The Output group's buttons are enabled with a project open; Print has Ctrl+P.
	TEST_FUNCTION(outputGroup)
	{
		TEST_START;
		using namespace CircuitSimulator;

		MainWindow window;
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", ":/examples/nested.csim" } }).ok);
		window.actionHub().refresh();
		for (const char* id : { "file.print", "dialog.export", "dialog.exportReports", "file.exportPdf", "file.exportSvg", "file.exportPng" })
		{
			QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + id);
			TEST_ASSERT_M(button && button->isEnabled(), std::string("button ") + id);
		}
		QAction* print = window.actionHub().action(QStringLiteral("file.print"));
		TEST_ASSERT(print && print->shortcuts().contains(QKeySequence(QKeySequence::Print)));
		TEST_ASSERT(window.findChild<PrintTools*>(QStringLiteral("printTools")) != nullptr);
	}

	// Export...: PDF of the whole document (3 sheets + report pages), then without the reports (3 pages); PNG of the
	// shown sheet at 75 dpi. A format change swaps the extension and the default pages; dpi is for PNG only.
	TEST_FUNCTION(exportDialog)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace OutputUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", ":/examples/nested.csim" } }).ok);
		window.actionHub().refresh();
		const int reportPageCount = int(reportPages(window.session().context().project).size());
		TEST_ASSERT(reportPageCount >= 2);

		// PDF, all pages with the reports (the defaults).
		ExportDialog* dialog = openDialog<ExportDialog>(window, QStringLiteral("dialog.export"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		QLineEdit* file = dialog->findChild<QLineEdit*>(QStringLiteral("dialog.export.file"));
		QPushButton* ok = dialog->findChild<QPushButton*>(QStringLiteral("dialog.export.ok"));
		QSpinBox* dpi = dialog->findChild<QSpinBox*>(QStringLiteral("dialog.export.dpi"));
		TEST_ASSERT(file && ok && dpi);
		if (!file || !ok || !dpi)
			return;
		TEST_ASSERT(file->text().endsWith(QStringLiteral(".pdf")));
		TEST_ASSERT(!dpi->isEnabled());
		TEST_COMPARE(dialog->command(), QStringLiteral("file.exportPdf"));
		TEST_COMPARE(dialog->arguments().value(QStringLiteral("scope")).toString(), QStringLiteral("all"));
		file->setText(QString());
		TEST_ASSERT(!ok->isEnabled());
		const QString all = dir.filePath(QStringLiteral("all.pdf"));
		file->setText(all);
		QPointer<ExportDialog> shown(dialog);
		ok->click();
		TEST_COMPARE(pdfPageCount(all), 3 + reportPageCount);
		TEST_ASSERT(UnitTest::Gui::waitFor([&shown]() { return !shown || !shown->isVisible(); }));

		// PDF without the reports: the sheets only.
		dialog = openDialog<ExportDialog>(window, QStringLiteral("dialog.export"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		QCheckBox* reports = dialog->findChild<QCheckBox*>(QStringLiteral("dialog.export.reports"));
		TEST_ASSERT(reports && reports->isChecked());
		if (!reports)
			return;
		reports->setChecked(false);
		const QString sheets = dir.filePath(QStringLiteral("sheets.pdf"));
		dialog->findChild<QLineEdit*>(QStringLiteral("dialog.export.file"))->setText(sheets);
		shown = dialog;
		dialog->findChild<QPushButton*>(QStringLiteral("dialog.export.ok"))->click();
		TEST_COMPARE(pdfPageCount(sheets), 3);
		TEST_ASSERT(UnitTest::Gui::waitFor([&shown]() { return !shown || !shown->isVisible(); }));

		// PNG: the shown sheet (A3 landscape) at 75 dpi.
		dialog = openDialog<ExportDialog>(window, QStringLiteral("dialog.export"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		file = dialog->findChild<QLineEdit*>(QStringLiteral("dialog.export.file"));
		dpi = dialog->findChild<QSpinBox*>(QStringLiteral("dialog.export.dpi"));
		file->setText(dir.filePath(QStringLiteral("main.pdf")));
		TEST_ASSERT(choose(*dialog, QStringLiteral("dialog.export.format"), QStringLiteral("png")));
		TEST_COMPARE(file->text(), dir.filePath(QStringLiteral("main.png")));
		TEST_COMPARE(dialog->arguments().value(QStringLiteral("scope")).toString(), QStringLiteral("sheet"));
		TEST_ASSERT(dpi->isEnabled());
		dpi->setValue(75);
		TEST_COMPARE(dialog->arguments().value(QStringLiteral("dpi")).toInt(), 75);
		shown = dialog;
		dialog->findChild<QPushButton*>(QStringLiteral("dialog.export.ok"))->click();
		TEST_COMPARE(QImage(dir.filePath(QStringLiteral("main.png"))).size(), QSize(1240, 877));
		TEST_ASSERT(!QFile::exists(dir.filePath(QStringLiteral("main-1.png"))));
		TEST_ASSERT(UnitTest::Gui::waitFor([&shown]() { return !shown || !shown->isVisible(); }));

		// A refusal (a file without the format's extension) stays in the dialog with its message.
		dialog = openDialog<ExportDialog>(window, QStringLiteral("dialog.export"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		dialog->findChild<QLineEdit*>(QStringLiteral("dialog.export.file"))->setText(dir.filePath(QStringLiteral("wrong.txt")));
		dialog->findChild<QPushButton*>(QStringLiteral("dialog.export.ok"))->click();
		QLabel* message = dialog->findChild<QLabel*>(QStringLiteral("dialog.export.message"));
		TEST_ASSERT(dialog->isVisible() && message && message->isVisible());
		dialog->reject();
	}

	// Print through the test hook to a PDF-format QPrinter: all pages (sheets + reports), the range 2 to 3, the current
	// page (the shown sheet); Cancel prints nothing.
	TEST_FUNCTION(printToPdf)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace OutputUiTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", ":/examples/nested.csim" } }).ok);
		window.actionHub().refresh();
		const int documentCount = int(documentPages(window.session().context().project, uiLanguage(), true).size());
		TEST_ASSERT(documentCount >= 5);
		PrintTools* tools = window.findChild<PrintTools*>(QStringLiteral("printTools"));
		TEST_ASSERT(tools != nullptr);
		if (!tools)
			return;

		QString output;
		QPrinter::PrintRange range = QPrinter::AllPages;
		int from = 0;
		int to = 0;
		bool accept = true;
		int offeredCount = 0;
		int offeredCurrent = -1;
		tools->setPrintPrompt([&](QPrinter& printer, int pageCount, int currentPage) {
			offeredCount = pageCount;
			offeredCurrent = currentPage;
			printer.setOutputFormat(QPrinter::PdfFormat);
			printer.setOutputFileName(output);
			printer.setPrintRange(range);
			printer.setFromTo(from, to);
			return accept;
		});
		const auto print = [&window]() { return window.actionHub().run(QStringLiteral("file.print")); };

		output = dir.filePath(QStringLiteral("all.pdf"));
		CommandResult result = print();
		TEST_ASSERT(result.ok);
		TEST_COMPARE(offeredCount, documentCount);
		TEST_COMPARE(offeredCurrent, 1);	// the root's first sheet is shown
		TEST_COMPARE(result.data.toMap().value(QStringLiteral("pages")).toInt(), documentCount);
		TEST_COMPARE(pdfPageCount(output), documentCount);

		output = dir.filePath(QStringLiteral("range.pdf"));
		range = QPrinter::PageRange;
		from = 2;
		to = 3;
		result = print();
		TEST_ASSERT(result.ok);
		TEST_COMPARE(pdfPageCount(output), 2);

		output = dir.filePath(QStringLiteral("current.pdf"));
		range = QPrinter::CurrentPage;
		from = to = 0;
		result = print();
		TEST_ASSERT(result.ok);
		TEST_COMPARE(pdfPageCount(output), 1);

		output = dir.filePath(QStringLiteral("cancelled.pdf"));
		accept = false;
		result = print();
		TEST_ASSERT(result.ok);
		TEST_COMPARE(result.data.toMap().value(QStringLiteral("pages")).toInt(), 0);
		TEST_ASSERT(!QFile::exists(output));
	}

	// Export Reports...: both reports to XLSX; both to CSV is refused in the dialog; the BOM alone to CSV.
	TEST_FUNCTION(reportDialog)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace OutputUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", ":/examples/stardelta.csim" } }).ok);
		window.actionHub().refresh();

		ReportExportDialog* dialog = openDialog<ReportExportDialog>(window, QStringLiteral("dialog.exportReports"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		QLineEdit* file = dialog->findChild<QLineEdit*>(QStringLiteral("dialog.exportReports.file"));
		QPushButton* ok = dialog->findChild<QPushButton*>(QStringLiteral("dialog.exportReports.ok"));
		QLabel* message = dialog->findChild<QLabel*>(QStringLiteral("dialog.exportReports.message"));
		QComboBox* grouping = dialog->findChild<QComboBox*>(QStringLiteral("dialog.exportReports.grouping"));
		TEST_ASSERT(file && ok && message && grouping);
		if (!file || !ok || !message || !grouping)
			return;
		TEST_ASSERT(file->text().endsWith(QStringLiteral("-reports.xlsx")));
		TEST_ASSERT(ok->isEnabled() && !message->isVisible());

		// Both reports need XLSX.
		TEST_ASSERT(choose(*dialog, QStringLiteral("dialog.exportReports.format"), QStringLiteral("csv")));
		TEST_ASSERT(!ok->isEnabled() && message->isVisible());
		TEST_ASSERT(file->text().endsWith(QStringLiteral("-reports.csv")));
		TEST_ASSERT(choose(*dialog, QStringLiteral("dialog.exportReports.kind"), QStringLiteral("wireList")));
		TEST_ASSERT(ok->isEnabled() && !grouping->isEnabled());
		TEST_ASSERT(file->text().endsWith(QStringLiteral("-wirelist.csv")));
		TEST_ASSERT(choose(*dialog, QStringLiteral("dialog.exportReports.format"), QStringLiteral("xlsx")));
		TEST_ASSERT(choose(*dialog, QStringLiteral("dialog.exportReports.kind"), QStringLiteral("all")));
		TEST_ASSERT(file->text().endsWith(QStringLiteral("-reports.xlsx")));

		const QString workbook = dir.filePath(QStringLiteral("reports.xlsx"));
		file->setText(workbook);
		QPointer<ReportExportDialog> shown(dialog);
		ok->click();
		QFile written(workbook);
		TEST_ASSERT(written.open(QIODevice::ReadOnly));
		TEST_COMPARE(written.read(2), QByteArray("PK"));	// a zip container
		written.close();
		TEST_ASSERT(UnitTest::Gui::waitFor([&shown]() { return !shown || !shown->isVisible(); }));

		// The BOM alone to CSV: a file of the user's own keeps its name and gets the new extension.
		dialog = openDialog<ReportExportDialog>(window, QStringLiteral("dialog.exportReports"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		file = dialog->findChild<QLineEdit*>(QStringLiteral("dialog.exportReports.file"));
		file->setText(dir.filePath(QStringLiteral("parts.xlsx")));
		TEST_ASSERT(choose(*dialog, QStringLiteral("dialog.exportReports.kind"), QStringLiteral("bom")));
		TEST_ASSERT(choose(*dialog, QStringLiteral("dialog.exportReports.format"), QStringLiteral("csv")));
		TEST_COMPARE(file->text(), dir.filePath(QStringLiteral("parts.csv")));
		TEST_COMPARE(dialog->arguments().value(QStringLiteral("grouping")).toString(), QStringLiteral("article"));
		shown = dialog;
		dialog->findChild<QPushButton*>(QStringLiteral("dialog.exportReports.ok"))->click();
		QFile csv(dir.filePath(QStringLiteral("parts.csv")));
		TEST_ASSERT(csv.open(QIODevice::ReadOnly));
		TEST_ASSERT(csv.readAll().startsWith("\xEF\xBB\xBF"));	// UTF-8 with BOM
		TEST_ASSERT(UnitTest::Gui::waitFor([&shown]() { return !shown || !shown->isVisible(); }));
	}
};

TEST_INSTANTIATE(TST_outputUi);
