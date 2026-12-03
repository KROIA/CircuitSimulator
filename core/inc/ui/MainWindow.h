// @file MainWindow.h
// @brief Main window of the window app (06-ui-layout, sections 1-3): the ribbon on the action hub, sheet views as
// tabs in the centre driven by a ProjectSession, the panels, a mode status bar.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ProjectSession.h"
#include "ui/CentreViews.h"
#include "ui/MainRibbon.h"
#include "ui/PanelDocks.h"
#include <QMainWindow>
#include <memory>
#include <vector>

class QCloseEvent;
class QDockWidget;

namespace RibbonWidget
{
	class Ribbon;
}

namespace CircuitSimulator
{
	class ActionHub;
	class AppearanceEditor;
	class AppTheme;
	class CentreArea;
	class CommandPalette;
	class ComponentBrowser;
	class FileWorkflow;
	class FindBar;
	class FocusNavigator;
	class MessagesPanel;
	class PageNavigator;
	class PagesPanel;
	class PhasorPanel;
	class ProjectNavigator;
	class PropertiesPanel;
	class ReportPageView;
	class ScopePanel;
	class ScriptsPanel;
	class SheetFormatBox;
	class SheetToolSet;
	class SheetView;
	class SimulationControls;
	class StatusBar;
	class SymbolEditors;
	class TestsPanel;
	class UpdateNotice;
	class WindowCommands;
	class WindowFeedback;

	// Object names (GUI tests, 06 section 7): "mainWindow"; the ribbon toolbar "ribbon" with the tabs
	// "ribbon.tab.<file|home|insert|view|simulation>" and one button per command "ribbon.<command id>" (the menu
	// buttons "ribbon.file.openRecent" and "ribbon.file.openExample", T-146, see FileWorkflow); the QAction behind a
	// button is named like the command; the panels "dock.library" (the component browser, T-127), "dock.properties"
	// (with the PropertiesPanel, or a symbol editor's pages: setActivePage), "dock.messages" (with the MessagesPanel),
	// "dock.project"; the sheet views "sheetView.<n>" (the first "sheetView.1"); the status bar "statusBar" and its
	// fields (StatusBar).
	// Composition (T-226): the window makes the session (ProjectSession, its first child) and the action hub and wires
	// its helpers; each is specified in its own header:
	// - CentreViews: the sheet views and editor tabs of the centre (sheet tabs, split view, tab reuse, showLocation);
	// - PageNavigator: the document's pages, the report view, the page commands, Home and End, the page numbers;
	// - PanelDocks: the docks, their layout and title bars, the panel commands;
	// - SheetToolSet: the sheet tools, their commands and the part actions;
	// - WindowCommands: the window's own commands and actions (view, find, nudges, dialogs, blocks, snapshots, output);
	// - WindowFeedback: failures, lock refusals, Check and unreadable libraries in the status bar and the Messages
	//   panel;
	// - MainRibbon: the ribbon toolbar, its tabs and groups, the tab colours;
	// - FocusNavigator: keyboard-only operation (F6, Tab in pane order, the focus frame).
	// The find bar (FindBar, T-087) sits above the centre area, the command palette (CommandPalette, T-207) floats over
	// it; their jumps go through showLocation, a refused one (locked block) through WindowFeedback::showLockRefusal,
	// and closing them gives the focus back to the current view. MouseNavigation (T-094) gives view.back, view.forward,
	// ... their mouse buttons anywhere in the window. FileWorkflow runs the file commands, SymbolEditors the symbol
	// editor tabs (T-118).
	// Order: the commands are registered before the hub is made (addWindowCommands: WindowCommands, CentreViews,
	// PageNavigator, SymbolEditors, FocusNavigator, the panel commands, SheetToolSet). setUpActions then installs the
	// clipboard (before SheetToolSet::installActions: move mode replaces paste), the tool, centre and edit actions,
	// SimulationControls, the panels' and the view actions (print and export); only then the window takes the hub's
	// actions as window shortcuts (addActions: an action made later has none), then Home and End (PageNavigator) and
	// the part actions (SheetToolSet::createPartActions). The ribbon is built after that, then the focus navigation and
	// the themes.
	// Destruction: the destructor stops the docks' and the pages' updates, disconnects the session and the focus
	// tracking, drops the focus navigation and the views' tools, then deletes the component browser, the sheet format
	// box, the file workflow, the palette and the hub (they read the hub or the session, which as the first child is
	// deleted first). The helpers go with the members, before the window's children.
	// The undo limit follows the application settings (AppSettingsStore::undoLimitChanged). The window loads the
	// standard libraries (:/library/electrical-basics.csim, then :/library/logic-basics.csim, T-198) as the session's
	// first libraries: edit.place embeds from them. A part dropped on a view (SheetView::definitionDropped) is placed
	// there with one edit.place and selected. A part opened in the view (a double click with the select tool,
	// SheetView::elementActivated) shows the Properties panel with its tag field focused. A click on the status-bar
	// counts opens the Messages panel.
	// The session runs sim.start threaded (tests switch it off through session()). In simulation mode every view
	// operates (SheetToolSet::followMode) and the ribbon shows the Simulation tab (MainRibbon); back in edit mode the
	// views select again. The active tool's status hint shows in the status bar field "statusBar.hint"; while the bind
	// tool is active the status bar is in bind mode (orange).
	// App theme (T-050): view.theme (addThemeCommands) and the View tab's group "Theme" (MainRibbon::addThemeGroup); a
	// switch repaints the views and editors, the panels (application palette) and the part icons, and re-colours the
	// ribbon tabs.
	class CIRCUIT_SIMULATOR_API MainWindow : public QMainWindow
	{
		Q_OBJECT
	public:
		explicit MainWindow(QWidget* parent = nullptr);
		~MainWindow() override;

