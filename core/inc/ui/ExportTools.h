// @file ExportTools.h
// @brief The File tab's Export group (T-110, A15): PDF, SVG and PNG of the pages through a save prompt.
#pragma once

#include "ui/ActionHub.h"
#include <QObject>
#include <QString>
#include <functional>

class QWidget;

namespace CircuitSimulator
{
	struct CommandContext;

	// The file an export prompt suggests: the project's file name with `suffix` (e.g. ".pdf", "-bom.csv"), in its
	// folder; untitled: the project title (else "Untitled") in the user data folder (AppFolders::userDataDirectory, T-147). Also used by the Output dialogs (T-120).
	CIRCUIT_SIMULATOR_API QString suggestedExportFile(const CommandContext& context, const QString& suffix);

	// Sets the hub's handlers of file.exportPdf, file.exportSvg and file.exportPng (commands/ExportCommands.h) for the
	// ribbon: each asks for a file (save prompt; Cancel: nothing happens) and runs the command with it in the interface
	// language (uiLanguage()): PDF with every page of the document, SVG and PNG with the shown sheet. A failure shows in
	// Messages like any command's. The prompt suggests the project's file name with the new extension, in its folder
	// (untitled: the Documents folder and the project title). Test hook: setFilePrompt replaces the dialog.
	// Object name "exportTools" (a child of the window).
	class CIRCUIT_SIMULATOR_API ExportTools : public QObject
	{
		Q_OBJECT
	public:
		// `extension` ("pdf", "svg", "png") -> the file to write; empty: cancelled. `suggested` is the proposed path.
		using FilePrompt = std::function<QString(const QString& extension, const QString& suggested)>;

		ExportTools(ActionHub& hub, QWidget* window);

		void setFilePrompt(FilePrompt prompt) { m_prompt = std::move(prompt); }

	private:
		void exportAs(const QString& command, const QString& extension);
		QString askFile(const QString& extension, const QString& suggested) const;

		ActionHub& m_hub;
		QWidget* m_window = nullptr;
		FilePrompt m_prompt;
	};
}
