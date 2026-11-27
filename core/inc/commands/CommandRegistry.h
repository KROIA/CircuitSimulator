// @file CommandRegistry.h
// @brief Command registry (05-editor-architecture, section 2): named commands and queries with typed arguments,
// flags, an enabled check and a result. One registry serves every front end (section 10): CLI and tests in M1.
#pragma once

#include "CircuitSimulator_base.h"
#include "edit/Transaction.h"
#include "model/Diagnostic.h"
#include "model/Project.h"
#include "simulation/Compile.h"
#include "simulation/SimulationRunner.h"
#include <QKeySequence>
#include <QPoint>
#include <QVariant>
#include <functional>
#include <map>
#include <memory>

namespace CircuitSimulator
{
	struct ReplayState;

	struct ArgumentInfo
	{
		enum class Type
		{
			Bool,
			Number,
			Text,		// also notation (`K1.output`) and definition ids
			Id,			// element id inside the current block
			Element,	// a device or instance of the current block: its id, or notation `K1`, `-k1`, `#17` (D-037)
			Value,		// bool, number or text (a parameter or signal value)
			Points,		// list of grid points: QPoint or [x, y]
			Binding,	// list of action sources: { kind: mouse|key|device, mode: hold|toggle, key }
			Elements,	// list of elements of the current block (ids, or instance notation as for Element), or one of them
			Point,		// one grid point: QPoint or [x, y]
			Records,	// list of objects (maps) with named fields, e.g. pin placements { port, side, offset }
			Record		// one object (map) with named fields, e.g. a shape { type, points } (T-099)
		};

		QString name;
		Type type = Type::Text;
		bool required = false;
		QString description;
	};

	namespace CommandFlag
	{
		constexpr unsigned ChangesDocument = 1;
		constexpr unsigned EditMode = 2;		// allowed while not simulating
		constexpr unsigned SimulationMode = 4;	// allowed while simulating
		constexpr unsigned Destructive = 8;		// the LLM asks first (I6)
		constexpr unsigned Query = 16;			// read-only, returns data
	}

	// Ids are stable strings: the GUI (M2), ScriptHost (M6) and the LLM (M7) bind to them.
	// Title and description are English source texts, marked for lupdate with QT_TRANSLATE_NOOP("Commands", ...);
	// the UI translates them in that context at display time (ActionHub::titleOf, descriptionOf).
	struct CommandInfo
	{
		QString id;				// "edit.place"
		QString description;	// English source text (tooltip in the UI)
		std::vector<ArgumentInfo> arguments;
		unsigned flags = 0;
		QString title;					// English source text of the menu/ribbon label; `ui` translates it
		QKeySequence defaultShortcut;	// empty: none
		QString icon;					// resource path; empty: none
	};

	// What commands act on. The CLI and tests set it through commands (file.open, sim.start); the UI from the
	// focused view (M2).
	// What file.save compares a definition with (T-069): its stamp and revision at the last load or save.
	struct SavedDefinition
	{
		quint64 stamp = 0;	// 0 = changed since (a recovered autosave that differs from the project's file)
		int revision = 1;
	};

	// One Pause When entry (sim.pauseWhen, T-182): a signal condition or any protection trip.
	struct PauseWhen
	{
		bool protectionTrip = false;	// any part signal `tripped` turns true; the fields below are unused then
		QString signal;					// notation, e.g. Q1.output
		SignalValue value = false;
		double tolerance = 0;

		bool operator==(const PauseWhen& other) const
		{
			return protectionTrip == other.protectionTrip && signal == other.signal && value == other.value && tolerance == other.tolerance;
		}
	};

