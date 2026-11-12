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

	// The project-level snapshot unit (05 section 3): the added definitions, the properties and the settings. Bus
	// types join it with their milestone. Undo removes the added definitions and puts back the properties and settings
	// before; redo adds the definitions back and puts back the ones after. The modified date is not part of an edit: it
	// belongs to the last save, so undo and redo keep the current one.
	struct ProjectChange
	{
		template<typename T>
		struct Swap
		{
			T before;
			T after;
		};

		std::vector<Definition> added;	// as committed, in the order they were added
		std::optional<Swap<ProjectProperties>> properties;	// set when they changed
		std::optional<Swap<ProjectSettings>> settings;		// set when they changed

		bool empty() const { return added.empty() && !properties && !settings; }
	};

	struct CommitResult
	{
		std::vector<DefinitionChange> changes;	// one per definition the transaction changed (touched but equal: none)
		ProjectChange project;					// added definitions are here, not in `changes`
		std::vector<Diagnostic> errors;			// violated hard invariants; the transaction was rolled back
	};

	// Begin with a label, change, then commit or roll back. On first access the transaction keeps a copy of the
	// definition it changes; roll back puts the copies back and removes the definitions it added. Destroying an open transaction rolls it back.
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
		// The project's properties and settings to change (the project-level unit); the first access keeps a copy.
		ProjectProperties& editProperties();
		ProjectSettings& editSettings();

		// Checks the hard invariants that the model cannot check on its own (a definition never contains itself).
		// A violation rolls back and returns the errors; otherwise returns the before/after pair of every touched definition
		// and the added definitions, properties and settings.
		CommitResult commit();
		void rollBack();

		// Why an operation refused: it records the reason (an Edit error, e.g. edit.wireTooShort) and returns 0 / false.
		// Kept until the next refusal; nullopt when no operation gave a reason.
		void refuse(const QString& code, const QStringList& arguments = {});
		const std::optional<Diagnostic>& refusal() const { return m_refusal; }

	private:
		Project& m_project;
		QString m_label;
		std::map<QUuid, Definition> m_before;
		std::vector<QUuid> m_added;
		std::optional<ProjectProperties> m_propertiesBefore;
		std::optional<ProjectSettings> m_settingsBefore;
		std::optional<Diagnostic> m_refusal;
	};
}
