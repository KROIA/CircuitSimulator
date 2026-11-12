// @file FileWorkflow.h
// @brief The file workflows of the main window (06-ui-layout section 1, 04-file-format sections 4 and 7, I1): new,
// open, save, save as, close, recent files, the save prompt, the lock file and the window title.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ProjectSession.h"
#include <QObject>
#include <QStringList>
#include <functional>
#include <memory>

class QAction;
class QMainWindow;
class QMenu;

namespace CircuitSimulator
{
	class ActionHub;
	class ProjectLock;
	class RecentFilesSettings;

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
	// - Opened and saved-as files go to the front of the recent files (kRecentCount, application settings file
	//   `recentFiles.json` in settingsDirectory()); the menu "menu.file.openRecent" holds one action per file,
	//   named "file.recent.<n>".
	// - The window title: the file's name (untitled: the root block's name, or "Untitled"), "*" while not clean,
	//   "(read-only)", then the application name.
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

		// Folder of the application settings file; default: the application's data folder. Tests set a temporary one.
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
		std::unique_ptr<RecentFilesSettings> m_recent;
		bool m_readOnly = false;
		QAction* m_recentAction = nullptr;
		QMenu* m_recentMenu = nullptr;
		PathPrompt m_pathPrompt;
	};
}
