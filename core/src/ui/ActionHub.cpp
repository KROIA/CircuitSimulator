// @file ActionHub.cpp
// @brief ActionHub: the QActions of the registry, their enabled and checked state, menus and command icons.
#include "ui/ActionHub.h"
#include "ui/AppSettingsStore.h"
#include <QAction>
#include <QCoreApplication>
#include <QFile>
#include <QMenu>

// Q_INIT_RESOURCE must be used outside any namespace; a static library does not register its resources itself.
static void initCommandIcons()
{
	Q_INIT_RESOURCE(commandIcons);
}

namespace CircuitSimulator
{
	ActionHub::ActionHub(ProjectSession& session, QObject* parent)
		: QObject(parent)
		, m_session(session)
	{
		initCommandIcons();
		connect(&m_session, &ProjectSession::commandFinished, this, [this]() { refresh(); });
		connect(&m_session, &ProjectSession::documentChanged, this, [this]() { refresh(); });
		connect(&m_session, &ProjectSession::modeChanged, this, [this]() { refresh(); });
		connect(&m_session, &ProjectSession::selectionChanged, this, [this]() { refresh(); });
		// The shortcuts are application settings; a change applies to the actions at once.
		AppSettingsStore& settings = AppSettingsStore::instance();
		std::vector<AppSettingsStore::Command> commands;
		for (const CommandInfo& info : m_session.registry().all())
			if (!(info.flags & CommandFlag::Query))
				commands.push_back(shortcutSetting(info));
		settings.addCommands(commands);
		connect(&settings, &AppSettingsStore::shortcutChanged, this, [this](const QString& id) {
			const auto found = m_actions.find(id);
			if (found != m_actions.end())
				found->second->setShortcuts(AppSettingsStore::instance().shortcuts(id));	// a navigation command has a second key
		});
		actions();
	}

	ActionHub::~ActionHub() = default;

	QAction* ActionHub::action(const QString& id)
	{
		const auto found = m_actions.find(id);
		if (found != m_actions.end())
			return found->second;
		const CommandInfo* info = m_session.registry().info(id);
		if (!info)
			return nullptr;

		QAction* action = new QAction(iconFor(info), titleOf(*info), this);
		action->setObjectName(id);
		action->setToolTip(descriptionOf(*info));
		action->setStatusTip(action->toolTip());
		AppSettingsStore& settings = AppSettingsStore::instance();
		if (!(info->flags & CommandFlag::Query) && !settings.hasCommand(id))
			settings.addCommands({ shortcutSetting(*info) });	// registered after the hub
		if (settings.hasCommand(id))
			action->setShortcuts(settings.shortcuts(id));
		else
			action->setShortcut(info->defaultShortcut);
		connect(action, &QAction::triggered, this, [this, id](bool checked) { trigger(id, checked); });
		m_actions.emplace(id, action);
		refresh(id, action);
		return action;
	}

	QList<QAction*> ActionHub::actions()
	{
		QList<QAction*> list;
		for (const CommandInfo& info : m_session.registry().all())
			list.append(action(info.id));
		return list;
	}

	void ActionHub::setHandler(const QString& id, Handler handler)
	{
		m_handlers[id] = std::move(handler);
	}

	bool ActionHub::hasHandler(const QString& id) const
	{
		const auto handler = m_handlers.find(id);
		return handler != m_handlers.end() && handler->second;
	}

	void ActionHub::setEnabledCondition(const QString& id, Condition condition)
	{
		m_conditions[id] = std::move(condition);
		if (QAction* known = action(id))
			refresh(id, known);
	}

	void ActionHub::setCheckedState(const QString& id, Condition checked)
	{
		m_checked[id] = std::move(checked);
		if (QAction* known = action(id))
		{
			known->setCheckable(true);
			refresh(id, known);
		}
	}

	bool ActionHub::isEnabled(const QString& id) const
	{
		if (!m_session.isEnabled(id))
			return false;
		const auto condition = m_conditions.find(id);
		return condition == m_conditions.end() || !condition->second || condition->second();
	}

	CommandResult ActionHub::run(const QString& id, const QVariantMap& arguments)
	{
		const CommandResult result = m_session.run(id, arguments);
		if (!result.ok)
			emit commandFailed(id, result);
		else
			emit commandSucceeded(id, arguments, result);
		return result;
	}

	QMenu* ActionHub::createMenu(const QStringList& ids, QWidget* parent)
	{
		QMenu* menu = new QMenu(parent);
		bool separatorPending = false;
		for (const QString& id : ids)
		{
			if (id == QLatin1String("-"))
			{
				separatorPending = !menu->actions().isEmpty();
				continue;
			}
			QAction* known = action(id);
			if (!known)
				continue;
			if (separatorPending)
				menu->addSeparator();
			separatorPending = false;
			menu->addAction(known);
		}
		return menu;
	}

	AppSettingsStore::Command ActionHub::shortcutSetting(const CommandInfo& info)
	{
		return { info.id, titleOf(info), info.defaultShortcut,
				 info.flags & (CommandFlag::EditMode | CommandFlag::SimulationMode) };
	}

	QString ActionHub::titleOf(const CommandInfo& info)
	{
		return info.title.isEmpty() ? info.id : QCoreApplication::translate("Commands", info.title.toUtf8().constData());
	}

	QString ActionHub::descriptionOf(const CommandInfo& info)
	{
		return info.description.isEmpty() ? QString() : QCoreApplication::translate("Commands", info.description.toUtf8().constData());
	}

	QIcon ActionHub::iconFor(const CommandInfo* info)
	{
		return iconFor(info ? info->icon : QString());
	}

	QIcon ActionHub::iconFor(const QString& resourcePath)
	{
		initCommandIcons();
		return QIcon(!resourcePath.isEmpty() && QFile::exists(resourcePath) ? resourcePath : genericIconPath());
	}

	QString ActionHub::genericIconPath()
	{
		return QStringLiteral(":/icons/commands/generic.svg");
	}

	void ActionHub::refresh()
	{
		for (const auto& [id, known] : m_actions)
			refresh(id, known);
	}

	void ActionHub::trigger(const QString& id, bool checked)
	{
		if (id != QLatin1String("view.commandPalette"))
		{
			m_recent.removeAll(id);
			m_recent.prepend(id);
			while (m_recent.size() > kMaxRecentCommands)
				m_recent.removeLast();
		}
		const auto handler = m_handlers.find(id);
		if (handler != m_handlers.end() && handler->second)
			handler->second(checked);
		else
			run(id);
		refresh();	// also when a handler ran no command (a dialog was cancelled, a checked state to restore)
	}

	void ActionHub::refresh(const QString& id, QAction* action)
	{
		action->setEnabled(isEnabled(id));
		const auto checked = m_checked.find(id);
		if (checked != m_checked.end() && checked->second)
			action->setChecked(checked->second());
	}
}
