// @file FileWorkflow.h
// @brief The file workflows of the main window (06-ui-layout section 1, 04-file-format sections 4 and 7, I1): new,
// open, save, save as, close, recent files, the save prompt, the lock file and the window title.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ProjectSession.h"
#include <QObject>
#include <QStringList>
#include <QUuid>
#include <functional>
#include <memory>
#include <vector>

class QAction;
class QMainWindow;
class QMenu;
class QTimer;
class QWidget;

namespace CircuitSimulator
{
	class ActionHub;
	class ProjectLock;
	struct AutosaveEntry;

	// Drives file.new, file.open, file.save, file.saveAs and file.close for one window (their ribbon actions get
	// handlers here) and adds the "Recent" action with its menu.
	// - A document-replacing step (new, open, close, closing the window) asks Save / Discard / Cancel while the
	//   project is not clean (message box "fileWorkflow.savePrompt"). Before that, the editor prompt (setEditorPrompt,
	//   T-144: the symbol editors' unsaved changes) runs; when it returns false, the step is cancelled.
	// - A resource path (":/examples/...") opens as an untitled copy: Save asks for a file.
	// - Open Example (T-146): the action "file.openExample" carries the menu "menu.file.openExample", rebuilt each time
	//   it is about to show from examples(): one entry "file.openExample.<n>" per example (its data is the path, its
	//   tool tip the native path or the built-in example's description). An entry opens its file as an untitled copy
	//   (openExample): no lock, no recent entry, and Save asks for a file, so the shipped file is never overwritten.
	// - The open and save dialogs start in startDirectory(): the open project's folder; untitled or no project: the
	//   folder of the most recent file; no recent file: the user data folder (AppFolders::userDataDirectory, T-147).
	// - Opening a file locks it (`<file>.lock`, ProjectLock). A lock of another live process offers the file
	//   read-only (message box "fileWorkflow.readOnlyPrompt"); a read-only project's Save asks for another file.
	//   A stale lock is taken over. New, Close and closing the window remove the lock.
	// - Failures show their diagnostics in a message box ("fileWorkflow.error"); before it opens, `failed` reports
	//   them (the main window adds them to the Messages panel).
	// - Opened and saved-as files go to the front of the recent files (kRecentCount, AppSettingsStore: file
	//   `recentFiles.json` in the settings folder); the menu "menu.file.openRecent" holds one action per file,
	//   named "file.recent.<n>".
	// - The window title: the file's name (untitled: the root block's name, or "Untitled"), "*" while not clean,
	//   "(read-only)", then the application name.
	// - Autosave (T-054, 04 section 7): while the project is not clean, a timer (AppSettingsStore::autosaveMinutes,
	//   0 = off; follows the setting live) writes it to the autosave folder (Autosave::write: `<project id>.csim` and
	//   its metadata). The files go when the project becomes clean (save, undo to the saved step), when it is replaced
	//   or the window closes after the save prompt (so also on Discard). A failed autosave says so in the status bar.
	// - restore() opens an autosave left by a crash (RecoveryDialog) through the same steps as open(): save prompt,
	//   the lock of the original file (read-only offer). The project keeps its original file (untitled stays
	//   untitled) and is not clean, so the user has to save it.
	// - Older format (T-101, 04 section 4): opening a file of an older format version asks first (message box
	//   "dialog.olderFormat", buttons ".migrate", ".loadOnly", ".cancel"): Migrate and save runs file.open {older:
	//   migrateAndSave} (the file is written in the current format, the old one kept as `<file>.bak`; not offered
	//   read-only); Only load runs file.open {older: loadOnly} and leaves the file; Cancel opens nothing. A failed
	//   migration leaves the project open as only loaded and shows why. Saving such a project over its file asks
	//   (askOlderFormatSave): Save in new format runs file.save {confirmOlder: true}, Save as... asks for another file,
	//   Cancel saves nothing. Examples (resources) and restore() never ask.
	// The path dialogs go through a PathPrompt, so tests can answer them.
	class CIRCUIT_SIMULATOR_API FileWorkflow : public QObject
	{
		Q_OBJECT
	public:
		static constexpr int kRecentCount = 10;
		// The answers of the older-format questions (T-101).
		enum class OlderFormatChoice
		{
			Migrate,	// dialog.olderFormat: Migrate and save
			LoadOnly,	// dialog.olderFormat: Only load
			SaveNew,	// dialog.olderFormatSave: Save in new format
			SaveAs,		// dialog.olderFormatSave: Save as...
			Cancel
		};
		// An entry of the Open Example menu (T-146).
		struct Example
		{
			QString path;		// a file, or a resource ":/examples/<name>.csim"
			QString text;		// the menu text
			QString toolTip;
		};
		// Returns the chosen file, or an empty string for cancel. `save`: a save dialog, else an open dialog.
		using PathPrompt = std::function<QString(bool save, const QString& directory)>;

		FileWorkflow(QMainWindow& window, ProjectSession& session, ActionHub& hub);
		~FileWorkflow() override;

