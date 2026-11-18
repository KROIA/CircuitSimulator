// @file LibraryTools.h
// @brief The library commands of the Tools ribbon tab (T-083; 06-ui-layout sections 1 and 2, A10): open a library
// file in a second CircuitSim process, export a block to a library file, update from library (T-084).
#pragma once

#include "ui/ActionHub.h"
#include <QObject>
#include <QStringList>
#include <QUuid>
#include <functional>

class QWidget;

namespace CircuitSimulator
{
	// Adds to the session's registry:
	//   library.open {file?}: a library is a project file and opens like one, in a window of its own (one project per
	//     window): starts a second CircuitSim (this program) with the file as its argument. Without `file` the file
	//     prompt asks (Cancel: nothing happens). The file is checked with loadLibrary first; its errors refuse the
	//     command (file.*), and so does library.launchFailed (path) when the process does not start. Both modes.
	// Sets the hub's handler of library.export (T-082) for the ribbon: it exports the definition exportDefinition()
	// names to a file the prompt asks for (save; Cancel: nothing happens) and runs library.export with both. An
	// existing file of an older format asks first (FileWorkflow::askOlderFormatSave, T-101): Save in new format exports,
	// Save as... asks for another file, Cancel exports nothing. The action is enabled while exportDefinition() names one.
	//   dialog.updateFromLibrary {onOpen?} (edit mode, T-084): reloads the user libraries (ComponentBrowser::
	//     reloadLibraries, so a library saved by another window counts), then opens UpdateFromLibraryDialog modeless
	//     over the window with query.outdatedDefinitions; Update runs library.update with the checked definitions. With
	//     `onOpen` the definitions remembered as "stay" at their offered revision are left out, and nothing opens when
	//     none is left (and the libraries are reloaded only while library folders are set). An open one is closed first.
	// After every file.open that succeeded, dialog.updateFromLibrary {onOpen: true} runs from the event loop (queued).
	// Sets the hub's handler of library.update (the ribbon's Update from library): it runs dialog.updateFromLibrary,
	// so nothing updates without the user's consent.
	// The prompts start in the first library folder (AppSettingsStore::libraryFolders). Test hooks: setFilePrompt
	// replaces the file dialogs, setLauncher the start of the process (the default is QProcess::startDetached).
	// Object name "libraryTools" (a child of the window).
	class CIRCUIT_SIMULATOR_API LibraryTools : public QObject
	{
		Q_OBJECT
	public:
		// `save`: a file to write (export), else one to open. Empty: cancelled.
		using FilePrompt = std::function<QString(bool save)>;
		// Starts `program` with `arguments`, detached; false when it did not start.
		using Launcher = std::function<bool(const QString& program, const QStringList& arguments)>;

		LibraryTools(ActionHub& hub, QWidget* window);

		void setFilePrompt(FilePrompt prompt) { m_prompt = std::move(prompt); }
		void setLauncher(Launcher launcher) { m_launcher = std::move(launcher); }

		// What the ribbon's Export to library exports: the block definition of the only selected instance, else the
		// shown block unless it is the root; null when neither is a block.
		QUuid exportDefinition() const;

	private:
		QString askFile(bool save) const;
		CommandResult showUpdates(bool onOpen);

		ActionHub& m_hub;
		QWidget* m_window = nullptr;
		FilePrompt m_prompt;
		Launcher m_launcher;
	};
}
