// @file ProjectSession.cpp
// @brief ProjectSession: commands through the registry, undo steps from DefinitionChanges, frames to the session thread.
#include "commands/ProjectSession.h"
#include "commands/StimulusFile.h"
#include <QUndoCommand>
#include <algorithm>
#include <atomic>

namespace CircuitSimulator
{
	// Per runner: whether a frame call is queued. A queued call whose relay is no longer the session's (the runner
	// was dropped) does nothing.
	struct FrameRelay
	{
		std::atomic<bool> pending{ false };
	};

	// One undo step: the snapshots of one committed edit and where it happened. The edit is already applied when it
	// is pushed, so the first redo (QUndoStack::push calls it) does nothing.
	class EditStep : public QUndoCommand
	{
	public:
		EditStep(ProjectSession& session, const QString& label, std::vector<DefinitionChange> changes, ProjectChange project, const QUuid& block,
				 Id sheet, InstancePath path, QUndoCommand* group = nullptr)
			: QUndoCommand(label, group)
			, m_session(session)
			, m_changes(std::move(changes))
			, m_project(std::move(project))
			, m_block(block)
			, m_sheet(sheet)
			, m_path(std::move(path))
		{}

		void undo() override { m_session.apply(m_changes, m_project, true, m_block, m_sheet, m_path); }
		void redo() override
		{
			if (m_pushed)
				m_session.apply(m_changes, m_project, false, m_block, m_sheet, m_path);
			m_pushed = true;
		}

	private:
		ProjectSession& m_session;
		std::vector<DefinitionChange> m_changes;
		ProjectChange m_project;
		QUuid m_block;
		Id m_sheet;
		InstancePath m_path;
		bool m_pushed = false;
	};

	ProjectSession::ProjectSession(QObject* parent)
		: QObject(parent)
	{
		addStandardCommands(m_registry);
		addUndoCommands();
		m_undoStack.setUndoLimit(m_undoLimit);
		connect(&m_undoStack, &QUndoStack::cleanChanged, this, &ProjectSession::cleanChanged);
	}

	ProjectSession::~ProjectSession()
	{
		// Joins the worker before the session goes, so the listener never runs on a dead session.
		m_context.runner.reset();
	}

	CommandResult ProjectSession::run(const QString& id, const QVariantMap& arguments)
	{
		QVariantMap args = arguments;
		// sim.replay starts the run too when editing (T-204).
		if ((id == QLatin1String("sim.start") || id == QLatin1String("sim.replay")) && !args.contains(QStringLiteral("threaded")))
			args.insert(QStringLiteral("threaded"), m_threaded);

		const bool wasSimulating = m_context.simulating();
		const unsigned long long runBefore = m_context.runId;	// a new runner may reuse the old address (restart)
		const QUuid block = m_context.block;
		const Id sheet = m_context.sheet;
		const InstancePath path = m_context.instancePath;
		const std::vector<Id> selection = m_context.selection;

		CommandResult result = m_registry.run(id, m_context, args);

		if (m_context.runId != runBefore || m_context.simulating() != wasSimulating)
			watchRunner();
		// Commands that replace the document start a new history (file.open, file.new, file.close).
		if (result.ok && (id == QLatin1String("file.open") || id == QLatin1String("file.new") || id == QLatin1String("file.close")))
		{
			m_undoStack.clear();
			m_undoStack.setUndoLimit(m_undoLimit);
			QList<QUuid> all;
			for (const auto& entry : m_context.project.definitions())
				all.append(entry.first);
			emit documentChanged(all);
		}
		else if (result.ok && (id == QLatin1String("file.save") || id == QLatin1String("file.saveAs")))
			m_undoStack.setClean();
		else if (result.ok && (!result.changes.empty() || !result.project.empty()))
		{
			QList<QUuid> changed;
			for (const DefinitionChange& change : result.changes)
				changed.append(change.after.id());
			for (const Definition& added : result.project.added)
				changed.append(added.id());
			for (const Definition& removed : result.project.removed)
				changed.append(removed.id());
			if (m_group)	// a child of the open group; pushed with it (endUndoGroup)
				new EditStep(*this, id, std::move(result.changes), std::move(result.project), block, sheet, path, m_group.get());
			else
				m_undoStack.push(new EditStep(*this, id, std::move(result.changes), std::move(result.project), block, sheet, path));
			result.changes.clear();
			result.project = {};
			emit documentChanged(changed);
		}
		checkReplay(m_context);	// T-204: the replay's expectations due now, before the receivers read them
		if (m_context.simulating() != wasSimulating)
			emit modeChanged(m_context.simulating());
		else if (wasSimulating && m_context.simulating() && m_context.runId != runBefore)
		{
			// A new run without leaving simulation mode (sim.replay {restart}): the views start over as after a stop
			// and a start.
			emit modeChanged(false);
			emit modeChanged(true);
		}
		if (m_context.selection != selection)	// file.open, edit.delete, undo and redo drop ids
			emit selectionChanged();
		const bool navigated = result.ok && (id == QLatin1String("view.open") || id == QLatin1String("edit.undo") || id == QLatin1String("edit.redo"));
		if (navigated || m_context.block != block || m_context.sheet != sheet || m_context.instancePath != path)
			emit locationChanged(m_context.block, m_context.sheet, m_context.instancePath);
		emit commandFinished(id, result.ok);
		return result;
	}

