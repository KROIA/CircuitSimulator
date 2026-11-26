// @file SymbolDefinitionPages.h
// @brief The symbol editor's pages for the definition around the symbol (T-119; 02 sections 1, 3, 4 and 8, D-045 Q6):
// parameters, actions and info. Each change is one command (definition.setParameters, definition.setActions,
// definition.setInfo), so one undo step; refusals go to the Messages panel and the page shows the stored state again.
#pragma once

#include "model/Definition.h"
#include <QPointer>
#include <QWidget>
#include <functional>
#include <map>
#include <optional>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace CircuitSimulator
{
	class BlockParametersDialog;
	class SymbolEditor;

	// Installs the pages on `editor` through SymbolEditor::addPage: Rules, Parameters and Actions for a part, Info for
	// a part or a block.
	CIRCUIT_SIMULATOR_API void addSymbolPages(SymbolEditor& editor);

	// "<editor>.page.parameters": the part's parameter declarations, read-only ("<editor>.parameters.table": key, label,
	// default, unit, exposure) except the tunable check box (T-192), whose change runs definition.setParameters with that
	// flag (one undo step; a tunable number parameter can be changed while simulating, T-181); the keys its behaviour
	// reads ("<editor>.parameters.behaviour") and "<editor>.parameters.edit", which opens the parameter table dialog
	// (BlockParametersDialog, object name "dialog.blockParameters") whose OK runs definition.setParameters: one undo step,
	// the refusal shown in the dialog (edit.behaviourParameter for a key the behaviour does not read).
	class CIRCUIT_SIMULATOR_API SymbolParametersPage : public QWidget
	{
		Q_OBJECT
	public:
		enum Column
		{
			KeyColumn,
			LabelColumn,
			DefaultColumn,
			UnitColumn,
			ExposureColumn,
			TunableColumn,
			ColumnCount
		};

		explicit SymbolParametersPage(SymbolEditor& editor, QWidget* parent = nullptr);

		// Opens (or raises) the dialog; null when the part cannot be edited.
		BlockParametersDialog* openDialog();
		BlockParametersDialog* dialog() const;
		QTableWidget& table() const { return *m_table; }
		// Runs definition.setParameters with parameter `key` tunable or not; false when refused or nothing changed.
		bool setTunable(const QString& key, bool tunable);
		void refresh();

	private:
		SymbolEditor& m_editor;
		QTableWidget* m_table = nullptr;
		QLabel* m_behaviour = nullptr;
		QPushButton* m_edit = nullptr;
		QPointer<BlockParametersDialog> m_dialog;
		bool m_loading = false;
	};

	// "<editor>.page.actions": one row per declared action of the part in "<editor>.actions.table": key (fixed), label EN,
	// label DE and default binding are text cells, required a check box cell, exposure a combo box cell widget
	// ("<editor>.actions.exposure.<row>"). An edited cell runs definition.setActions with the whole list. The binding text
	// lists the sources separated by commas: "mouse", "mouse toggle", "key F5", "key F5 toggle", "device" (bindingText,
	// parseBinding); a text that does not read is refused on the page (the cell shows the stored binding again). For an
	// analog action "mouse" is the mouse wheel and "key Up Down" a key pair (the second key, keyDown, lowers the value).
	// "<editor>.actions.add" ("<editor>.actions.addKey" picks one of the behaviour's actions not declared) and
	// "<editor>.actions.remove" (the current row) are one step each.
	// Analog group "<editor>.actions.analog" (T-192) for the current row's action (else the first analog one), titled by
	// "<editor>.actions.analog.title"; enabled for an analog action: "<editor>.actions.min", ".max", ".step" (number
	// entry with SI prefixes, empty: unset), ".unit", and the key pair ".keyUp" / ".keyDown" (key texts such as "Up",
	// "PgDown"). A finished field runs definition.setActions (one undo step; a key pair once both keys are set, both
	// cleared remove it); a refusal (edit.badAnalogRange, edit.badAnalogStep, edit.badKeyPair) goes to the Messages
	// panel and the fields show the stored values again.
	class CIRCUIT_SIMULATOR_API SymbolActionsPage : public QWidget
	{
		Q_OBJECT
	public:
		enum Column
		{
			KeyColumn,
			LabelEnColumn,
			LabelDeColumn,
			RequiredColumn,
			ExposureColumn,
			BindingColumn,
			ColumnCount
		};

		explicit SymbolActionsPage(SymbolEditor& editor, QWidget* parent = nullptr);

		QTableWidget& table() const { return *m_table; }
		// Runs definition.setActions with `actions`; false when refused or nothing changed.
		bool setActions(const std::vector<ActionDecl>& actions);
		// Declares the behaviour's action `key` (its declaration); false when refused or already declared.
		bool addAction(const QString& key);
		bool removeAction(int row);
		void refresh();
		// The row the analog group shows: the current row, else the first analog action; -1 without actions.
		int analogRow() const;

		static QString bindingText(const ActionBinding& binding);
		static std::optional<ActionBinding> parseBinding(const QString& text);

	private:
		// The actions as the table shows them; nullopt when a binding does not read.
		std::optional<std::vector<ActionDecl>> tableActions() const;
		void commitTable();
		void refreshAnalog();
		// The analog group's fields into the action of analogRow(); runs setActions when they read and changed.
		void commitAnalog();

		SymbolEditor& m_editor;
		QTableWidget* m_table = nullptr;
		QComboBox* m_addKey = nullptr;
		QPushButton* m_add = nullptr;
		QPushButton* m_remove = nullptr;
		QWidget* m_analog = nullptr;
		QLabel* m_analogTitle = nullptr;
		QLineEdit* m_minimum = nullptr;
		QLineEdit* m_maximum = nullptr;
		QLineEdit* m_step = nullptr;
		QLineEdit* m_unit = nullptr;
		QLineEdit* m_keyUp = nullptr;
		QLineEdit* m_keyDown = nullptr;
		bool m_loading = false;
	};

	// "<editor>.page.info": the definition's metadata; each field runs definition.setInfo with that field when its editing
	// finishes. Names below "<editor>.info.": name.en, name.de, description.en, description.de (multilingual records
	// {language: text}; the other languages stay), category (key, e.g. custom), categoryName.en, categoryName.de,
	// tagLetter, drives (a part: none, a signal of its behaviour or one of its actions). "<editor>.info.export" exports the
	// definition to a library file through library.export (the file from setFilePrompt, else a save dialog).
	class CIRCUIT_SIMULATOR_API SymbolInfoPage : public QWidget
	{
		Q_OBJECT
	public:
		using FilePrompt = std::function<QString()>;

		explicit SymbolInfoPage(SymbolEditor& editor, QWidget* parent = nullptr);

		// Test hook: the library file Export asks for; empty cancels.
		void setFilePrompt(FilePrompt prompt) { m_prompt = std::move(prompt); }
		// Runs library.export to the file the prompt (or the dialog) gives; false when cancelled or refused.
		bool exportToLibrary();
		void refresh();

	private:
		// Runs definition.setInfo with `arguments` (besides the definition); false when refused or nothing changed.
		bool setInfo(const QVariantMap& arguments);
		QLineEdit* addField(const QString& key);
		void commitText(const QString& field, const QString& language);

		SymbolEditor& m_editor;
		std::map<QString, QLineEdit*> m_fields;	// by object name suffix: "name.en", "category", ...
		QComboBox* m_drives = nullptr;
		QPushButton* m_export = nullptr;
		FilePrompt m_prompt;
		bool m_loading = false;
	};
}
