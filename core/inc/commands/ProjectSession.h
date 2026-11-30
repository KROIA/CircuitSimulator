// @file ProjectSession.h
// @brief One open project for a front end (05-editor-architecture sections 3 and 6, 03 section 8): the command
// context, the undo stack, the mode and the runner's frames forwarded to the session's thread.
#pragma once

#include "commands/CommandRegistry.h"
#include <QList>
#include <QObject>
#include <QUndoStack>
#include <QUuid>
#include <memory>

namespace CircuitSimulator
{
	struct FrameRelay;

	// Owns the CommandContext and a QUndoStack and runs every command through its registry (the standard commands
	// plus edit.undo and edit.redo). A ChangesDocument command whose result carries DefinitionChanges or a
	// ProjectChange becomes one undo step with them and the location before it (block, sheet, instance path);
	// edit.undo and edit.redo swap the snapshots back (undo removes added definitions and puts removed ones back, redo
	// does the reverse) and make that location current (a block that no longer exists: the root). file.open, file.new and
	// file.close clear the stack (clean again); file.save and file.saveAs mark it clean. Undo and redo keep a
	// definition's revision (T-069: it belongs to the last save) unless the step itself changed it. edit.undo and edit.redo are edit-mode commands, so undo is refused
	// (command.disabled) while simulating.
	// Frames: the runner's listener posts a queued call to the session's thread, at most one at a time; it emits
	// framePublished with the latest frame. A new runner gets one such call at once, so a view sees the start frame
	// (and a threaded run's first frames, published before the listener was set) without waiting for a step. A call
	// still queued when sim.stop (or file.open) drops the runner is discarded.
	// Replay (T-204): after every command and before every framePublished the session checks the expectations of the
	// context's replay that are due (checkReplay), so receivers find their results in context().replay. sim.replay
	// without `threaded` gets the session's threaded option like sim.start; a command that replaces the runner while
	// simulating (sim.replay {restart}) emits modeChanged(false) and modeChanged(true), as a stop and a start would.
	class CIRCUIT_SIMULATOR_API ProjectSession : public QObject
	{
		Q_OBJECT
	public:
		static constexpr int defaultUndoLimit = 200;

		explicit ProjectSession(QObject* parent = nullptr);
		~ProjectSession() override;

		// Front ends add their own commands (view, tools) to the same registry.
		CommandRegistry& registry() { return m_registry; }
		const CommandRegistry& registry() const { return m_registry; }
		const CommandContext& context() const { return m_context; }
		bool isEnabled(const QString& id) const { return m_registry.isEnabled(id, m_context); }

		// Set by the focused view before running a command (05 section 2). Emits selectionChanged.
		void setSelection(const std::vector<Id>& selection)
		{
			m_context.selection = selection;
			emit selectionChanged();
		}
		void setCursor(const QPoint& cursor) { m_context.cursor = cursor; }
		// Set by the focused view when it becomes the focused one (05 section 5): the block, sheet and instance path it
		// shows. Emits nothing (locationChanged is for moves the session makes itself).
		void setLocation(const QUuid& block, Id sheet, const InstancePath& path = {})
		{
			m_context.block = block;
			m_context.sheet = sheet;
			m_context.instancePath = path;
		}
		// A library source edit.place embeds missing definitions from (searched in the order added).
		void addLibrary(const Project& library) { m_context.libraries.push_back(library); }
		// Replaces all library sources (the component browser's user libraries follow the settings, T-083).
		void setLibraries(std::vector<Project> libraries) { m_context.libraries = std::move(libraries); }

		// Runs a command on the context. sim.start without `threaded` gets the session's threaded option.
		CommandResult run(const QString& id, const QVariantMap& arguments = {});

		// Passed to sim.start: true in the app (worker thread), false in tests and the CLI (default).
		void setThreaded(bool threaded) { m_threaded = threaded; }
		bool threaded() const { return m_threaded; }