		ProjectSession& session() { return *m_session; }
		// The current sheet view: the focused one, else the one focused last.
		SheetView& sheetView() { return *m_centreViews->currentView(); }
		// The same, null while the views are being made.
		SheetView* currentView() const;
		// All sheet views, oldest first.
		const std::vector<SheetView*>& sheetViews() const { return m_centreViews->views(); }
		// The centre: the tab groups holding the sheet views and the editors (T-126).
		CentreArea& centreArea() { return m_centreViews->centre(); }
		// Adds `widget` as a page in the centre: a tab of the current view's group, made current there (T-126; the
		// appearance editor, in M4 the symbol editor). Its tab menu's Close removes and deletes it.
		void addCentreTab(QWidget* widget, const QString& title);
		// Shows `sheet` of `block` at instance `path`: makes the view that shows it current (raising its tab; a view of the
		// same sheet at another path moves to `path`), else opens it in a new
		// tab beside the current one. Returns that view. An empty path for a block below the root means any instance:
		// a view of that sheet at any path, else a new one at the first instance (SheetView's instance chooser).
		// A locked block (T-085) that no view shows yet is refused: null, edit.locked in the status bar and Messages panel.
		SheetView* showLocation(const QUuid& block, Id sheet, const InstancePath& path = {});
		// Raises the tab of `view`, makes it current and gives it the focus.
		void activateView(SheetView& view);
		// Tab reuse (T-145): the sheet view other than `except` that shows `block` with `sheet` (with `anySheet` any of
		// the block's sheets), the same sheet at the same instance path first, then the same sheet at any path, then
		// another sheet; the oldest view among equals. Null when none does.
		SheetView* viewShowing(const SheetView* except, const QUuid& block, Id sheet, const InstancePath& path, bool anySheet) const;
		ActionHub& actionHub() { return *m_hub; }
		PropertiesPanel& propertiesPanel();
		RibbonWidget::Ribbon& ribbon() { return *m_mainRibbon->ribbon(); }
		MessagesPanel& messages();
		StatusBar& status() { return *m_status; }
		SimulationControls& simulationControls() { return *m_simulation; }
		FileWorkflow& files() { return *m_files; }
		// The update check and its button in the ribbon's corner (T-223, T-237); the app starts the check, the window does not.
		UpdateNotice& updates() { return *m_updates; }
		AppTheme& appTheme() { return *m_theme; }
		ComponentBrowser& componentBrowser();
		SheetFormatBox& sheetFormatBox() { return *m_mainRibbon->sheetFormat(); }