	void ProjectSession::beginUndoGroup(const QString& label)
	{
		if (!m_group)
			m_group = std::make_unique<QUndoCommand>(label);
	}

	void ProjectSession::endUndoGroup()
	{
		std::unique_ptr<QUndoCommand> group = std::move(m_group);
		if (group && group->childCount() > 0)
			m_undoStack.push(group.release());	// its first redo redoes the children, which skip their first one
	}

	void ProjectSession::setUndoLimit(int limit)
	{
		m_undoLimit = limit;
		if (m_undoStack.count() == 0)
			m_undoStack.setUndoLimit(limit);
	}

	void ProjectSession::apply(const std::vector<DefinitionChange>& changes, const ProjectChange& project, bool undo, const QUuid& block, Id sheet,
							   const InstancePath& path)
	{
		QList<QUuid> changed;
		// Redo adds the definitions before the changes that place them; undo removes them after. Removed definitions
		// the other way round: undo puts them back first, redo removes them last.
		for (const Definition& definition : undo ? project.removed : project.added)
			m_context.project.addDefinition(definition);
		for (const DefinitionChange& change : changes)
		{
			const Definition& snapshot = undo ? change.before : change.after;
			if (Definition* definition = m_context.project.definition(snapshot.id()))
			{
				// The revision belongs to the last save (T-069), unless the edit itself changed it.
				const int revision = definition->revision;
				*definition = snapshot;
				if (change.before.revision == change.after.revision)
					definition->revision = revision;
			}
			changed.append(snapshot.id());
		}
		for (const Definition& definition : undo ? project.added : project.removed)
			m_context.project.removeDefinition(definition.id());
		for (const Definition& added : project.added)
			changed.append(added.id());
		for (const Definition& removed : project.removed)
			changed.append(removed.id());
		if (project.properties)
		{
			const QDateTime modified = m_context.project.properties.modified;	// belongs to the last save, not to the edit
			m_context.project.properties = undo ? project.properties->before : project.properties->after;
			m_context.project.properties.modified = modified;
		}
		if (project.settings)
			m_context.project.settings = undo ? project.settings->before : project.settings->after;
		if (project.busTypes)
			m_context.project.busTypes = undo ? project.busTypes->before : project.busTypes->after;
		if (project.scopeAlias)
		{
			const ScopeTrace& snapshot = undo ? project.scopeAlias->before : project.scopeAlias->after;
			for (ScopeTrace& trace : m_context.project.scope.traces)
				if (trace.sameSignal(snapshot))
					trace.alias = snapshot.alias;
		}
		m_context.block = block;
		m_context.sheet = sheet;
		m_context.instancePath = path;
		const Definition* current = m_context.project.definition(block);
		if (!current)	// redo of a definition.delete made while it was current
		{
			m_context.block = m_context.project.root;
			m_context.instancePath.clear();
			current = m_context.project.definition(m_context.block);
		}
		if (current && !current->sheet(m_context.sheet))
			m_context.sheet = current->sheets().empty() ? 0 : current->sheets().front().id();
		std::vector<Id>& selection = m_context.selection;
		selection.erase(std::remove_if(selection.begin(), selection.end(),
									   [current](Id id) { return !current || (!current->instance(id) && !current->wire(id)); }),
						selection.end());
		emit documentChanged(changed);
	}

