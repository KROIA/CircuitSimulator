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
	QString suggestedExportFile(const CommandContext& context, const QString& suffix)
	{
		if (!context.path.isEmpty())
		{
			const QFileInfo project(context.path);
			return project.dir().filePath(project.completeBaseName() + suffix);
		}
		const QString title = context.project.properties.title.trimmed();
		return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
			.filePath((title.isEmpty() ? ExportTools::tr("Untitled") : title) + suffix);
	}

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
		const QString file = askFile(extension, suggestedExportFile(m_hub.session().context(), QLatin1Char('.') + extension));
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
