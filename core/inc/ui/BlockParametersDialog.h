// @file BlockParametersDialog.h
// @brief The block parameters editor (T-078; A9, 02 section 3, 06 section 3): a table of a block's parameter
// declarations; OK runs block.setParameters once (one undo step) and stays open with the refusal shown when it fails.
#pragma once

#include "commands/ProjectSession.h"
#include <QDialog>
#include <functional>
#include <map>

class QLabel;
class QPushButton;
class QTableWidget;

namespace CircuitSimulator
{
	// One row per declaration, in order: key, label EN, label DE, type, unit, default, min, max, exposure, tunable.
	// Key, labels, unit, default, min and max are text cells; type and exposure combo boxes (item data "number",
	// "integer", "boolean", "choice", "text" and "editable", "readOnly", "hidden"); tunable a check box cell. Add appends a
	// new number row, Remove drops the selected rows, Up and Down move the current row.
	// Below it the choices (suggested values, T-097) of the current row: a table of value, label EN and label DE with
	// Add Choice and Remove Choice, disabled without a current row; edits are kept with the row (they move with it).
	// OK reads the rows into block.setParameters records through `apply` (rows with an empty key are left out), each
	// with its choices (a choice without a value is left out; its value read like the default, a formula refused). A
	// row keeps what the tables do not show (other label languages) through the key it was loaded with. The
	// default of a number or integer is a quantity in the row's unit (parseQuantity) or a formula starting with '=';
	// of a boolean true/false (1/0); empty min or max removes the bound. A cell that cannot be read is shown in the error
	// label without running the command; a refusal shows its first diagnostic (MessagesPanel::messageText). On success
	// the dialog is accepted.
	// Object names: "dialog.blockParameters", "blockParameters.table", "blockParameters.add", "blockParameters.remove",
	// "blockParameters.up", "blockParameters.down", "blockParameters.error", "blockParameters.buttons"; the combo boxes
	// "blockParameters.type" and "blockParameters.exposure"; the choices "blockParameters.choices",
	// "blockParameters.choices.add", "blockParameters.choices.remove", "blockParameters.choices.title".
	class CIRCUIT_SIMULATOR_API BlockParametersDialog : public QDialog
	{
		Q_OBJECT
	public:
		enum Column
		{
			KeyColumn,
			LabelEnColumn,
			LabelDeColumn,
			TypeColumn,
			UnitColumn,
			DefaultColumn,
			MinimumColumn,
			MaximumColumn,
			ExposureColumn,
			TunableColumn,
			ColumnCount
		};
		enum ChoiceColumn
		{
			ChoiceValueColumn,
			ChoiceLabelEnColumn,
			ChoiceLabelDeColumn,
			ChoiceColumnCount
		};

		using Apply = std::function<CommandResult(const QVariantList& parameters)>;

		BlockParametersDialog(const Definition& block, Apply apply, QWidget* parent = nullptr);

		QTableWidget& table() const { return *m_table; }
		// The choices of the current row.
		QTableWidget& choices() const { return *m_choices; }
		// Appends an empty choice to the current row (nothing without one).
		void addChoice();
		// Appends a row: a new number parameter, editable, not tunable.
		void addParameter();
		// Sets the combo box of row `row` in the type or exposure column to the item with `data`. False when there is none.
		bool setChoice(int row, Column column, const QString& data);
		// The records of block.setParameters in table order; empty with `error` set when a cell cannot be read.
		QVariantList parameters(QString* error = nullptr) const;

		// Registers dialog.blockParameters {definition?} (edit mode): opens this dialog modeless over `window` for a
		// block below the root (default: the current block); OK runs block.setParameters through `session`. Refused
		// like dialog.blockAppearance: edit.unknownDefinition, edit.notBlock, edit.rootDefinition (the id or text).
		// An open one is closed first.
		static void addCommand(ProjectSession& session, QWidget* window);

	public slots:
		void accept() override;

	private:
		void addRow(const ParameterDecl& decl, bool declared);
		void moveRow(int step);
		// Shows the choices of `row` (-1: none, disabled).
		void loadChoices(int row);
		// Writes the choices table back to its row.
		void saveChoices();
		void updateChoicesTitle();

		Apply m_apply;
		std::map<QString, ParameterDecl> m_declared;	// by key, as loaded
		QTableWidget* m_table = nullptr;
		QLabel* m_error = nullptr;
		QTableWidget* m_choices = nullptr;
		QLabel* m_choicesTitle = nullptr;
		QPushButton* m_addChoice = nullptr;
		QPushButton* m_removeChoice = nullptr;
		int m_choicesRow = -1;			// the row the choices table shows
		bool m_loadingChoices = false;	// filling the choices table: no write-back
	};
}