		// Number of undo steps kept (0 = unlimited). QUndoStack only takes a new limit while it is empty, so a limit
		// set while it has steps applies when it is next cleared (file.open).
		void setUndoLimit(int limit);
		int undoLimit() const { return m_undoLimit; }
		// One undo step for several commands (T-137, T-138: an interactive move with turns, a paste placed with the mouse):
		// the edits committed between beginUndoGroup and endUndoGroup become one step with the text `label`; undo takes
		// them back in reverse order. Groups do not nest (a second begin is ignored). A group without a committed edit adds
		// no step. Each command still emits documentChanged.
		void beginUndoGroup(const QString& label);
		void endUndoGroup();
		bool inUndoGroup() const { return m_group != nullptr; }

		// Read-only: count, index, clean index, step texts (the command ids).
		const QUndoStack& undoStack() const { return m_undoStack; }
		bool isClean() const { return m_undoStack.isClean(); }
		// The document no longer equals the saved one, without an undo step (a recovered autosave): emits
		// cleanChanged(false) when it was clean. Undo cannot make it clean again; a save does.
		void markModified() { m_undoStack.resetClean(); }
		// The Scope panel's lanes and window as saved with the project (T-174). Like a view setting this is no undo
		// step; a change makes the document modified (I-041, markModified), so the next save writes it. An equal
		// Scope changes nothing.
		void setScope(const ProjectScope& scope)
		{
			if (scope == m_context.project.scope)
				return;
			m_context.project.scope = scope;
			markModified();
		}

	signals:
		// After a committed edit, undo or redo: the definitions whose content changed. After file.open, file.new and
		// file.close: all of them (none after file.close).
		// Empty for a change of the project only (properties, settings): views redraw all of it.
		void documentChanged(const QList<QUuid>& definitions);
		// After every run, whatever its result (front ends refresh their enabled states).
		void commandFinished(const QString& id, bool ok);
		// setSelection was called, or a command changed the selection (file.open, edit.delete, undo, redo).
		void selectionChanged();
		void modeChanged(bool simulating);
		// The document equals the saved one (file.save, file.saveAs, file.open, file.new, file.close, or undo back to
		// the saved step).
		void cleanChanged(bool clean);
		// On the session's thread; coalesced, so `frame` is the latest one, not every one.
		void framePublished(const std::shared_ptr<const Frame>& frame);
		// The current location (context block, sheet, instance path): after every view.open, edit.undo and edit.redo
		// that succeeded, and after any other command that moved it (file.open, sheet.delete of the current sheet,
		// definition.delete of the current block, ...).
		void locationChanged(const QUuid& block, Id sheet, const InstancePath& path);

	private:
		friend class EditStep;
		// Puts one snapshot of each change back (undo: `before`, redo: `after`), removes (undo) or adds (redo) the
		// project's added definitions and the reverse for its removed ones, makes (block, sheet, path) current and
		// drops selected ids the block no longer has.
		void apply(const std::vector<DefinitionChange>& changes, const ProjectChange& project, bool undo, const QUuid& block, Id sheet,
				   const InstancePath& path);
		void addUndoCommands();
		void watchRunner();
		void deliverFrame(const std::shared_ptr<FrameRelay>& relay);

		CommandRegistry m_registry;
		CommandContext m_context;
		QUndoStack m_undoStack;
		int m_undoLimit = defaultUndoLimit;
		bool m_threaded = false;
		std::unique_ptr<QUndoCommand> m_group;	// open undo group (beginUndoGroup)
		std::shared_ptr<FrameRelay> m_relay;	// of the current runner; null while editing
	};

	// The block reached by walking the block instances `path` down from the block `from`; null when an id is not a
	// block instance of the block it is looked up in. An empty path gives `from`.
	CIRCUIT_SIMULATOR_API QUuid blockAtPath(const Project& project, const QUuid& from, const InstancePath& path);

	// Per-instance live view (T-070, 03 section 6): the path in the running model's frames of `block` shown at `path`
	// (block instances from the project's root, as CommandContext::instancePath). nullopt while not simulating, and
	// when the view shows no instance of the simulated tree (a definition opened without an instance). With a block
	// simulated standalone (sim.start {root}), the part of `path` below an instance of that block counts, and the
	// simulated block itself has the empty path whatever `path` is.
	CIRCUIT_SIMULATOR_API std::optional<InstancePath> livePath(const CommandContext& context, const QUuid& block, const InstancePath& path);
}
