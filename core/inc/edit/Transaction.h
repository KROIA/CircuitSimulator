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

	struct CommitResult
	{
		std::vector<DefinitionChange> changes;	// one per definition the transaction changed (touched but equal: none)
		std::vector<Diagnostic> errors;			// violated hard invariants; the transaction was rolled back
	};

	// Begin with a label, change, then commit or roll back. On first access the transaction keeps a copy of the
	// definition it changes; roll back puts the copies back. Destroying an open transaction rolls it back.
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

		// Checks the hard invariants that the model cannot check on its own (a definition never contains itself).
		// A violation rolls back and returns the errors; otherwise returns the before/after pair of every touched definition.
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
		std::optional<Diagnostic> m_refusal;
	};
}