	struct CommandContext
	{
		Project project;
		QString path;		// file of the project; empty = never saved
		// The format version `path` has on disk when file.open {older: loadOnly} migrated it in memory (T-095); 0 = current.
		// file.save over that file is refused with file.olderFormatOverwrite unless confirmed.
		int olderFormat = 0;
		QUuid block;		// the block being edited; the root after file.open
		Id sheet = 0;		// the current sheet; the block's first after file.open
		// The block instances from the root down to the viewed instance of `block` (view.open): empty for the root,
		// and for a block that is not the root it means no instance (no live values). Cleared by file.open.
		InstancePath instancePath;
		std::unique_ptr<SimulationRunner> runner;	// simulation mode while set (sim.start)
		QUuid simulationRoot;						// the block sim.start compiled: the root, or a block standalone
		std::vector<Diagnostic> findings;			// ERC findings of the compile at sim.start
		double simulationStep = 0;					// s, the fixed step of the current run (sim.start; sim.replay's restart)
		// Counts the runners made (sim.start, sim.replay); a new value means a new run, also when the new runner reuses
		// the old one's address (sim.replay {restart} frees the old runner first). Never reset.
		unsigned long long runId = 0;
		// The replay of a stimulus file in the current run (sim.replay, T-204; commands/StimulusFile.h); null when none.
		// Dropped by sim.stop, sim.start, another sim.replay, sim.restore and file.open/new/close.
		std::shared_ptr<ReplayState> replay;
		// The Pause When list (T-182): kept across runs, handed to each new runner by sim.start; cleared with the project.
		std::vector<PauseWhen> pauseWhen;
		// Set by the focused view before each run (05 section 2). Commands run without `elements` (`instance`,
		// `element`) act on the selection; edit.place without x, y places at the cursor. file.open clears the selection.
		std::vector<Id> selection;	// instances and wires of the current block
		QPoint cursor;				// grid point
		// The selection the last edit.selectConnection made (T-129): a call with connection: true (the double click)
		// while the selection is still exactly these wires of this block selects the whole net on the sheet.
		struct ConnectionRun
		{
			QUuid block;
			std::vector<Id> wires;	// ascending
		};
		ConnectionRun connectionRun;
		std::vector<Project> libraries;	// sources edit.place takes a definition from that the project lacks
		QByteArray clipboard;			// the fragment edit.copy and edit.cut made last; edit.paste without `fragment` pastes it
		// Every definition of the project at the last file.open, file.new or save (T-069). file.save bumps the revision of
		// each one listed here whose stamp differs, once per save; one added since is not listed and keeps its revision.
		std::map<QUuid, SavedDefinition> saved;

		bool simulating() const { return runner != nullptr; }
	};

	struct CommandResult
	{
		bool ok = true;
		std::vector<Diagnostic> diagnostics;	// why it failed, or the findings of a query
		QVariant data;							// query result, new element id, ...
		std::vector<DefinitionChange> changes;	// what a committed edit changed; ProjectSession makes it an undo step
		ProjectChange project;					// the project-level part of it (added and removed definitions, ...)
	};

	class CIRCUIT_SIMULATOR_API CommandRegistry
	{
	public:
		using EnabledFn = std::function<bool(const CommandContext&)>;
		using RunFn = std::function<CommandResult(CommandContext&, const QVariantMap&)>;

		// Refused (false) when the id is taken. `enabled` may be empty: then only the mode flags decide.
		bool add(CommandInfo info, EnabledFn enabled, RunFn run);
		// The mode flags allow it and its enabled check passes.
		bool isEnabled(const QString& id, const CommandContext& context) const;
		// Checks the id, the enabled state and the arguments, then runs it. Failures (source Command, arguments
		// command id and argument name): command.unknown, command.disabled, command.missingArgument,
		// command.unknownArgument, command.badArgument.
		CommandResult run(const QString& id, CommandContext& context, const QVariantMap& arguments = {}) const;
		std::vector<CommandInfo> all() const;
		const CommandInfo* info(const QString& id) const;

	private:
		struct Entry
		{
			CommandInfo info;
			EnabledFn enabled;
			RunFn run;
		};
		std::map<QString, Entry> m_commands;
	};

