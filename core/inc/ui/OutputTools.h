// @file OutputTools.h
// @brief The File tab's Output group (T-120; 06 section 2, A15, H1, D-045 Q4, Q5, Q8): the Export dialog (PDF, SVG or
// PNG with pages, reports and resolution), the Export Reports dialog (BOM and wire list to XLSX or CSV) and Print
// (QPrintDialog, then the document pages of render/PageRenderer.h on the QPrinter).
#pragma once

#include "ui/ActionHub.h"
#include <QDialog>
#include <QObject>
#include <functional>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPrinter;
class QSpinBox;

namespace CircuitSimulator
{
	// Exports the document pages through file.exportPdf, file.exportSvg or file.exportPng (commands/ExportCommands.h):
	// format "dialog.export.format" (data pdf, svg, png), pages "dialog.export.scope" (data all: the whole document,
	// sheet: the shown sheet; a format change sets the command's default: PDF all, SVG and PNG sheet), "Include BOM and
	// wire list" "dialog.export.reports" (default on; the command's `reports`), resolution "dialog.export.dpi" (10 to
	// 1200, default 150; enabled for PNG only), file "dialog.export.file" with a save prompt "dialog.export.browse"
	// (suggested: suggestedExportFile(); a format change swaps the extension). The hint "dialog.export.hint" says that
	// several SVG or PNG pages are written as one file each. Export ("dialog.export.ok", enabled while a file is given)
	// runs the command in the interface language (uiLanguage()); a refusal stays in the dialog
	// ("dialog.export.message") and goes to Messages; success closes it. Object name "dialog.export".
	class CIRCUIT_SIMULATOR_API ExportDialog : public QDialog
	{
		Q_OBJECT
	public:
		ExportDialog(ActionHub& hub, QWidget* parent = nullptr);

		// The command and its arguments from the fields.
		QString command() const;
		QVariantMap arguments() const;

		// Adds dialog.export (any mode, while a project is open: opens the dialog window-modal over `window`; an open one
		// is closed first) to the hub's registry.
		static void install(ActionHub& hub, QWidget* window);

	public slots:
		void accept() override;

	private:
		void formatChanged();
		void updateState();
		void browse();
		void showMessage(const QString& text);

		ActionHub& m_hub;
		QComboBox* m_format = nullptr;
		QComboBox* m_scope = nullptr;
		QCheckBox* m_reports = nullptr;
		QSpinBox* m_dpi = nullptr;
		QLineEdit* m_file = nullptr;
		QLabel* m_hint = nullptr;
		QLabel* m_message = nullptr;
		QDialogButtonBox* m_buttons = nullptr;
	};

	// Exports the reports through report.export (commands/ReportCommands.h): report "dialog.exportReports.kind" (data
	// all: BOM and wire list, bom, wireList), format "dialog.exportReports.format" (data xlsx, csv), BOM grouping
	// "dialog.exportReports.grouping" (data article, part; disabled for the wire list), file
	// "dialog.exportReports.file" with a save prompt "dialog.exportReports.browse" (suggested: the project's name with
	// "-reports.xlsx", "-bom.<ext>" or "-wirelist.<ext>"; it follows the report and format while it is the suggestion,
	// else only its extension changes). Both reports need XLSX: with CSV, Export ("dialog.exportReports.ok") is disabled
	// and the message "dialog.exportReports.message" says why. Export runs the command in the interface language; a
	// refusal stays in the dialog and goes to Messages; success closes it. Object name "dialog.exportReports".
	class CIRCUIT_SIMULATOR_API ReportExportDialog : public QDialog
	{
		Q_OBJECT
	public:
		ReportExportDialog(ActionHub& hub, QWidget* parent = nullptr);

		// report.export's arguments from the fields.
		QVariantMap arguments() const;

		// Adds dialog.exportReports (any mode, while a project is open: opens the dialog window-modal over `window`; an
		// open one is closed first) to the hub's registry.
		static void install(ActionHub& hub, QWidget* window);

	public slots:
		void accept() override;

	private:
		QString suggestion() const;
		void choiceChanged();
		void updateState();
		void browse();
		void showMessage(const QString& text);

		ActionHub& m_hub;
		QComboBox* m_kind = nullptr;
		QComboBox* m_format = nullptr;
		QComboBox* m_grouping = nullptr;
		QLineEdit* m_file = nullptr;
		QLabel* m_message = nullptr;
		QDialogButtonBox* m_buttons = nullptr;
		QString m_suggested;	// the file last suggested
	};

	// Adds file.print (any mode, while a project is open; Ctrl+P) to the hub's registry: the print dialog (QPrintDialog
	// on a high-resolution QPrinter, full page, document name = the project title) offers all pages, a page range
	// (1 to the page count) and the current page (the shown sheet, when it is a page of the document). The pages are
	// documentPages() with the reports (BOM, wire list) in the interface language, drawn by renderPages() at 1:1 with
	// each page's paper and orientation (scaled down to fit when the printer keeps a smaller paper) and footers
	// numbered as in the document. Cancel prints nothing ({pages: 0}); else {pages: n}. Refused with file.printFailed
	// (printer name or output file) when the printer cannot be painted on. Test hook: setPrintPrompt replaces the
	// dialog's exec(), so a test can send the job to a PDF-format QPrinter. Object name "printTools" (a child of the window).
	class CIRCUIT_SIMULATOR_API PrintTools : public QObject
	{
		Q_OBJECT
	public:
		// Shown instead of the print dialog: may set up `printer` (output format, file, print range); true = print.
		// `pageCount` is the number of document pages; `currentPage` the 1-based page of the shown sheet, 0 when none.
		using PrintPrompt = std::function<bool(QPrinter& printer, int pageCount, int currentPage)>;

		PrintTools(ActionHub& hub, QWidget* window);

		void setPrintPrompt(PrintPrompt prompt) { m_prompt = std::move(prompt); }

	private:
		CommandResult print();

		ActionHub& m_hub;
		QWidget* m_window = nullptr;
		PrintPrompt m_prompt;
	};
}