	void ProjectSession::addUndoCommands()
	{
		const unsigned flags = CommandFlag::EditMode | CommandFlag::ChangesDocument;
		m_registry.add({ QStringLiteral("edit.undo"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Undoes the last edit; its block and sheet become current.")), {}, flags,
						 QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Undo")), QKeySequence(Qt::CTRL | Qt::Key_Z), QStringLiteral(":/icons/commands/edit.undo.svg") },
					   [this](const CommandContext&) { return m_undoStack.canUndo(); },
					   [this](CommandContext&, const QVariantMap&) {
						   m_undoStack.undo();
						   return CommandResult();
					   });
		m_registry.add({ QStringLiteral("edit.redo"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Redoes the last undone edit; its block and sheet become current.")), {}, flags,
						 QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Redo")), QKeySequence(Qt::CTRL | Qt::Key_Y), QStringLiteral(":/icons/commands/edit.redo.svg") },
					   [this](const CommandContext&) { return m_undoStack.canRedo(); },
					   [this](CommandContext&, const QVariantMap&) {
						   m_undoStack.redo();
						   return CommandResult();
					   });
	}

	void ProjectSession::watchRunner()
	{
		m_relay.reset();	// a call still queued for the old runner finds a different relay and does nothing
		if (!m_context.runner)
			return;
		auto relay = std::make_shared<FrameRelay>();
		m_relay = relay;
		// Runs on the simulation's thread. The runner (and so this listener) dies before the session does.
		auto queue = [this, relay]() {
			if (!relay->pending.exchange(true))
				QMetaObject::invokeMethod(this, [this, relay]() { deliverFrame(relay); }, Qt::QueuedConnection);
		};
		m_context.runner->setListener([queue](const std::shared_ptr<const Frame>&) { queue(); });
		// sim.start may have started a threaded run before the listener was set, so frames published until now
		// were not seen: queue one delivery of the latest frame (the start frame when nothing ran yet).
		queue();
	}

	void ProjectSession::deliverFrame(const std::shared_ptr<FrameRelay>& relay)
	{
		CS_COMMAND_PROFILING_FUNCTION(CS_COLOR_STAGE_1);	// the GUI thread's share of a frame: every framePublished receiver
		if (relay != m_relay || !m_context.runner)
			return;
		relay->pending = false;	// before reading the frame: a newer one queues the next call
		const std::shared_ptr<const Frame> frame = m_context.runner->frame();
		checkReplay(m_context);	// T-204: up to this frame (or a newer one; the traces hold the values at their times)
		emit framePublished(frame);
	}

	QUuid blockAtPath(const Project& project, const QUuid& from, const InstancePath& path)
	{
		QUuid at = from;
		for (Id id : path)
		{
			const Definition* block = project.definition(at);
			const Instance* instance = block ? block->instance(id) : nullptr;
			const Definition* inner = instance ? project.definitionOf(*instance) : nullptr;
			if (!inner || inner->kind() != Definition::Kind::Block)
				return QUuid();
			at = inner->id();
		}
		return at;
	}

	std::optional<InstancePath> livePath(const CommandContext& context, const QUuid& block, const InstancePath& path)
	{
		if (!context.simulating() || block.isNull())
			return std::nullopt;
		const Project& project = context.project;
		const QUuid root = context.simulationRoot.isNull() ? project.root : context.simulationRoot;
		// The first k instances lead from the project's root to an instance of the simulated block, the rest on to `block`.
		for (std::size_t k = 0; k <= path.size(); ++k)
		{
			const InstancePath head(path.begin(), path.begin() + std::ptrdiff_t(k));
			if (blockAtPath(project, project.root, head) != root)
				continue;
			const InstancePath tail(path.begin() + std::ptrdiff_t(k), path.end());
			if (blockAtPath(project, root, tail) == block)
				return tail;
		}
		if (block == root)
			return InstancePath();
		return std::nullopt;
	}
}
