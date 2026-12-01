// @file WindowFeedback.cpp
// @brief WindowFeedback: failures, lock refusals, Check and unreadable libraries in the status bar and the Messages panel.
#include "ui/WindowFeedback.h"
#include "commands/ProjectSession.h"
#include "ui/ActionHub.h"
#include "ui/MessagesPanel.h"
#include <QAction>
#include <QMainWindow>
#include <QStatusBar>
#include <utility>

namespace CircuitSimulator
{
	WindowFeedback::WindowFeedback(QMainWindow& window, ProjectSession& session, MessagesPanel& messages, std::function<void()> showMessages)
		: m_window(window)
		, m_session(session)
		, m_messages(messages)
		, m_showMessages(std::move(showMessages))
	{
	}

	void WindowFeedback::setActionHub(ActionHub* hub)
	{
		m_hub = hub;
	}

	void WindowFeedback::showFailure(const QString& what, const QString& command, const CommandResult& result)
	{
		m_messages.addFailure(command, result);
		const QString first = result.diagnostics.empty() ? QString() : MessagesPanel::messageText(result.diagnostics.front());
		m_window.statusBar()->showMessage(first.isEmpty() ? what : what + QStringLiteral(": ") + first, kMessageTimeout);
	}

	void WindowFeedback::showLockRefusal(const Diagnostic& diagnostic)
	{
		CommandResult result;
		result.ok = false;
		result.diagnostics.push_back(diagnostic);
		const QString id = QStringLiteral("view.open");
		QAction* open = m_hub ? m_hub->action(id) : nullptr;
		showFailure(tr("%1 failed").arg(open ? open->text() : id), id, result);
	}

	void WindowFeedback::check()
	{
		const CommandResult result = m_hub->run(QStringLiteral("erc.run"), { { QStringLiteral("scope"), QStringLiteral("project") } });
		if (!result.ok)
			return;
		m_messages.setCheckResults(result.diagnostics, m_session.context().project.root);	// the whole project, from its root (T-108)
		if (result.diagnostics.empty())
			m_window.statusBar()->showMessage(tr("Check: no problems found."), kMessageTimeout);
		else
		{
			m_window.statusBar()->showMessage(tr("Check: %n problem(s).", nullptr, int(result.diagnostics.size())), kMessageTimeout);
			m_showMessages();
		}
	}

	void WindowFeedback::commandFailed(const QString& id, const CommandResult& result)
	{
		QAction* failed = m_hub ? m_hub->action(id) : nullptr;
		showFailure(tr("%1 failed").arg(failed ? failed->text() : id), id, result);
		if (id == QLatin1String("sim.start"))
			m_showMessages();	// compile errors keep the project in edit mode (D1)
	}

	void WindowFeedback::reportUnreadable(const std::vector<Diagnostic>& diagnostics)
	{
		if (diagnostics.empty())
			return;
		CommandResult result;
		result.ok = false;
		result.diagnostics = diagnostics;
		m_messages.addFailure(QString(), result);
	}
}
