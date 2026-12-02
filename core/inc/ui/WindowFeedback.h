// @file WindowFeedback.h
// @brief The main window's feedback (T-226): failed commands and file workflows, refused moves into locked blocks,
// Simulation > Check and unreadable library files, in the status bar and the Messages panel.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/CommandRegistry.h"
#include <QCoreApplication>
#include <QString>
#include <functional>
#include <vector>

class QMainWindow;

namespace CircuitSimulator
{
	class ActionHub;
	class MessagesPanel;
	class ProjectSession;

	// One path for every failure: a row in the Messages panel and "<what>: <first message>" in the window's status bar
	// for kMessageTimeout. `showMessages` shows the Messages panel (after a failed sim.start and a Check with findings).
	// Without an action hub (setActionHub) the command titles are the command ids.
	// Diagnostics go to the Messages panel: Simulation > Check (erc.run) and a failed start show it; failed commands
	// (ActionHub::commandFailed) and failed file workflows (FileWorkflow::failed, which also shows a message box) add
	// rows, through one path (showFailure).
	class CIRCUIT_SIMULATOR_API WindowFeedback
	{
		Q_DECLARE_TR_FUNCTIONS(CircuitSimulator::WindowFeedback)

	public:
		static constexpr int kMessageTimeout = 15000;	// ms a message stays in the status bar

		WindowFeedback(QMainWindow& window, ProjectSession& session, MessagesPanel& messages, std::function<void()> showMessages);

		void setActionHub(ActionHub* hub);
		// A row in the Messages panel; `what`, with the first diagnostic's text, in the status bar.
		void showFailure(const QString& what, const QString& command, const CommandResult& result);
		// A refused move into a locked block (T-085): as a failed view.open.
		void showLockRefusal(const Diagnostic& diagnostic);
		// Simulation > Check (erc.run on the whole project): the findings in the Messages panel, shown when there are any.
		void check();
		// A failed command (ActionHub::commandFailed): "<title> failed"; a failed sim.start shows the Messages panel.
		void commandFailed(const QString& id, const CommandResult& result);
		// Library files that fail to load (T-097): library.unreadable warnings in the Messages panel; none: nothing. Also
		// the info that saved Scope lanes are not shown (T-231, scope.unsupportedSignal).
		void reportUnreadable(const std::vector<Diagnostic>& diagnostics);

	private:
		QMainWindow& m_window;
		ProjectSession& m_session;
		MessagesPanel& m_messages;
		std::function<void()> m_showMessages;
		ActionHub* m_hub = nullptr;
	};
}
