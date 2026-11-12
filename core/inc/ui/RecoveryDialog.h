// @file RecoveryDialog.h
// @brief The recovery dialog (06-ui-layout section 4, 04-file-format section 7; T-054): the autosaves a crash left,
// to restore, discard or keep for later.
#pragma once

#include "CircuitSimulator_base.h"
#include "file/Autosave.h"
#include <QDialog>
#include <optional>
#include <vector>

class QPushButton;
class QTreeWidget;

namespace CircuitSimulator
{
	// A modal dialog "recoveryDialog" listing autosaves in "recoveryDialog.list" (one row each: project, original
	// file, time saved; newest first, the first row selected). Buttons:
	// - "recoveryDialog.restore" (one row selected): accepts; chosen() is that row's entry. The caller restores it
	//   (FileWorkflow::restore); the other rows' files stay.
	// - "recoveryDialog.discard" (rows selected): deletes their files (Autosave::remove) and drops the rows; the
	//   dialog rejects when no row is left.
	// - "recoveryDialog.later": rejects; every file stays (offered again at the next start).
	class CIRCUIT_SIMULATOR_API RecoveryDialog : public QDialog
	{
		Q_OBJECT
	public:
		explicit RecoveryDialog(std::vector<AutosaveEntry> entries, QWidget* parent = nullptr);

		// After Restore: the entry to restore.
		const std::optional<AutosaveEntry>& chosen() const { return m_chosen; }
		// The rows still listed.
		const std::vector<AutosaveEntry>& entries() const { return m_entries; }

	private:
		void fill();
		void updateButtons();
		std::vector<int> selectedRows() const;
		void restoreSelected();
		void discardSelected();

		std::vector<AutosaveEntry> m_entries;
		std::optional<AutosaveEntry> m_chosen;
		QTreeWidget* m_list = nullptr;
		QPushButton* m_restore = nullptr;
		QPushButton* m_discard = nullptr;
	};
}
