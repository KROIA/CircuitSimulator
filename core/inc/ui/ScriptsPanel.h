// @file ScriptsPanel.h
// @brief The Scripts panel (T-206; 06-ui-layout section 2, Tools > Automation; D-065 Q11/Q12): the ScriptHost script
// editor in a bottom dock, running macros on the user's session, one undo step per run.
#pragma once

#include "commands/ProjectSession.h"
#include <QJsonObject>
#include <QString>
#include <QWidget>

class QLabel;
class QPlainTextEdit;

namespace ScriptHost
{
	class ScriptEngine;
	class ScriptEditorDialog;
}

namespace CircuitSimulator
{
	// A macro editor on the user's session (Q11: macros run on the user's document, on the GUI thread; the script itself
	// runs on ScriptHost's script thread and its method calls come back to the GUI thread, so the window stays
	// responsive). It owns a ScriptHost::ScriptEngine with one method per registry command (installScriptMethods,
	// ScriptFrontEnd.h), every group enabled (Q12: the user's macros have the files group too), at most one run at a time
	// and ScenarioLimits::defaultMaxCalls calls. Methods that open a modal window or block the GUI thread are locked off:
	// dialog.*, help.about, test.run and test.runAll (the Tests panel runs tests on a worker thread).
	// The editor is ScriptHost's ScriptEditorDialog embedded as a widget (its object names
	// scripthost_scriptEditor*): code with line numbers and highlighting, Check (syntax and method check, the error line
	// marked), Run, Dry run, Debug and Stop, the output and the calls of the run, and the reference of the methods a
	// script can call. Its name, description and parameter rows and its Save (library) and Close buttons are hidden; Esc
	// does not close it. The output tabs get a third tab "API" ("scripts.api": ScriptEngine::apiDefinition, the
	// TypeScript declarations of every enabled method).
	// One run is one undo step "Run Script" (ProjectSession::beginUndoGroup from runStarted to runFinished); a script
	// that runs file.open, file.new, file.close, edit.undo or edit.redo closes the step before that command and opens a
	// new one after it. A failed command throws in the script (its diagnostic lines; the script stops there unless it
	// catches it).
	// Above the editor: Open... ("scripts.open", a .js file), Save ("scripts.save", to the opened file, else Save As),
	// Save As... ("scripts.saveAs") and the file name ("scripts.file"). The ScriptHost user settings (the methods the user
	// switched off) are applied from AppSettingsStore::scriptSettings when the methods are installed.
	class CIRCUIT_SIMULATOR_API ScriptsPanel : public QWidget
	{
		Q_OBJECT
	public:
		explicit ScriptsPanel(ProjectSession& session, QWidget* parent = nullptr);
		~ScriptsPanel() override;

		ScriptHost::ScriptEngine& engine() const { return *m_engine; }
		ScriptHost::ScriptEditorDialog& editor() const { return *m_editor; }

		// (Re)registers one method per command of the session's registry (the window registers its commands after the
		// panel is made), locks the methods named above off and applies the saved user settings.
		void installMethods();

		QString code() const;
		void setCode(const QString& code);
		// The opened file; empty for an unsaved script.
		QString path() const { return m_path; }
		// Reads a .js file into the editor; false (with a message in the status line) when it cannot be read.
		bool openFile(const QString& path);
		// Writes the editor's code to `path` (UTF-8) and makes it the opened file; false when it cannot be written.
		bool saveFile(const QString& path);

		// Starts the editor's code as a macro (the editor's Run); false when it could not start.
		bool run();
		// Stops the running macro.
		void stop();
		bool isRunning() const;

	signals:
		// A macro run ended: ScriptEngine's result ({"status": "ok" | "error", "phase", "line", "message", ...}).
		void finished(const QJsonObject& result);

	private:
		void openDialog();
		void saveDialog(bool ask);
		void setPath(const QString& path);
		void fillApi();
		CommandResult runCommand(const QString& id, const QVariantMap& arguments);

		ProjectSession& m_session;
		ScriptHost::ScriptEngine* m_engine = nullptr;
		ScriptHost::ScriptEditorDialog* m_editor = nullptr;
		QPlainTextEdit* m_api = nullptr;
		QLabel* m_file = nullptr;
		QString m_path;
		bool m_inGroup = false;		// this panel opened the session's undo group of the running macro
	};
}
