// @file ActionHub.h
// @brief The QAction hub of the registry (05-editor-architecture, section 10): one QAction per command with its
// translated title, shortcut and icon; ribbon buttons, context menus and shortcuts all use these actions.
#pragma once

#include "commands/ProjectSession.h"
#include "ui/AppSettingsStore.h"
#include <QIcon>
#include <QObject>
#include <QStringList>
#include <functional>
#include <map>

class QAction;
class QMenu;
class QWidget;

namespace CircuitSimulator
{
	// Owns one QAction per command of the session's registry (created on first use, so commands registered later get
	// one too). An action's object name is the command id; text is the command's title through tr(), tooltip and
	// status tip its description, icon from iconFor(). The shortcut is the command's setting in AppSettingsStore (default:
	// the registry's default shortcut; queries keep it and have no setting; a navigation command also has its second key, T-094):
	// the hub registers its commands there and follows a changed
	// shortcut at once.
	// Enabled state = the registry's enabled check AND an optional UI condition (setEnabledCondition). It refreshes
	// after every command (ProjectSession::commandFinished), on documentChanged (also the empty list of a
	// project-level undo), on a mode change and on a selection change; refresh() does it by hand.
	// A trigger runs the command without arguments through the session (it acts on the selection), unless a handler
	// is set (a dialog first, a checked state as argument). A failed run is reported with commandFailed.
	class CIRCUIT_SIMULATOR_API ActionHub : public QObject
	{
		Q_OBJECT
	public:
		using Handler = std::function<void(bool checked)>;
		using Condition = std::function<bool()>;

		explicit ActionHub(ProjectSession& session, QObject* parent = nullptr);
		~ActionHub() override;

		ProjectSession& session() const { return m_session; }

		// The action of a registry command; null for an unknown id.
		QAction* action(const QString& id);
		// The actions of all registry commands, sorted by id.
		QList<QAction*> actions();

		// What a trigger does instead of running the command without arguments.
		void setHandler(const QString& id, Handler handler);
		// Whether a trigger of `id` goes to a handler (it supplies what the command needs, e.g. through a dialog).
		bool hasHandler(const QString& id) const;
		// An extra condition for the enabled state (selection not empty, paused, ...).
		void setEnabledCondition(const QString& id, Condition condition);
		// Makes the action checkable; its checked state follows `checked` at each refresh.
		void setCheckedState(const QString& id, Condition checked);

		// The registry's check and the UI condition.
		bool isEnabled(const QString& id) const;
		// Runs a command through the session; a failure is emitted as commandFailed.
		CommandResult run(const QString& id, const QVariantMap& arguments = {});

		// A menu with the actions of `ids` in this order; "-" is a separator, an unknown id is left out, and so are
		// leading, trailing and doubled separators. Disabled actions are shown disabled. The caller owns the menu.
		QMenu* createMenu(const QStringList& ids, QWidget* parent = nullptr);

		// The command's icon file (CommandInfo::icon, :/icons/commands/<id>.svg); the generic icon when the
		// command names none or the file does not exist.
		static QIcon iconFor(const CommandInfo* info);
		static QIcon iconFor(const QString& resourcePath);
		static QString genericIconPath();
		// The command's title (its id when it has none) and description in the interface language. The registry holds
		// English source texts marked with QT_TRANSLATE_NOOP("Commands", ...); they are translated in that context.
		static QString titleOf(const CommandInfo& info);
		static QString descriptionOf(const CommandInfo& info);

		// The commands triggered through their actions (ribbon, shortcut, menu, command palette; T-207), newest first,
		// each once, at most kMaxRecentCommands; view.commandPalette itself is not kept. The command palette lists them
		// first. Kept for the hub's lifetime.
		static constexpr int kMaxRecentCommands = 8;
		const QStringList& recentCommands() const { return m_recent; }

	public slots:
		// Sets the enabled and checked state of every action.
		void refresh();

	signals:
		void commandFailed(const QString& id, const CommandResult& result);
		// A run through run() succeeded (the library panel's recently used parts follow edit.place, T-044).
		void commandSucceeded(const QString& id, const QVariantMap& arguments, const CommandResult& result);

	private:
		static AppSettingsStore::Command shortcutSetting(const CommandInfo& info);
		void trigger(const QString& id, bool checked);
		void refresh(const QString& id, QAction* action);

		ProjectSession& m_session;
		std::map<QString, QAction*> m_actions;
		std::map<QString, Handler> m_handlers;
		std::map<QString, Condition> m_conditions;
		std::map<QString, Condition> m_checked;
		QStringList m_recent;
	};
}