	// Adds the M1 commands and queries:
	//   file.open {path, untitled?, file?, older?}   file.save {path?, confirmOlder?}   file.saveAs {path, confirmOlder?}
	//     (T-095, 04 section 4: a file of an older format version is migrated in memory; older = migrateAndSave saves it
	//     in the current format at once (with .bak), older = loadOnly (the default, so headless and CLI runs never write)
	//     leaves the file and sets context.olderFormat; a later save over that file then fails with
	//     file.olderFormatOverwrite (path, its format version) unless confirmOlder is true; a save to another file is
	//     allowed and that file becomes the project's)
	//     (a save bumps the revision of every definition changed since the last load or save by one, T-069: to one more
	//     than the higher of its current and its saved revision; not for a definition with an origin or of unknown kind)
	//   file.new (root block with one sheet of the default format A3 landscape, D-046; new id, no file)
	//   file.close (no project afterwards)
	//   file.updateDefinitions {library} -> replaced definition ids (dev command, T-034)
	//   edit.place {definition, x?, y?, rotation?, mirrored?, sheet?} -> instance id
	//     (x, y default to the cursor; a definition the project lacks is embedded from the first library that has it)
	//   edit.addWire {points, sheet?} -> wire id (the chain is one undo step and becomes segments, T-129: the id of
	//     the segment holding the start of its first segment; addWire in edit/Operations.h)
	//   edit.move {elements?, dx, dy, detach?}        edit.rotate {elements?, steps?}        edit.mirror {elements?}
	//     (a drag that keeps wires attached, T-129; detach: true moves only the listed elements, moveElements)
	//   edit.delete {element?}               edit.bindDevice {instance, device}
	//   edit.unbind {elements?} (the bound contacts among them lose their device; none: edit.notBound)
	//   edit.setTag {device, tag}            edit.setParameter {instance?, key, value?}
	//   edit.setActionBinding {instance?, key, binding?}              edit.setTerminal {instance, pin, designation}
	//     (edit.setTag: a tag off the IEC 81346-2 scheme adds the note edit.unusualTag to the result, T-102)
	//     (`elements`, `element` of edit.delete and `instance` of edit.setParameter and edit.setActionBinding take one
	//      element or a list; without it, the selection)
	//     (`instance` and `device` take the id or notation: `K1`, `-k1`, `#17`; none or several is command.badArgument)
	//   edit.copy {elements?} -> fragment JSON text (file/Fragment.h; also kept in context.clipboard)
	//   edit.cut {elements?} -> fragment JSON text (copy, then delete, one step)
	//   edit.paste {fragment?, at?, sheet?} -> new ids (fragment: JSON text, default context.clipboard; at: the grid
	//     point the fragment's anchor goes to, default the cursor; the pasted elements become the selection)
	//   edit.duplicate {elements?} -> new ids (a copy pasted 2 grid right and down; it becomes the selection)
	//   project.setProperties {title?, author?, company?, customer?, drawingNumber?, documentRevision?, plant?, location?,
	//     checkedBy?, fields?} (fields: records {key, text}, replacing all custom fields)
	//   project.setSettings {symbolStandard?, gridMm?, simulationStepMs?, tagPrefixSign?, tagAspects?, defaultSheetFormat?,
	//     erc?} (tagAspects: auto|always|never; defaultSheetFormat: isSheetFormat(); erc: records {code, severity
	//     off|info|warning|error}, replacing all overrides)
	//     (partial and undoable; a bad value is command.badArgument; file.save stamps properties.modified and gives a
	//      project without an id one)
	//   erc.run {scope?} -> finding lines (scope: block = the current block, default; project = from the project root,
	//     each block definition checked once, so a finding in a nested block is listed once)
	//   sim.start {threaded?, speed?, stepMs?, root?} (stepMs: default the project's simulationStepMs; root: a block
	//     definition id to simulate standalone, its ports open ends, default the project root; an unknown id is refused
	//     with edit.unknownDefinition, a part with edit.notBlock; signal notations then start at that block)    sim.stop
	//   sim.advance {seconds | to, signal?, value?, tolerance?} -> time (restores the speed and a running run)
	//   sim.input {target, kind?, value?, time?}
	//   sim.pause {paused?} -> time          sim.step {count?} -> time          sim.speed {factor}
	//   sim.saveRecording {path, format?} -> number of stimuli (format stim, default: a stimulus file; script: a .test.js
	//     scenario test, T-204: test.name, then the stimuli as press/set/sim.input/sim.setParameter lines with wait
	//     between them, then one test.expect per Scope lane at the end time)
	//   sim.replay {path, restart?, threaded?, speed?, stepMs?, root?} -> {stimuli, expectations} (T-204, D-065 Q10/Q11):
	//     posts the stimuli of a stimulus file into the run at time 0 and checks its expectations at their times
	//     (checkReplay). In edit mode it starts the run first (the arguments of sim.start); while simulating it is refused
	//     after t > 0 (sim.replayAfterStart) unless restart is true, which starts the run again from 0 (same model, step,
	//     threading and speed; a threaded run then runs). Unreadable file: file.readFailed; bad content:
	//     sim.badStimulusFile (path, JSON pointer); a stimulus that names nothing: its diagnostics, nothing posted.
	//   query.replay -> {path, active, total, done, stimuli, applied, expectations, checked, passed, failed, results}
	//     (checks what is due first; results: [{time, signal, expected, actual, pass, line}]; the failures also as
	//     diagnostics; {active: false} without a replay; active stays true until every expectation is checked)
	//   query.parts  query.devices  query.diagnostics -> lines  query.signal {signal} -> value
	//   query.speed -> {speed, reached, running}
	//   query.project -> {id, olderFormat, properties {title, author, modified, company, customer, drawingNumber,
	//     documentRevision, plant, location, checkedBy, fields {key: text}}, settings {symbolStandard, gridMm,
	//     simulationStepMs, tagPrefixSign, tagAspects, defaultSheetFormat, erc {code: severity}}}
	// and the navigation and structure commands of commands/BlockCommands.cpp (view.open, sheet.*, block.*,
	// definition.delete, query.sheets, query.definitions, query.whereUsed; documented in its header), and
	// block.fromSelection and block.dissolve of commands/BlockEditCommands.cpp (T-076; documented in its header), and
	// block.setParameters and query.parameters of commands/BlockParameterCommands.cpp (T-073; documented in its header), and
	// block.removeParameterValue of commands/ParameterValueCommands.cpp (T-078; documented in its header), and
	// bus.define, bus.edit and bus.delete of commands/BusCommands.cpp (T-079; documented in its header), and
	// definition.makeLocal, library.export and query.libraryDefinitions of commands/LibraryCommands.cpp (T-082;
	// documented in its header), and block.lock and block.unlock of commands/BlockLockCommands.cpp (T-085; documented
	// in its header), and library.update and query.outdatedDefinitions of commands/LibraryUpdateCommands.cpp (T-084;
	// documented in its header), and edit.moveWireVertex and edit.selectConnection of commands/WireCommands.cpp (T-093,
	// T-129; documented in its header), and query.find and edit.replace of commands/FindCommands.cpp (T-087, T-102; documented in its header),
	// and device.setArticle, device.setAspects and device.renumber of commands/DeviceCommands.cpp (T-095, T-102;
	// documented in its header), and sheet.setFormat and
	// sheet.setFields of commands/DocumentCommands.cpp (T-100; documented in its header), and edit.placeLabel,
	// edit.renameLabel, edit.addGraphic, edit.setGraphic and edit.setGraphicOrder of commands/SheetContentCommands.cpp
	// (T-099; documented in its header).
	CIRCUIT_SIMULATOR_API void addStandardCommands(CommandRegistry& registry);

	// One stable line of text: "<severity> <code> (<arguments>) at <locations> t=<time>".
	CIRCUIT_SIMULATOR_API QString diagnosticLine(const Diagnostic& diagnostic);
	// "true" / "false", a number with up to 6 significant digits (below 1e-6 in magnitude: 0), or the choice text.
	CIRCUIT_SIMULATOR_API QString valueText(const SignalValue& value);
	// QVariant (bool, number, string) to a signal or parameter value; nullopt for anything else.
	CIRCUIT_SIMULATOR_API std::optional<SignalValue> toSignalValue(const QVariant& value);
}