		// Opens through the file workflow (save prompt, lock; a failure in a message box and the Messages panel); a
		// resource path opens as an untitled copy. Used by the command line (the examples: FileWorkflow::openExample).
		bool openProject(const QString& path);
		// Recovery (T-054): when the autosave folder has leftovers of a crash (Autosave::leftovers), shows the
		// RecoveryDialog; Restore goes through FileWorkflow::restore. True when a project was restored. The app calls
		// it once at start, after the window shows; tests call it directly.
		bool offerRecovery();
		// Restores the window layout (geometry, panels, ribbon) saved in the application settings, and saves it again
		// when the window closes. Without a saved layout (or one that does not restore) it applies the default layout
		// (T-140): the component browser shows, 3 readable tiles wide (ComponentBrowser::sizeHint); the Properties
		// panel's width when it first shows comes from PropertiesPanel::sizeHint. The app calls it at start; tests
		// don't, so their windows start with all panels hidden. The Pages panel is a tab behind the browser (T-159);
		// dock tabs are above the docks. The window state is saved with kLayoutVersion: a state of another version
		// (before T-159, with the Pages panel split below the browser) does not restore, so the default applies once.
		void restoreLayout();
		static constexpr int kLayoutVersion = PanelDocks::kLayoutVersion;	// QMainWindow::saveState version; 0 before T-159
		// Dock title bars (T-167): a dock in a tab group with another shown dock (the tabs name it) has an empty title
		// bar widget ("<dock name>.noTitle", it takes no room), so no second bar shows under the tabs; a dock alone in its
		// place or floating has its normal title bar (drag, float, close). The window follows tabify and untabify,
		// float and dock, moves, shown and hidden panels and restoreState() by itself (on the docks' signals and its
		// layout requests, once per event loop pass, not while a mouse button is down: a drag is never disturbed);
		// this applies it now. A tabbed dock is undocked by dragging its tab out of the tab bar
		// (QMainWindow::GroupedDragging, on; without it a tab drag only reorders the tabs), or with its panel command
		// hidden and shown alone.
		void updateDockTitleBars();
		// The dock has the empty title bar of a tabbed dock (T-167).
		static bool dockTitleBarHidden(const QDockWidget& dock);
		// The pane with the focus frame (the pane of the window's focus widget); null when none.
		QWidget* focusedPane() const;
		// The open appearance editor of `definition`; null when none is open.
		AppearanceEditor* appearanceEditor(const QUuid& definition) const;
		// Opens (or raises) the appearance editor of the block `definition`; null for no block or the root.
		AppearanceEditor* openAppearanceEditor(const QUuid& definition);
		ProjectNavigator& projectNavigator();
		// The Pages panel and the report view (T-157); null while no report page was opened.
		PagesPanel& pagesPanel();
		// The Scope panel (dock.scope, T-173).
		ScopePanel& scopePanel();
		// The Scripts panel (dock.scripts, T-206): the macro editor.
		ScriptsPanel& scriptsPanel();
		// The Tests panel (dock.tests, T-206): the scenario tests and their results.
		TestsPanel& testsPanel();
		// The Phasors panel (dock.phasor, T-177).
		PhasorPanel& phasorPanel();
		ReportPageView* reportView() const;
		// Opens page `index` (0-based) of the document (PagesPanel::pages()), see above; false for no such page.
		bool showDocumentPage(int index);
		FindBar& findBar() { return *m_findBar; }
		CommandPalette& commandPalette() { return *m_palette; }
		// The symbol editor tabs (T-118).
		SymbolEditors& symbolEditors() { return *m_symbolEditors; }
		// The Properties dock follows the active centre tab (T-143). The active tab is the page made current by a tab
		// click, by the focus moving into it, by setCurrentView or by opening a symbol editor; the focus moving into a
		// dock leaves it. The dock holds the stack "properties.stack": the PropertiesPanel for a sheet view (and any other
		// page), the panel of a symbol editor (SymbolEditor::panel, "<editor>.panel") while that editor is active, each
		// editor's panel kept with its state. The first time in a window that a symbol editor becomes active while the
		// dock is hidden, the dock shows (so its pages are found); after that its visibility stays the user's.
		void setActivePage(QWidget* page);
		QWidget* activePage() const { return m_centreViews->activePage(); }
		// What the Properties dock shows now: the PropertiesPanel or a symbol editor's panel.
		QWidget* propertiesContent() const;

	protected:
		void closeEvent(QCloseEvent* event) override;
		void showEvent(QShowEvent* event) override;
		bool focusNextPrevChild(bool next) override;
		bool event(QEvent* event) override;	// LayoutRequest: the dock title bars (T-167)

	private:
		void addWindowCommands();
		void updateBlockTab();
		// The window follows the centre (CentreViews): a new view's connections, the current view, the active page.
		void connectView(SheetView* view);
		void followCurrentView(SheetView* view);
		void followActivePage(QWidget* page);
		void setUpActions();
		void setUpThemes();
		void updateMode();
		void placeDropped(const QString& definition, const QPoint& grid);
		// Keyboard-only operation: the panes in their order (FocusNavigator).
		std::vector<QWidget*> panes() const;

		ProjectSession* m_session = nullptr;
		ActionHub* m_hub = nullptr;
		FileWorkflow* m_files = nullptr;
		std::unique_ptr<CentreViews> m_centreViews;	// the sheet views and editor tabs of the centre (T-226)
		std::unique_ptr<PageNavigator> m_pageNavigator;	// the document's pages, the report view (T-226)
		std::unique_ptr<PanelDocks> m_docks;	// the panels, their layout and title bars (T-226)
		std::unique_ptr<WindowFeedback> m_feedback;	// failures and Check in the status bar and the Messages panel (T-226)
		std::unique_ptr<SheetToolSet> m_tools;	// the sheet tools and the part actions (T-226)
		std::unique_ptr<MainRibbon> m_mainRibbon;	// the ribbon toolbar, its tabs and the tab colours (T-226)
		std::unique_ptr<WindowCommands> m_commands;	// the window's own commands and actions (T-226)
		bool m_destroying = false;	// set first in the destructor
		FindBar* m_findBar = nullptr;
		CommandPalette* m_palette = nullptr;
		SymbolEditors* m_symbolEditors = nullptr;	// symbol editor tabs and the Symbol ribbon tab (T-118)
		StatusBar* m_status = nullptr;
		UpdateNotice* m_updates = nullptr;
		AppTheme* m_theme = nullptr;
		SimulationControls* m_simulation = nullptr;
		std::unique_ptr<FocusNavigator> m_focus;	// F6, Tab in pane order and the focus frame (T-226)
	};
}
