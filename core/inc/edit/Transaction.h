// @file Transaction.h
// @brief Transaction: every change of the document happens inside one (05-editor-architecture section 3).
#pragma once

#include "model/Diagnostic.h"
#include "model/Project.h"
#include <optional>

namespace CircuitSimulator
{
	// Snapshots of one definition a committed transaction changed. Undo and redo swap them (M2).
	struct DefinitionChange
	{
		Definition before;
		Definition after;
	};

	// The project-level snapshot unit (05 section 3): the added and removed definitions, the properties, the settings
	// and the bus types (T-079). Undo removes the added definitions, puts the removed ones back and puts back the
	// properties, settings and bus types before; redo adds the definitions back, removes the removed ones again and puts
	// back the ones after. The modified date is not part of an edit: it belongs to the last save, so undo and
	// redo keep the current one.
	struct ProjectChange
	{
		template<typename T>
		struct Swap
		{
			T before;
			T after;
		};

		std::vector<Definition> added;	// as committed, in the order they were added
		std::vector<Definition> removed;	// as they were before the transaction, in the order they were removed
		std::optional<Swap<ProjectProperties>> properties;	// set when they changed
		std::optional<Swap<ProjectSettings>> settings;		// set when they changed
		std::optional<Swap<std::vector<BusType>>> busTypes;	// set when they changed
		// A saved Scope lane's alias (scope.alias, T-229): undo and redo put the alias of `before` / `after` on the saved
		// lane of the same signal (ScopeTrace::sameSignal); nothing when the lane is gone. The lanes themselves are no
		// undo step (I-041).
		std::optional<Swap<ScopeTrace>> scopeAlias;

		bool empty() const { return added.empty() && removed.empty() && !properties && !settings && !busTypes && !scopeAlias; }
	};

	struct CommitResult
	{
		std::vector<DefinitionChange> changes;	// one per definition the transaction changed (touched but equal: none)
		ProjectChange project;					// added and removed definitions are here, not in `changes`
		std::vector<Diagnostic> errors;			// violated hard invariants; the transaction was rolled back
	};

	// Begin with a label, change, then commit or roll back. On first access the transaction keeps a copy of the
	// definition it changes; roll back puts the copies back, removes the definitions it added and puts back the ones it
	// removed. Destroying an open transaction rolls it back.
	// After commit or roll back the transaction is empty; a later edit() starts a new one under the same label.
	class CIRCUIT_SIMULATOR_API Transaction
	{
	public:
		Transaction(Project& project, const QString& label)
			: m_project(project)
			, m_label(label)
		{}
		~Transaction() { rollBack(); }
		Transaction(const Transaction&) = delete;
		Transaction& operator=(const Transaction&) = delete;

		const QString& label() const { return m_label; }
		const Project& project() const { return m_project; }

		// The definition to change; the first access keeps a copy. nullptr when the project has no such definition.
		Definition* edit(const QUuid& definition);
		// Adds a definition to the project (the project-level unit). Refused (false) for a null or used id.
		bool addDefinition(const Definition& definition);
		// Removes a definition from the project (the project-level unit); instances of it become placeholders, so
		// callers check its uses first. Refused (false) when the project has no such definition. Removing one the
		// transaction added cancels the add.
		bool removeDefinition(const QUuid& definition);
		// The project's properties, settings and bus types to change (the project-level unit); the first access keeps a
		// copy. Fan-out parts are definitions: the bus commands add, edit and remove them alongside (model/Bus.h).
		ProjectProperties& editProperties();
		ProjectSettings& editSettings();
		std::vector<BusType>& editBusTypes();

		// Checks the hard invariants that the model cannot check on its own (a definition never contains itself:
		// edit.recursiveDefinition; a sheet of an unknown kind is not changed: edit.unsupportedSheet, T-069; the content
		// of a library definition (Definition::readOnly) is not changed unless its origin changes with it:
		// edit.readOnlyDefinition with its id, English name and library name, T-082; the frame rule, outsideFrame();
		// the logic type rule, logicTypeMismatch(), T-233).
		// A read-only block gets no automatic port placements written (it keeps the library's).
		// A violation rolls back and returns the errors; otherwise returns the before/after pair of every touched definition
		// and the added and removed definitions, properties, settings and bus types. A touched definition that did not change gets
		// its snapshot back (so its stamp too); a changed one whose stamp stayed (only public fields) gets a new stamp.
		// Before that, every changed or added block gets the placement of each port that has none written into its
		// appearance (pinPlacements), and drops the placements of ports it no longer has (01 rule 5; T-068).
		CommitResult commit();
		void rollBack();

		// The page-mode rule (T-136), also a hard invariant of commit: on a schematic sheet with paper, no element the
		// transaction added or changed may have a framePoint (model/SheetFormat.h: an instance's origin and pins, wire
		// points, a label point, graphic points) outside the drawing area. An element that reached outside before (an
		// older file) may stay, move along the edge or move inwards: its overshoot may not grow. A wire point outside
		// that lies on a wire the sheet had before is no change (wires split and merge). `none` sheets, added
		// definitions and a definition replaced as a whole under another origin (update from library) are not
		// checked; a sheet the transaction added counts as empty before. Returns edit.outsideFrame (sheet name, x, y of
		// the first point outside), located at the block, the sheet and the element; nullopt when the rule holds.
		// Interactive tools call it on their preview edits.
		std::optional<Diagnostic> outsideFrame() const;
		// The logic type rule (T-233, D-072), also a hard invariant of commit: an edit may not join logic nets of different
		// signal types. A logic net's type is the signal type of its first typed pin (BusNets::logicNets; untyped while
		// it has no pin), so the rule looks at every logic net of a block the transaction changed that has pins of two or
		// more types. Such a net is refused unless one of its pins was, before the transaction, on a net that carried all
		// those types already (a mixed net of an older file loads, stays and may be edited as long as no new type joins
		// it; compile still reports it, compile.logicTypeMismatch). Every edit is checked the same way: addWire, place,
		// move, rotate, mirror, paste, labels and their names, contact and gate input counts, a port's signal type.
		// Added definitions and global potentials (joined in compile) are not checked. Returns edit.logicTypeMismatch
		// (pin, its type, pin, its type: "K1:OUT", "int", "K2:IN1", "bit"; a pin of an untagged instance "#<id>:<pin>"),
		// located at the block and the two instances; nullopt when the rule holds. Interactive tools call it on their
		// preview edits (the wire tool's refusal ring).
		std::optional<Diagnostic> logicTypeMismatch() const;

		// Why an operation refused: it records the reason (an Edit error, e.g. edit.wireTooShort) and returns 0 / false.
		// Kept until the next refusal; nullopt when no operation gave a reason.
		void refuse(const QString& code, const QStringList& arguments = {});
		const std::optional<Diagnostic>& refusal() const { return m_refusal; }

	private:
		Project& m_project;
		QString m_label;
		std::map<QUuid, Definition> m_before;
		std::vector<QUuid> m_added;
		std::vector<Definition> m_removed;	// as before the transaction
		std::optional<ProjectProperties> m_propertiesBefore;
		std::optional<ProjectSettings> m_settingsBefore;
		std::optional<std::vector<BusType>> m_busTypesBefore;
		std::optional<Diagnostic> m_refusal;
	};
}
