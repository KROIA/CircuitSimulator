// @file SymbolEditors.h
// @brief The window's symbol editor tabs (06-ui-layout sections 2 and 4; T-118): view.symbolEditor opens one centre tab
// per part; the Symbol ribbon tab, shown only while a symbol editor has the focus, runs the symbol.* commands on it.
#pragma once

#include "commands/CommandRegistry.h"
#include "ui/SymbolEditor.h"
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <functional>
#include <map>
#include <vector>

class QMenu;

namespace RibbonWidget
{
	class Ribbon;
	class RibbonTab;
}

namespace CircuitSimulator
{
	class ActionHub;
	class MainWindow;
	class NewPartDialog;

	// Commands (absent in the CLI):
	//   view.symbolEditor {definition, standard?, created?} -> definition id   opens (or shows) the symbol editor of a part
	//       or of a block below the root (T-119: its own static symbol) of the project as the centre tab
	//       "symbolTab.<id>" titled "Symbol: <name>" ("*" after it while the editor is modified, T-144), with the pages
	//       of addSymbolPages(); refusals edit.unknownDefinition, edit.rootDefinition, edit.notPart (no part or block),
	//       command.badArgument (standard not IEC or ANSI). A read-only one opens read-only. `created` (New Part, Edit
	//       Copy): the part was just made for this editor (SymbolEditor::setCreated), so Discard removes it.
	//   symbol.discard {definition}   (T-144) drops the unsaved changes of the open symbol editor of `definition` (one
	//       undo step): a part made for the editor and placed nowhere is removed; otherwise the editor's content of the
	//       definition goes back to its baseline (SymbolEditor::restoreEditedContent). Refusal command.badArgument when
	//       no editor of it is open.
	//   dialog.newPart {name?, behaviour?, category?, standard?}   opens the New Part dialog over the window (filled in
	//       from the arguments); OK runs part.new {name, behaviour, category} (one undo step), then view.symbolEditor
	//       {definition, standard}. Refusals edit.unknownBehaviour (not authorable), command.badArgument (standard).
	//   symbol.select, symbol.line, symbol.polyline, symbol.rect, symbol.circle, symbol.arc, symbol.text,
	//   symbol.textField, symbol.pin   the tool of the active editor (checked while it is the tool; symbol.pin is off for
	//   a block, whose pins are its ports)
	//   symbol.toFront, symbol.toBack, symbol.forward, symbol.backward   the drawing order of the selected shapes
	//   symbol.group, symbol.ungroup, symbol.fitBounds                   SymbolEditor::groupSelection, ... (one step each)
	// The symbol.* commands act on the active editor (active()) and are enabled while it is editable (the arrange
	// commands also need a fitting selection). The active editor is the one holding the focus; it stays active while
	// the focus is in the ribbon or outside the window, and none is active once the focus is anywhere else. The Symbol
	// ribbon tab is shown exactly while there is an active editor (and the project is not simulating), and becomes the
	// current tab when it appears. The focus in an editor's pages (its panel, shown in the Properties dock, T-143) counts
	// as the focus in the editor. Opening or focusing an editor makes it the window's active page
	// (MainWindow::setActivePage), so the dock shows its pages; closing it gives the dock back to the current sheet.
	// An editor whose part is gone (deleted, undone, another project) closes.
	// Unsaved changes (T-144): closing a modified editor's tab asks Save / Discard / Cancel (message box
	// "symbolEditor.savePrompt", confirmClose); so does replacing the project or closing the window, before the
	// project's own save prompt (confirmCloseAll, FileWorkflow::setEditorPrompt). Save keeps the changes in the project
	// (they are committed as they are made; saving the file is the project's save prompt), Discard runs symbol.discard,
	// Cancel keeps the tab. A save of the project makes every editor's definition its new baseline.
	class CIRCUIT_SIMULATOR_API SymbolEditors : public QObject
	{
		Q_OBJECT
	public:
		// The Symbol tab's groups Tools and Arrange, in button order.
		static const QStringList kToolCommands;
		static const QStringList kArrangeCommands;

		SymbolEditors(MainWindow& window, ActionHub& hub);
		~SymbolEditors() override;

		// Registers the commands; `editors` gives the window's SymbolEditors (looked up when a command runs).
		static void addCommands(CommandRegistry& registry, std::function<SymbolEditors*()> editors);
		// Adds "Edit Symbol" ("project.menu.editSymbol", view.symbolEditor) to the Project panel's menu of `definition`:
		// enabled for a part or a block below the root of the project that is not read-only; and "New Part..."
		// ("project.menu.newPart", dialog.newPart).
		static void addMenuEntry(QMenu& menu, ActionHub& hub, const Definition* definition);
		// Opens the New Part dialog (dialog.newPart) filled in from `arguments`; an open one is closed first.
		NewPartDialog* showNewPart(const QVariantMap& arguments);

		// The Symbol tab and the area holding the ribbon (the focus there keeps the active editor).
		void setRibbonTab(RibbonWidget::Ribbon* ribbon, RibbonWidget::RibbonTab* tab, QWidget* ribbonArea);
		RibbonWidget::RibbonTab* ribbonTab() const { return m_tab; }

		// The open editor of `definition`; null when there is none.
		SymbolEditor* editor(const QUuid& definition) const;
		// Opens the editor of a part or of a block below the root (or shows the open one); null for anything else.
		// `created`: the part was just made for it (an editor opened before keeps its state).
		SymbolEditor* open(const QUuid& definition, bool created = false);
		std::vector<SymbolEditor*> editors() const;
		SymbolEditor* active() const { return m_active; }

		// The window closes `page`: forgets it when it is an editor (true).
		bool forget(QWidget* page);
		// Closes every editor (another project).
		void closeAll();
		// T-144: whether the tab of `editor` may close. A modified one shows its tab and asks Save / Discard / Cancel
		// ("symbolEditor.savePrompt"); true when it is not modified, on Save, and on Discard when symbol.discard
		// succeeded.
		bool confirmClose(SymbolEditor* editor);
		// The same question for every modified editor, one after the other; false at the first Cancel (or failed Discard).
		bool confirmCloseAll();
		// Runs symbol.discard on `editor` (the simulation is stopped first: edits need edit mode); false when refused.
		bool discard(SymbolEditor* editor);
		void setTheme(Theme::Kind theme);
		// The tab titles follow the part names.
		void updateTitles();
		// The application's focus moved to `now` (QApplication::focusChanged).
		void focusChanged(QWidget* now);
		// Shows or hides the Symbol tab (also on a mode change).
		void updateTab();

	private:
		void close(SymbolEditor* editor);

		MainWindow& m_window;
		ActionHub& m_hub;
		std::map<QUuid, QPointer<SymbolEditor>> m_editors;	// by definition
		QPointer<SymbolEditor> m_active;
		Theme::Kind m_theme = Theme::Kind::Dark;
		RibbonWidget::Ribbon* m_ribbon = nullptr;
		RibbonWidget::RibbonTab* m_tab = nullptr;
		QPointer<QWidget> m_ribbonArea;
	};
}
