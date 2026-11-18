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
	// default, unit, exposure), the keys its behaviour reads ("<editor>.parameters.behaviour") and "<editor>.parameters.edit",
	// which opens the parameter table dialog (BlockParametersDialog, object name "dialog.blockParameters") whose OK runs
	// definition.setParameters: one undo step, the refusal shown in the dialog (edit.behaviourParameter for a key the
	// behaviour does not read).
	class CIRCUIT_SIMULATOR_API SymbolParametersPage : public QWidget
	{
		Q_OBJECT
	public:
		explicit SymbolParametersPage(SymbolEditor& editor, QWidget* parent = nullptr);

		// Opens (or raises) the dialog; null when the part cannot be edited.
		BlockParametersDialog* openDialog();
		BlockParametersDialog* dialog() const;
		QTableWidget& table() const { return *m_table; }
		void refresh();

	private:
		SymbolEditor& m_editor;
		QTableWidget* m_table = nullptr;
		QLabel* m_behaviour = nullptr;
		QPushButton* m_edit = nullptr;
		QPointer<BlockParametersDialog> m_dialog;
	};

	// "<editor>.page.actions": one row per declared action of the part in "<editor>.actions.table": key (fixed), label EN,
	// label DE and default binding are text cells, required a check box cell, exposure a combo box cell widget
	// ("<editor>.actions.exposure.<row>"). An edited cell runs definition.setActions with the whole list. The binding text
	// lists the sources separated by commas: "mouse", "mouse toggle", "key F5", "key F5 toggle", "device" (bindingText,
	// parseBinding); a text that does not read is refused on the page (the cell shows the stored binding again).
	// "<editor>.actions.add" ("<editor>.actions.addKey" picks one of the behaviour's actions not declared) and
	// "<editor>.actions.remove" (the current row) are one step each.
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

		static QString bindingText(const ActionBinding& binding);
		static std::optional<ActionBinding> parseBinding(const QString& text);

	private:
		// The actions as the table shows them; nullopt when a binding does not read.
		std::optional<std::vector<ActionDecl>> tableActions() const;
		void commitTable();

		SymbolEditor& m_editor;
		QTableWidget* m_table = nullptr;
		QComboBox* m_addKey = nullptr;
		QPushButton* m_add = nullptr;
		QPushButton* m_remove = nullptr;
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
