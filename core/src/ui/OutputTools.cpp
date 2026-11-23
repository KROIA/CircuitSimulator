// @file OutputTools.cpp
// @brief ExportDialog, ReportExportDialog and PrintTools: the File tab's Output group (T-120).
#include "ui/OutputTools.h"
#include "render/PageRenderer.h"
#include "ui/ExportTools.h"
#include "ui/MessagesPanel.h"
#include "ui/Translations.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		constexpr unsigned kAnyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;
		constexpr int kDefaultDpi = 150;	// file.exportPng's limits
		constexpr int kMinDpi = 10;
		constexpr int kMaxDpi = 1200;
		constexpr int kFileFieldWidth = 360;	// px

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
		}

		// The diagnostics of a refused command as one text.
		QString refusalText(const CommandResult& result, const QString& fallback)
		{
			QStringList lines;
			for (const Diagnostic& diagnostic : result.diagnostics)
				lines.append(MessagesPanel::messageText(diagnostic, false));
			return lines.isEmpty() ? fallback : lines.join(QLatin1Char('\n'));
		}

		// `path` with the extension `extension` (without the dot) in place of its own.
		QString withExtension(const QString& path, const QString& extension)
		{
			if (path.trimmed().isEmpty())
				return path;
			const QString suffix = QFileInfo(path).suffix();
			return (suffix.isEmpty() ? path : path.chopped(suffix.size() + 1)) + QLatin1Char('.') + extension;
		}

		// A row of the file field and its "..." button.
		QWidget* fileRow(QWidget* parent, QLineEdit* field, QToolButton* browse)
		{
			QWidget* row = new QWidget(parent);
			QHBoxLayout* layout = new QHBoxLayout(row);
			layout->setContentsMargins(0, 0, 0, 0);
			field->setMinimumWidth(kFileFieldWidth);
			layout->addWidget(field, 1);
			browse->setText(QStringLiteral("..."));
			layout->addWidget(browse);
			return row;
		}

		// Closes the open dialog called `name` among the direct children of `window` (until it is deleted, nothing
		// finds it by name), then opens `dialog` window-modal.
		void openSingle(QWidget* window, QDialog* dialog, const QString& name)
		{
			if (window)
				if (QDialog* open = window->findChild<QDialog*>(name, Qt::FindDirectChildrenOnly); open && open != dialog)
				{
					open->setObjectName(QString());
					open->close();
				}
			dialog->setAttribute(Qt::WA_DeleteOnClose);
			dialog->open();
		}

		// The print job's name: the project title, else the root block's name.
		QString documentTitle(const Project& project, const QString& language)
		{
			if (!project.properties.title.trimmed().isEmpty())
				return project.properties.title.trimmed();
			const Definition* root = project.definition(project.root);
			return root ? localized(root->name, language) : QString();
		}
	}

	// --- ExportDialog ---

	ExportDialog::ExportDialog(ActionHub& hub, QWidget* parent)
		: QDialog(parent)
		, m_hub(hub)
	{
		setObjectName(QStringLiteral("dialog.export"));
		setWindowTitle(tr("Export"));

		QVBoxLayout* layout = new QVBoxLayout(this);
		QFormLayout* form = new QFormLayout();
		m_format = new QComboBox(this);
		m_format->setObjectName(QStringLiteral("dialog.export.format"));
		m_format->addItem(tr("PDF document"), QStringLiteral("pdf"));
		m_format->addItem(tr("SVG drawing"), QStringLiteral("svg"));
		m_format->addItem(tr("PNG image"), QStringLiteral("png"));
		form->addRow(tr("Format:"), m_format);
		m_scope = new QComboBox(this);
		m_scope->setObjectName(QStringLiteral("dialog.export.scope"));
		m_scope->addItem(tr("All pages of the document"), QStringLiteral("all"));
		m_scope->addItem(tr("Shown sheet"), QStringLiteral("sheet"));
		form->addRow(tr("Pages:"), m_scope);
		m_reports = new QCheckBox(tr("Include BOM and wire list"), this);
		m_reports->setObjectName(QStringLiteral("dialog.export.reports"));
		m_reports->setChecked(true);
		m_reports->setToolTip(tr("The report pages follow the sheets and count in the page numbers."));
		form->addRow(QString(), m_reports);
		m_dpi = new QSpinBox(this);
		m_dpi->setObjectName(QStringLiteral("dialog.export.dpi"));
		m_dpi->setRange(kMinDpi, kMaxDpi);
		m_dpi->setValue(kDefaultDpi);
		m_dpi->setSuffix(tr(" dpi"));
		form->addRow(tr("Resolution:"), m_dpi);
		m_file = new QLineEdit(this);
		m_file->setObjectName(QStringLiteral("dialog.export.file"));
		m_file->setText(suggestedExportFile(m_hub.session().context(), QStringLiteral(".pdf")));
		QToolButton* browseButton = new QToolButton(this);
		browseButton->setObjectName(QStringLiteral("dialog.export.browse"));
		browseButton->setToolTip(tr("Choose the file"));
		form->addRow(tr("File:"), fileRow(this, m_file, browseButton));
		layout->addLayout(form);
		m_hint = new QLabel(tr("Several pages are written as one file each, numbered: name-1, name-2, ..."), this);
		m_hint->setObjectName(QStringLiteral("dialog.export.hint"));
		m_hint->setWordWrap(true);
		layout->addWidget(m_hint);
		m_message = new QLabel(this);
		m_message->setObjectName(QStringLiteral("dialog.export.message"));
		m_message->setWordWrap(true);
		m_message->hide();
		layout->addWidget(m_message);
		m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		m_buttons->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("dialog.export.ok"));
		m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Export"));
		m_buttons->button(QDialogButtonBox::Cancel)->setObjectName(QStringLiteral("dialog.export.cancel"));
		layout->addWidget(m_buttons);
		connect(m_buttons, &QDialogButtonBox::accepted, this, &ExportDialog::accept);
		connect(m_buttons, &QDialogButtonBox::rejected, this, &ExportDialog::reject);

		connect(m_format, &QComboBox::currentIndexChanged, this, [this]() { formatChanged(); });
		connect(m_scope, &QComboBox::currentIndexChanged, this, [this]() { updateState(); });
		connect(m_file, &QLineEdit::textChanged, this, [this]() { updateState(); });
		connect(browseButton, &QToolButton::clicked, this, [this]() { browse(); });
		updateState();
	}

	QString ExportDialog::command() const
	{
		const QString format = m_format->currentData().toString();
		return format == QLatin1String("svg") ? QStringLiteral("file.exportSvg")
			   : format == QLatin1String("png") ? QStringLiteral("file.exportPng")
												: QStringLiteral("file.exportPdf");
	}

	QVariantMap ExportDialog::arguments() const
	{
		QVariantMap arguments{ { QStringLiteral("file"), m_file->text().trimmed() },
							   { QStringLiteral("scope"), m_scope->currentData().toString() },
							   { QStringLiteral("reports"), m_reports->isChecked() },
							   { QStringLiteral("language"), uiLanguage() } };
		if (m_format->currentData().toString() == QLatin1String("png"))
			arguments.insert(QStringLiteral("dpi"), m_dpi->value());
		return arguments;
	}

	void ExportDialog::formatChanged()
	{
		const QString format = m_format->currentData().toString();
		// The command's default pages: the whole document as one PDF, the shown sheet as SVG or PNG.
		m_scope->setCurrentIndex(m_scope->findData(format == QLatin1String("pdf") ? QStringLiteral("all") : QStringLiteral("sheet")));
		m_file->setText(withExtension(m_file->text(), format));
		updateState();
	}

	void ExportDialog::updateState()
	{
		const QString format = m_format->currentData().toString();
		m_dpi->setEnabled(format == QLatin1String("png"));
		m_hint->setVisible(format != QLatin1String("pdf") && m_scope->currentData().toString() == QLatin1String("all"));
		m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!m_file->text().trimmed().isEmpty());
		showMessage(QString());
	}

	void ExportDialog::browse()
	{
		const QString format = m_format->currentData().toString();
		const QString filter = format == QLatin1String("svg")   ? ExportTools::tr("SVG drawings (*.svg)")
							   : format == QLatin1String("png") ? ExportTools::tr("PNG images (*.png)")
																: ExportTools::tr("PDF documents (*.pdf)");
		const QString file = QFileDialog::getSaveFileName(this, tr("Export"), m_file->text(), filter);
		if (!file.isEmpty())
			m_file->setText(file);
	}

	void ExportDialog::showMessage(const QString& text)
	{
		m_message->setText(text);
		m_message->setVisible(!text.isEmpty());
	}

	void ExportDialog::accept()
	{
		if (!m_buttons->button(QDialogButtonBox::Ok)->isEnabled())
			return;
		const CommandResult result = m_hub.run(command(), arguments());
		if (!result.ok)
		{
			showMessage(refusalText(result, tr("The export was refused.")));
			return;
		}
		QDialog::accept();
	}

	void ExportDialog::install(ActionHub& hub, QWidget* window)
	{
		hub.session().registry().add(
			{ QStringLiteral("dialog.export"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the export dialog: PDF, SVG or PNG of all pages or the shown sheet, with or without the BOM and wire list, PNG resolution.")),
			  {}, kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export...")), {}, QStringLiteral(":/icons/commands/dialog.export.svg") },
			projectOpen,
			[&hub, window](CommandContext&, const QVariantMap&) {
				openSingle(window, new ExportDialog(hub, window), QStringLiteral("dialog.export"));
				return CommandResult();
			});
	}

	// --- ReportExportDialog ---

	ReportExportDialog::ReportExportDialog(ActionHub& hub, QWidget* parent)
		: QDialog(parent)
		, m_hub(hub)
	{
		setObjectName(QStringLiteral("dialog.exportReports"));
		setWindowTitle(tr("Export Reports"));

		QVBoxLayout* layout = new QVBoxLayout(this);
		QFormLayout* form = new QFormLayout();
		m_kind = new QComboBox(this);
		m_kind->setObjectName(QStringLiteral("dialog.exportReports.kind"));
		m_kind->addItem(tr("BOM and wire list"), QStringLiteral("all"));
		m_kind->addItem(tr("BOM"), QStringLiteral("bom"));
		m_kind->addItem(tr("Wire list"), QStringLiteral("wireList"));
		form->addRow(tr("Report:"), m_kind);
		m_format = new QComboBox(this);
		m_format->setObjectName(QStringLiteral("dialog.exportReports.format"));
		m_format->addItem(tr("Excel workbook (*.xlsx)"), QStringLiteral("xlsx"));
		m_format->addItem(tr("CSV file (*.csv)"), QStringLiteral("csv"));
		form->addRow(tr("Format:"), m_format);
		m_grouping = new QComboBox(this);
		m_grouping->setObjectName(QStringLiteral("dialog.exportReports.grouping"));
		m_grouping->addItem(tr("By article (manufacturer and order number)"), QStringLiteral("article"));
		m_grouping->addItem(tr("By part"), QStringLiteral("part"));
		form->addRow(tr("BOM grouping:"), m_grouping);
		m_file = new QLineEdit(this);
		m_file->setObjectName(QStringLiteral("dialog.exportReports.file"));
		QToolButton* browseButton = new QToolButton(this);
		browseButton->setObjectName(QStringLiteral("dialog.exportReports.browse"));
		browseButton->setToolTip(tr("Choose the file"));
		form->addRow(tr("File:"), fileRow(this, m_file, browseButton));
		layout->addLayout(form);
		m_message = new QLabel(this);
		m_message->setObjectName(QStringLiteral("dialog.exportReports.message"));
		m_message->setWordWrap(true);
		m_message->hide();
		layout->addWidget(m_message);
		m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		m_buttons->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("dialog.exportReports.ok"));
		m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Export"));
		m_buttons->button(QDialogButtonBox::Cancel)->setObjectName(QStringLiteral("dialog.exportReports.cancel"));
		layout->addWidget(m_buttons);
		connect(m_buttons, &QDialogButtonBox::accepted, this, &ReportExportDialog::accept);
		connect(m_buttons, &QDialogButtonBox::rejected, this, &ReportExportDialog::reject);

		m_suggested = suggestion();
		m_file->setText(m_suggested);
		connect(m_kind, &QComboBox::currentIndexChanged, this, [this]() { choiceChanged(); });
		connect(m_format, &QComboBox::currentIndexChanged, this, [this]() { choiceChanged(); });
		connect(m_file, &QLineEdit::textChanged, this, [this]() { updateState(); });
		connect(browseButton, &QToolButton::clicked, this, [this]() { browse(); });
		updateState();
	}

	QVariantMap ReportExportDialog::arguments() const
	{
		QVariantMap arguments{ { QStringLiteral("kind"), m_kind->currentData().toString() },
							   { QStringLiteral("file"), m_file->text().trimmed() },
							   { QStringLiteral("language"), uiLanguage() } };
		if (m_kind->currentData().toString() != QLatin1String("wireList"))
			arguments.insert(QStringLiteral("grouping"), m_grouping->currentData().toString());
		return arguments;
	}

	QString ReportExportDialog::suggestion() const
	{
		const QString kind = m_kind->currentData().toString();
		const QString name = kind == QLatin1String("bom") ? QStringLiteral("-bom") : kind == QLatin1String("wireList") ? QStringLiteral("-wirelist") : QStringLiteral("-reports");
		return suggestedExportFile(m_hub.session().context(), name + QLatin1Char('.') + m_format->currentData().toString());
	}

	void ReportExportDialog::choiceChanged()
	{
		// The suggestion follows the choice; a file of the user's own keeps its name and gets the new extension.
		const QString file = m_file->text() == m_suggested ? suggestion() : withExtension(m_file->text(), m_format->currentData().toString());
		m_suggested = suggestion();
		m_file->setText(file);
		updateState();
	}

	void ReportExportDialog::updateState()
	{
		m_grouping->setEnabled(m_kind->currentData().toString() != QLatin1String("wireList"));
		const bool bothToCsv = m_kind->currentData().toString() == QLatin1String("all") && m_format->currentData().toString() == QLatin1String("csv");
		showMessage(bothToCsv ? tr("A CSV file holds one report: choose the BOM or the wire list, or an Excel workbook for both.") : QString());
		m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!bothToCsv && !m_file->text().trimmed().isEmpty());
	}

	void ReportExportDialog::browse()
	{
		const QString filter = m_format->currentData().toString() == QLatin1String("csv") ? tr("CSV file (*.csv)") : tr("Excel workbook (*.xlsx)");
		const QString file = QFileDialog::getSaveFileName(this, tr("Export Reports"), m_file->text(), filter);
		if (!file.isEmpty())
			m_file->setText(file);
	}

	void ReportExportDialog::showMessage(const QString& text)
	{
		m_message->setText(text);
		m_message->setVisible(!text.isEmpty());
	}

	void ReportExportDialog::accept()
	{
		if (!m_buttons->button(QDialogButtonBox::Ok)->isEnabled())
			return;
		const CommandResult result = m_hub.run(QStringLiteral("report.export"), arguments());
		if (!result.ok)
		{
			showMessage(refusalText(result, tr("The export was refused.")));
			return;
		}
		QDialog::accept();
	}

	void ReportExportDialog::install(ActionHub& hub, QWidget* window)
	{
		hub.session().registry().add(
			{ QStringLiteral("dialog.exportReports"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the report export: the BOM and the wire list as an Excel workbook, or one of them as a CSV file.")),
			  {}, kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export Reports...")), {}, QStringLiteral(":/icons/commands/dialog.exportReports.svg") },
			projectOpen,
			[&hub, window](CommandContext&, const QVariantMap&) {
				openSingle(window, new ReportExportDialog(hub, window), QStringLiteral("dialog.exportReports"));
				return CommandResult();
			});
	}

	// --- PrintTools ---

	PrintTools::PrintTools(ActionHub& hub, QWidget* window)
		: QObject(window)
		, m_hub(hub)
		, m_window(window)
	{
		setObjectName(QStringLiteral("printTools"));
		m_hub.session().registry().add(
			{ QStringLiteral("file.print"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Prints the document through the print dialog: all pages, a page range or the shown sheet, at 1:1 on the paper of each page, with the BOM and wire list.")),
			  {}, kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Print...")), QKeySequence(QKeySequence::Print), QStringLiteral(":/icons/commands/file.print.svg") },
			projectOpen, [this](CommandContext&, const QVariantMap&) { return print(); });
	}

	CommandResult PrintTools::print()
	{
		const CommandContext& context = m_hub.session().context();
		const Project& project = context.project;
		const QString language = uiLanguage();
		const std::vector<DocumentPage> document = documentPages(project, language, true);
		const int count = int(document.size());
		const auto shown = std::find_if(document.begin(), document.end(), [&context](const DocumentPage& page) {
			return !page.report && page.block == context.block && page.sheet == context.sheet;
		});
		const int current = shown == document.end() ? 0 : int(shown - document.begin()) + 1;

		QPrinter printer(QPrinter::HighResolution);
		printer.setFullPage(true);	// 1:1 from the paper's corner; renderPages sets each page's paper and orientation
		printer.setDocName(documentTitle(project, language));
		if (count > 0)
			printer.setFromTo(1, count);
		bool accepted = false;
		if (m_prompt)
			accepted = m_prompt(printer, count, current);
		else
		{
			QPrintDialog dialog(&printer, m_window);
			dialog.setObjectName(QStringLiteral("dialog.print"));
			dialog.setWindowTitle(tr("Print"));
			dialog.setMinMax(1, std::max(count, 1));
			dialog.setOption(QAbstractPrintDialog::PrintPageRange, count > 0);
			dialog.setOption(QAbstractPrintDialog::PrintCurrentPage, current > 0);
			dialog.setOption(QAbstractPrintDialog::PrintSelection, false);
			accepted = dialog.exec() == QDialog::Accepted;
		}
		CommandResult result;
		if (!accepted)
		{
			result.data = QVariantMap{ { QStringLiteral("pages"), 0 } };
			return result;
		}

		// The pages chosen: all, a range (clamped to the document) or the shown sheet; the footers keep their numbers.
		int first = 1;
		int last = count;
		if (printer.printRange() == QPrinter::PageRange && printer.fromPage() > 0)
		{
			first = std::clamp(printer.fromPage(), 1, std::max(count, 1));
			last = std::clamp(printer.toPage() > 0 ? printer.toPage() : count, first, std::max(count, 1));
		}
		else if (printer.printRange() == QPrinter::CurrentPage && current > 0)
			first = last = current;
		const std::vector<DocumentPage> pages(document.begin() + std::min(first - 1, count), document.begin() + std::min(last, count));
		if (pages.empty() || !renderPages(printer, project, pages, language, first, count))
		{
			const QString target = printer.outputFormat() == QPrinter::PdfFormat ? printer.outputFileName() : printer.printerName();
			result.ok = false;
			result.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("file.printFailed"), { target }, {}, Diagnostic::Source::File });
			return result;
		}
		result.data = QVariantMap{ { QStringLiteral("pages"), int(pages.size()) } };
		return result;
	}
}