		// Each returns true when it was done; false when cancelled or failed (a failure was shown).
		bool newProject();
		bool open(const QString& path);
		bool openWithDialog();
		// Opens `path` (a file or a resource) as an untitled copy, after the save prompt.
		bool openExample(const QString& path);
		bool save();
		bool saveAs();
		bool saveAs(const QString& path);
		bool close();
		// The save prompt: true when the caller may replace the project (clean, saved, or discarded).
		bool maySave();
		// The next close of the window does not ask again (T-223: the update asked maySave before its download; the
		// window then closes for the installer). The lock and the autosave go as on every close.
		void skipClosePrompt() { m_skipClosePrompt = true; }
		// Opens `entry`'s autosave in place of its original file (see above).
		bool restore(const AutosaveEntry& entry);
		// Writes the autosave now (the timer calls it); false when nothing was written (no project, clean, failed).
		bool autosaveNow();
		// The autosave project file this window wrote; empty while none.
		QString autosaveFile() const;
		// The autosave timer's interval in ms; 0 while autosave is off.
		int autosaveInterval() const;

		bool isReadOnly() const { return m_readOnly; }
		// The locked file; empty while none (untitled, read-only, or no project).
		QString lockedFile() const;
		// The project's file (the last saved one, also while it has unsaved changes); empty while untitled or no project.
		QString projectFile() const;
		QStringList recentFiles() const;
		QAction* recentAction() const { return m_recentAction; }
		QMenu* recentMenu() const { return m_recentMenu; }
		QAction* exampleAction() const { return m_exampleAction; }
		QMenu* exampleMenu() const { return m_exampleMenu; }
		// The examples of `folder`: its *.csim files sorted by file name (case-insensitive). The text is the root block's
		// name in the interface language, else the project's title, else the file's base name; the tool tip is the native
		// path. When `folder` has none (or is missing), the built-in examples (:/examples/*.csim) with their names and
		// descriptions.
		static std::vector<Example> examples(const QString& folder);
		// The built-in examples (resources), in menu order.
		static std::vector<Example> builtInExamples();
		// The folder the open and save dialogs start in (see above).
		QString startDirectory() const;
		// The file's name; untitled: the root block's name or "Untitled"; empty without a project.
		QString documentName() const;
		QString title() const;

		void setPathPrompt(PathPrompt prompt) { m_pathPrompt = std::move(prompt); }
		// Runs first in maySave(); false cancels (T-144).
		void setEditorPrompt(std::function<bool()> prompt) { m_editorPrompt = std::move(prompt); }

		// The folder of the application settings (AppSettingsStore::directory / setDirectory). Tests set a temporary one.
		static void setSettingsDirectory(const QString& directory);
		static QString settingsDirectory();

		// The format version of `file` when it is older than kFormatVersion; 0 when it is current, newer, missing or
		// not a JSON object (file.open then says why).
		static int olderFormatOf(const QString& file);
		// Asks before `file` (of the older format `version`) is overwritten in the current format (message box
		// "dialog.olderFormatSave", buttons ".saveNew", ".saveAs", ".cancel"; Esc cancels). Returns SaveNew, SaveAs or
		// Cancel. Also used by library.export into an older library file (LibraryTools).
		static OlderFormatChoice askOlderFormatSave(QWidget* parent, const QString& file, int version);

	signals:
		// After new, open and close: the views show the new project.
		void projectReplaced();
		// A file command failed: `what` says what could not be done, `command` is its id (file.open, file.save, ...).
		void failed(const QString& what, const QString& command, const CommandResult& result);

	protected:
		// The window's close event: the save prompt; the lock goes when the window closes.
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		// Runs `id`; `result` (when given) gets its result.
		bool replace(const QString& id, const QVariantMap& arguments, std::unique_ptr<ProjectLock> lock, bool readOnly,
					 CommandResult* result = nullptr);
		// dialog.olderFormat for opening `file` of the older format `version`: Migrate (only with `canMigrate`),
		// LoadOnly or Cancel.
		OlderFormatChoice askOlderFormatOpen(const QString& file, int version, bool canMigrate);
		bool offerReadOnly(const QString& path, const ProjectLock& lock);
		// The lock for opening `file` (absolute): the current one when it is the same file, else a new one; a lock of
		// another live process asks (offerReadOnly). False when cancelled.
		bool lockFor(const QString& file, std::unique_ptr<ProjectLock>& lock, bool& readOnly);
		void setAutosaveMinutes(int minutes);
		void discardAutosave();
		void showError(const QString& what, const QString& command, const CommandResult& result);
		void addRecent(const QString& path);
		void fillRecentMenu();
		void fillExampleMenu();
		void updateTitle();
		void status(const QString& message);

		QMainWindow& m_window;
		ProjectSession& m_session;
		ActionHub& m_hub;
		std::unique_ptr<ProjectLock> m_lock;
		bool m_readOnly = false;
		bool m_skipClosePrompt = false;	// T-223
		QAction* m_recentAction = nullptr;
		QMenu* m_recentMenu = nullptr;
		QAction* m_exampleAction = nullptr;
		QMenu* m_exampleMenu = nullptr;
		PathPrompt m_pathPrompt;
		std::function<bool()> m_editorPrompt;
		QTimer* m_autosaveTimer = nullptr;
		QUuid m_autosaved;	// the project whose autosave this window wrote; null while none
	};
}
