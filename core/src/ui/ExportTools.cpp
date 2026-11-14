// @file ExportTools.cpp
// @brief ExportTools: the ribbon's PDF, SVG and PNG export through a save prompt (T-110).
#include "ui/ExportTools.h"
#include "ui/Translations.h"
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <QWidget>

namespace CircuitSimulator
{
	ExportTools::ExportTools(ActionHub& hub, QWidget* window)
		: QObject(window)
		, m_hub(hub)
		, m_window(window)
	{
		setObjectName(QStringLiteral("exportTools"));
		m_hub.setHandler(QStringLiteral("file.exportPdf"), [this](bool) { exportAs(QStringLiteral("file.exportPdf"), QStringLiteral("pdf")); });
		m_hub.setHandler(QStringLiteral("file.exportSvg"), [this](bool) { exportAs(QStringLiteral("file.exportSvg"), QStringLiteral("svg")); });
		m_hub.setHandler(QStringLiteral("file.exportPng"), [this](bool) { exportAs(QStringLiteral("file.exportPng"), QStringLiteral("png")); });
	}

	void ExportTools::exportAs(const QString& command, const QString& extension)
	{
		const CommandContext& context = m_hub.session().context();
		QString suggested;
		if (!context.path.isEmpty())
		{
			const QFileInfo project(context.path);
			suggested = project.dir().filePath(project.completeBaseName() + QLatin1Char('.') + extension);
		}
		else
		{
			const QString title = context.project.properties.title.trimmed();
			suggested = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
							.filePath((title.isEmpty() ? tr("Untitled") : title) + QLatin1Char('.') + extension);
		}
		const QString file = askFile(extension, suggested);
		if (file.isEmpty())
			return;	// cancelled
		m_hub.run(command, { { QStringLiteral("file"), file }, { QStringLiteral("language"), uiLanguage() } });
	}

	QString ExportTools::askFile(const QString& extension, const QString& suggested) const
	{
		if (m_prompt)
			return m_prompt(extension, suggested);
		QString filter;
		if (extension == QLatin1String("pdf"))
			filter = tr("PDF documents (*.pdf)");
		else if (extension == QLatin1String("svg"))
			filter = tr("SVG drawings (*.svg)");
		else
			filter = tr("PNG images (*.png)");
		return QFileDialog::getSaveFileName(m_window, tr("Export"), suggested, filter);
	}
}
