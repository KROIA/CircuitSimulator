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

class QAction;
class QMainWindow;
class QMenu;
class QTimer;

namespace CircuitSimulator
{
	class ActionHub;
	class ProjectLock;
	struct AutosaveEntry;

	// Drives file.new, file.open, file.save, file.saveAs and file.close for one window (their ribbon actions get
	// handlers here) and adds the "Recent" action with its menu.
	// - A document-replacing step (new, open, close, closing the window) asks Save / Discard / Cancel while the
	//   project is not clean (message box "fileWorkflow.savePrompt").
	// - A resource path (":/examples/...") opens as an untitled copy: Save asks for a file.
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
	// The path dialogs go through a PathPrompt, so tests can answer them.
	class CIRCUIT_SIMULATOR_API FileWorkflow : public QObject
	{
		Q_OBJECT
	public:
		static constexpr int kRecentCount = 10;
		// Returns the chosen file, or an empty string for cancel. `save`: a save dialog, else an open dialog.
		using PathPrompt = std::function<QString(bool save, const QString& directory)>;

		FileWorkflow(QMainWindow& window, ProjectSession& session, ActionHub& hub);
		~FileWorkflow() override;

		// Each returns true when it was done; false when cancelled or failed (a failure was shown).
		bool newProject();
		bool open(const QString& path);
		bool openWithDialog();
		bool save();
		bool saveAs();
		bool saveAs(const QString& path);
		bool close();
		// The save prompt: true when the caller may replace the project (clean, saved, or discarded).
		bool maySave();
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
		QStringList recentFiles() const;
		QAction* recentAction() const { return m_recentAction; }
		QMenu* recentMenu() const { return m_recentMenu; }
		// The file's name; untitled: the root block's name or "Untitled"; empty without a project.
		QString documentName() const;
		QString title() const;

		void setPathPrompt(PathPrompt prompt) { m_pathPrompt = std::move(prompt); }

		// The folder of the application settings (AppSettingsStore::directory / setDirectory). Tests set a temporary one.
		static void setSettingsDirectory(const QString& directory);
		static QString settingsDirectory();

	signals:
		// After new, open and close: the views show the new project.
		void projectReplaced();
		// A file command failed: `what` says what could not be done, `command` is its id (file.open, file.save, ...).
		void failed(const QString& what, const QString& command, const CommandResult& result);

	protected:
		// The window's close event: the save prompt; the lock goes when the window closes.
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		bool replace(const QString& id, const QVariantMap& arguments, std::unique_ptr<ProjectLock> lock, bool readOnly);
		bool offerReadOnly(const QString& path, const ProjectLock& lock);
		// The lock for opening `file` (absolute): the current one when it is the same file, else a new one; a lock of
		// another live process asks (offerReadOnly). False when cancelled.
		bool lockFor(const QString& file, std::unique_ptr<ProjectLock>& lock, bool& readOnly);
		void setAutosaveMinutes(int minutes);
		void discardAutosave();
		void showError(const QString& what, const QString& command, const CommandResult& result);
		void addRecent(const QString& path);
		void fillRecentMenu();
		QString startDirectory() const;
		void updateTitle();
		void status(const QString& message);

		QMainWindow& m_window;
		ProjectSession& m_session;
		ActionHub& m_hub;
		std::unique_ptr<ProjectLock> m_lock;
		bool m_readOnly = false;
		QAction* m_recentAction = nullptr;
		QMenu* m_recentMenu = nullptr;
		PathPrompt m_pathPrompt;
		QTimer* m_autosaveTimer = nullptr;
		QUuid m_autosaved;	// the project whose autosave this window wrote; null while none
	};
}
