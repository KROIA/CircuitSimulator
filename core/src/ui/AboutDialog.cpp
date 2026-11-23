// @file AboutDialog.cpp
// @brief AboutDialog: the template's info widget, the licence list and the MIT licence text of Circuit Simulator
// (T-169); the full third-party notices are in the portable folder's `licenses` (T-057).
#include "ui/AboutDialog.h"
#include "CircuitSimulator_info.h"
#include <QDialogButtonBox>
#include <QFile>
#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	AboutDialog::AboutDialog(QWidget* parent)
		: QDialog(parent)
	{
		setObjectName("dialog.about");
		setWindowTitle(tr("About Circuit Simulator"));

		QVBoxLayout* layout = new QVBoxLayout(this);
		QLabel* heading = new QLabel(tr("<h2>Circuit Simulator</h2><p>Version %1</p>")
										 .arg(QString::fromStdString(LibraryInfo::version.toString())),
									 this);
		heading->setObjectName("dialog.about.heading");
		layout->addWidget(heading);
		if (QWidget* info = LibraryInfo::createInfoWidget(this, true))
		{
			info->setObjectName("dialog.about.info");
			layout->addWidget(info);
		}

		QLabel* licences = new QLabel(this);
		licences->setObjectName("dialog.about.licences");
		licences->setWordWrap(true);
		licences->setTextFormat(Qt::RichText);
		licences->setText(tr("<p><b>Licences</b></p>"
							 "<p>Circuit Simulator: free software under the MIT licence, Copyright (c) 2026 Alex Krieg.</p>"
							 "<p>Qt 6 (The Qt Company): GNU LGPL version 3, used as shared libraries.</p>"
							 "<p>Noto Sans font (Google): SIL Open Font License 1.1, see licenses/NotoSans-OFL.txt.</p>"
							 "<p>Eigen: Mozilla Public License 2.0.</p>"
							 "<p>OpenXLSX: BSD 3-Clause licence.</p>"
							 "<p>RibbonWidget, AppSettings, Logger, CrashReport, CommandLineParser, QtLLM (Alex Krieg).</p>"
							 "<p>easy_profiler, pugixml: MIT licence. Boost.Nowide: Boost Software License 1.0. miniz: MIT licence.</p>"
							 "<p>The command icons are part of Circuit Simulator.</p>")
						  + tr("<p>Icons of the RibbonWidget library: icons8.com.</p>"
							   "<p>The licence texts, the version of each component and where to get the Qt source code are "
							   "in the <i>licenses</i> folder next to the program (start with licenses/README.txt).</p>"));
		layout->addWidget(licences);

		QPushButton* showLicence = new QPushButton(tr("Show the MIT licence of Circuit Simulator"), this);
		showLicence->setObjectName("dialog.about.showLicence");
		showLicence->setCheckable(true);
		layout->addWidget(showLicence, 0, Qt::AlignLeft);
		QPlainTextEdit* licenceView = new QPlainTextEdit(licenceText(), this);
		licenceView->setObjectName("dialog.about.licenceText");
		licenceView->setReadOnly(true);
		licenceView->setLineWrapMode(QPlainTextEdit::NoWrap);
		licenceView->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
		licenceView->setMinimumHeight(licenceView->fontMetrics().lineSpacing() * 12);
		licenceView->setVisible(false);
		layout->addWidget(licenceView, 1);
		connect(showLicence, &QPushButton::toggled, this, [this, showLicence, licenceView](bool shown) {
			licenceView->setVisible(shown);
			showLicence->setText(shown ? tr("Hide the licence text") : tr("Show the MIT licence of Circuit Simulator"));
			adjustSize();
		});

		QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
		QPushButton* close = buttons->button(QDialogButtonBox::Close);
		close->setObjectName("dialog.about.ok");
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
		layout->addWidget(buttons);
	}

	QString AboutDialog::licenceText()
	{
		QFile file(QStringLiteral(":/LICENSE"));
		if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
			return QStringLiteral("MIT License\n\nCopyright (c) 2026 Alex Krieg");
		return QString::fromUtf8(file.readAll());
	}
}
