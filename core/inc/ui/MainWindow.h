// @file MainWindow.h
// @brief Main window of the window app (06-ui-layout, sections 1-3): the ribbon on the action hub, sheet views as
// tabs in the centre driven by a ProjectSession, the panels, a mode status bar.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ProjectSession.h"
#include "ui/ActionHub.h"
#include "ui/BindTool.h"
#include "ui/InsertTools.h"
#include "ui/OperateTool.h"
#include "ui/PlaceTool.h"
#include "ui/SelectTool.h"
#include "ui/WireTool.h"
#include <QMainWindow>
#include <QPointer>
#include <map>
#include <memory>

class QAction;
class QCloseEvent;
class QDockWidget;
class QStackedWidget;
class QToolBar;

namespace RibbonWidget
{
	class Ribbon;
	class RibbonButtonGroup;
	class RibbonTab;
}

namespace CircuitSimulator
{
	class AppearanceEditor;
	class AppTheme;
	class CentreArea;
	class CommandPalette;
	class FileWorkflow;
	class FindBar;
	class FocusFrame;
	class ComponentBrowser;
	class MessagesPanel;
	class PagesPanel;
	class ProjectNavigator;
	class PropertiesPanel;
	class PhasorPanel;
	class ScopePanel;
	class ScriptsPanel;
	class ReportPageView;
	class SheetFormatBox;
	class SheetView;
	class SimulationControls;
	class TestsPanel;
	class StatusBar;
	class SymbolEditors;
	class UpdateNotice;

	// Object names (GUI tests, 06 section 7): "mainWindow"; the ribbon toolbar "ribbon" with the tabs
	// "ribbon.tab.<file|home|insert|view|simulation>" and one button per command "ribbon.<command id>"
	// (the menu buttons "ribbon.file.openRecent" and "ribbon.file.openExample", T-146, see FileWorkflow); the QAction behind a button is named like the command; the panels
	// "dock.library" (the component browser, T-127), "dock.properties" (with the PropertiesPanel, or a symbol editor's pages: setActivePage), "dock.messages" (with the MessagesPanel), "dock.project"; the sheet
	// views "sheetView.<n>" (the first "sheetView.1"); the status bar "statusBar" and its fields (StatusBar).
	// Sheet tabs and split view (T-065, T-126; 06 section 1, 07 section 2): the centre is a CentreArea "centreArea"
	// (below the find bar) of plain document tabs, no dock widgets: tab groups "tabGroup.<n>" in nested splitters, each
	// tab a page, the sheet view "sheetView.<n>" itself. sheetView() is the current view: the focused one, else the
	// one focused last (a click on its tab makes it current too). Each view keeps its own location, selection, tool
	// and zoom; the current one writes the session's context (SheetView::setCurrent). Every view repaints on each
	// published frame. view.split opens the current location in a new view in a new group right of the current view's
	// group, view.splitDown below it (the new view becomes current); view.closeTab (Ctrl+F4) closes the current view
	// and is disabled for the last one (the last tab has no close button either). The three are in the View tab's
	// group "Window". A tab's context menu (CentreArea::createMenu) has Close, Close Others, Split Right and Split Down
	// (a sheet view: a new view of its location; another page moves into the new group) and Move to Other Group. A
	// group whose last tab closes goes, and its splitter collapses. When the session moves to another location (ProjectSession::locationChanged, or the
	// context after a command such as undo or redo differs from the current view), the tab that shows it becomes
	// current, else a new tab opens. file.open, file.new and file.close keep only the first view, on the new
	// project's root. With restoreLayout() the open tabs are saved per project id (AppSettingsStore::openTabs) and
	// restored when the project opens again. A tab below the root is titled with the short instance path, the block
	// and the sheet ("A1/A3 Stage / Sheet 1"). Block navigation (breadcrumb, push in and pop out, view.up, view.down, view.back,
	// view.forward) is per view: SheetView; a new project starts every view's history anew. Their mouse buttons work anywhere
	// in the window (MouseNavigation, T-094). A Messages row jumps
	// through showLocation to the tab and instance path of its location (MessagesPanel::setLocator).
	// Tab reuse (T-145): in edit mode a double click on a block instance, view.down into one and a breadcrumb click
	// (SheetView::enterInstance, enterLevel) raise another tab that shows that block already (any of its sheets for an
	// instance, the same sheet for a breadcrumb level; viewShowing) instead of moving the view; editing is per
	// definition, so any instance path will do. Without such a tab the view moves itself as before. While simulating
	// the view always moves itself: each instance has its own state, and a tab of the block may show another one.
	// view.openInNewTab {instance?} (edit mode; "Open in New Tab", first in the sheet view's context menu of a block
	// instance) opens the instance's block (its first sheet, at the instance's path) in a new tab of the current
	// group, or raises the tab that shows the block already (viewShowing, any sheet); refused with edit.notBlock for no
	// block instance of the current sheet and edit.locked for a locked block no tab shows.
	// Diagnostics go to the Messages panel: Simulation > Check (erc.run) and a failed start show it; failed commands
	// (ActionHub::commandFailed) and failed file workflows (FileWorkflow::failed, which also shows a message box) add
	// rows, through one path (showFailure). A click on the status-bar counts opens the panel.
	// A part opened in the view (a double click with the select tool, SheetView::elementActivated) shows the
	// Properties panel with its tag field focused.
	// Registers the window's commands into the session's registry: view.fit, view.zoomIn, view.zoomOut,
	// view.panel.<library|properties|messages|project> {visible?}, tool.select (the select tool, T-041), tool.wire (the
	// wire tool, T-042), tool.place {definition} (the place tool armed with a part, by id or English name; the
	// action alone re-arms the last part), tool.bind {instance?} (the bind tool armed with a coil or contact, default
	// the only selected instance; enabled for one selected coil or contact, T-043), dialog.settings (SettingsDialog),
	// dialog.projectSettings (ProjectSettingsDialog; OK runs project.setSettings with the changed values, one undo
	// step), help.about.
	// The undo limit follows the application settings (AppSettingsStore::undoLimitChanged). The window loads the
	// standard libraries (:/library/electrical-basics.csim, then :/library/logic-basics.csim, T-198) as the session's
	// first libraries: edit.place embeds from them.
	// Each part of the standard libraries has a window action (PlaceTool::createPartActions) "tool.place.<definition id
	// without braces>"; the part shortcuts (1-0, G, E, T, Q, K, L, M, D) are window shortcuts of these actions. The
	// parts have no ribbon buttons (T-127) except the three Port parts in the Insert tab's group "Block".
	// Component browser (T-127, replaces the Library panel of T-044): "dock.library" (title "Component Browser")
	// holds the ComponentBrowser; insert.part {definition} is tool.place under its name; view.searchParts (key /)
	// focuses its filter field. A part dropped on the view (SheetView::definitionDropped) is placed there with one
	// edit.place and selected. The Insert tab starts with the group "Recently used": the buttons
	// "ribbon.insert.recent.<1..6>" (ComponentBrowser::recentActions, hidden while unused). A theme switch draws the
	// part thumbnails (browser and recent parts) again. restoreLayout() also restores the browser's collapsed sections,
	// which are saved with the layout (AppSettingsStore::componentBrowserCollapsed). Next comes the group "Part" with
	// dialog.newPart (T-119; only when the window has that command).
	// The Insert tab's group "Sheet" has sheet.add and the sheet format dropdown (SheetFormatBox, "ribbon.sheet.format",
	// T-128). The File tab's group "Settings" has dialog.projectProperties, dialog.projectSettings and dialog.settings.
	// The session runs sim.start threaded (tests switch it off through session()). In simulation mode the view's
	// tool is the operate tool, Home and Insert are hidden and the Simulation tab is current; back in edit mode it is
	// the select tool. The active tool's status hint shows in the status bar field "statusBar.hint"; while the bind
	// tool is active the status bar is in bind mode (orange). edit.unbind is enabled for a bound contact in the selection.
	// App theme (T-050): view.theme and the View tab's group "Theme" with the buttons "ribbon.view.theme.<system|
	// light|dark>"; a switch repaints the view and the panels (application palette) and re-colours the ribbon tabs.
	// The Simulation tab's Run group also has the speed menu button "ribbon.sim.speed" and a Recording group with
	// "ribbon.sim.saveRecording", "ribbon.sim.replay" (Replay...) and "ribbon.dialog.saveTestScript" (Save as Test
	// Script..., T-204; SimulationControls).
	// Keyboard-only operation (T-056, I9): the panes are, in this order, the ribbon, the component browser, the Project panel, the sheet view,
	// the Properties panel and the Messages panel (hidden panels are left out). view.nextPanel (F6) and
	// view.previousPanel (Shift+F6) move the focus to the next or previous pane: to the widget there that had it last,
	// else the ribbon's tab bar or the pane's first widget that takes Tab. Tab and Shift+Tab walk the widgets of the
	// panes in the same order (item views in the panels leave Tab to this). The pane holding the focus gets a frame
	// in the theme's selection colour (the widget "focusFrame", focusedPane()). edit.nudgeLeft, edit.nudgeRight,
	// edit.nudgeUp and edit.nudgeDown (Ctrl+arrows) move the selection by one grid step (edit.move, one undo step).
	// The sheet view's keyboard cursor: SheetView. The Project panel "dock.project" (T-074) comes between the component browser and
	// the sheet view in the pane order; view.panel.project {visible?} shows, hides or toggles it (View tab, Panels).
	// Blocks (T-077, 06 section 2): the Block tab "ribbon.tab.block" is visible while the current view shows a block
	// definition other than the root, in edit mode. Its group "Block" has dialog.blockAppearance, the Parameters button
	// "ribbon.dialog.blockParameters" (T-078) and the Lock button "ribbon.block.lock" (T-085: a toggle, checked while
	// the shown block is locked; checking runs block.lock, unchecking block.unlock; a locked block's view stays open
	// until it is left, its tabs are not restored; once left, the Project panel's context menu unlocks it, I-011). The
	// Insert tab's group "Block" has block.new and the three Port parts
	// (their part actions "tool.place.<id>", in, out, bidirectional; not in a category group of their own), its group
	// "Sheet" sheet.add. block.new and block.fromSelection ask for the name first (BlockNameDialog "dialog.blockName",
	// suggested "Block <n>"; Esc changes nothing); block.new then opens the new block, sheet.add the new sheet in the
	// current view. dialog.blockAppearance {definition?} (default: the current block; refused for a part with
	// edit.notBlock, for the root with edit.rootDefinition) opens the AppearanceEditor of the block as a centre tab
	// (addCentreTab: the editor "appearanceEditor.<definition id without braces>" is the page, in the current view's
	// group); an open one is raised. The editor
	// tabs close with their definition, on file.open, file.new and file.close, and with their close button.
	// Find (T-087): view.find (Ctrl+F; Home tab, group "Find") opens the FindBar "findBar" above the sheet tabs; its
	// jumps go through showLocation, a refused one (locked block) through the same path as a refused view.open, and
	// closing it gives the focus back to the current view.
	// Command palette (T-207): view.commandPalette (Ctrl+Shift+P, rebindable; Home tab, group "Find") opens the
	// CommandPalette "dialog.commandPalette" over the centre area; its device jumps go through showLocation, a refused
	// one as the find bar's, and closing it gives the focus back to the current view.
	// Pages (T-157): the Pages panel "dock.pages" (PagesPanel; view.panel.pages, View tab group Panels) lists the
	// document's pages; it is docked on the left below the component browser and shows in the default layout and in a
	// layout saved before it existed. showDocumentPage() opens a page: a sheet in the view that shows it already, else
	// in the current sheet view (its history gets a step; fitted), a report page in the one report view "reportView"
	// (ReportPageView, a centre tab titled like the page's row). The panel's row follows the active centre tab.
	// view.previousPage (Ctrl+Page Up), view.nextPage (Ctrl+Page Down), view.firstPage (Home) and view.lastPage (End)
	// open the page before, after, the first and the last (View tab group Pages: Previous and Next); each is disabled
	// where it would not move. Home and End work only with the focus in a sheet view, the report view or the Pages
	// panel (plain Page Up and Page Down stay view.up and view.down; in the report view they page).
	class CIRCUIT_SIMULATOR_API MainWindow : public QMainWindow
	{
		Q_OBJECT
	public:
		explicit MainWindow(QWidget* parent = nullptr);
		~MainWindow() override;

		ProjectSession& session() { return *m_session; }
		// The current sheet view: the focused one, else the one focused last.
		SheetView& sheetView() { return *m_view; }
		// All sheet views, oldest first.
		const std::vector<SheetView*>& sheetViews() const { return m_views; }
		// The centre: the tab groups holding the sheet views and the editors (T-126).
		CentreArea& centreArea() { return *m_centre; }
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
		PropertiesPanel& propertiesPanel() { return *m_properties; }
		RibbonWidget::Ribbon& ribbon() { return *m_ribbon; }
		MessagesPanel& messages() { return *m_messages; }
		StatusBar& status() { return *m_status; }
		SimulationControls& simulationControls() { return *m_simulation; }
		FileWorkflow& files() { return *m_files; }
		// The update check and its status-bar notice (T-223); the app starts the daily check, the window does not.
		UpdateNotice& updates() { return *m_updates; }
		AppTheme& appTheme() { return *m_theme; }
		ComponentBrowser& componentBrowser() { return *m_library; }
		SheetFormatBox& sheetFormatBox() { return *m_sheetFormat; }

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
		static constexpr int kLayoutVersion = 1;	// QMainWindow::saveState version; 0 before T-159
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
		ProjectNavigator& projectNavigator() { return *m_navigator; }
		// The Pages panel and the report view (T-157); null while no report page was opened.
		PagesPanel& pagesPanel() { return *m_pages; }
		// The Scope panel (dock.scope, T-173).
		ScopePanel& scopePanel() { return *m_scope; }
		// The Scripts panel (dock.scripts, T-206): the macro editor.
		ScriptsPanel& scriptsPanel() { return *m_scripts; }
		// The Tests panel (dock.tests, T-206): the scenario tests and their results.
		TestsPanel& testsPanel() { return *m_tests; }
		// The Phasors panel (dock.phasor, T-177).
		PhasorPanel& phasorPanel() { return *m_phasor; }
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
		QWidget* activePage() const { return m_activePage; }
		// What the Properties dock shows now: the PropertiesPanel or a symbol editor's panel.
		QWidget* propertiesContent() const;

	protected:
		void closeEvent(QCloseEvent* event) override;
		void showEvent(QShowEvent* event) override;
		bool focusNextPrevChild(bool next) override;
		bool event(QEvent* event) override;	// LayoutRequest: the dock title bars (T-167)

	private:
		void addWindowCommands();
		void addPanel(const QString& name, const QString& title, Qt::DockWidgetArea area);
		// The panels without a saved layout (restoreLayout); the dock sizes once the window is laid out
		// (applyDefaultSizes, from showEvent when it is still hidden).
		void applyDefaultLayout();
		void applyDefaultSizes();
		// view.panel.<name> {visible?} for the dock m_panels[name].
		void addPanelCommand(const char* name, const char* title, const char* description);
		// Blocks (T-077): the name dialog's handlers, the Block tab's visibility, the editor tabs.
		void setUpBlockActions();
		void updateBlockTab();
		void closeAppearanceEditors(bool all);
		// The tab menu's close and split of `page` (CentreArea::closeRequested, splitRequested).
		void closePage(QWidget* page);
		void splitPage(QWidget* page, Qt::Orientation orientation);
		// Sheet tabs: a new view (a tab of the current view's group, or in a new group beside `splitFrom`'s: right of
		// it for Qt::Horizontal, below for Qt::Vertical); closing; the current view.
		SheetView* addView(const QUuid& block, Id sheet, SheetView* splitFrom, const InstancePath& path = {}, Qt::Orientation split = Qt::Horizontal);
		bool closeView(SheetView* view);
		void setCurrentView(SheetView* view);
		// Titles and close buttons of the tabs, the enabled state of view.closeTab.
		void updateTabs();
		QString tabTitle(const SheetView& view) const;
		// After a command: a replaced project resets the tabs; another location shows its tab.
		void followSession(const QString& id);
		void resetViews();
		void saveTabs() const;
		void restoreTabs();
		void setUpActions();
		void createRibbon();
		void setUpThemes();
		RibbonWidget::RibbonTab* addTab(const QString& name, const QString& title);
		void addButtons(RibbonWidget::RibbonButtonGroup* group, const QStringList& ids);
		void check();
		void updateMode();
		void showFailure(const QString& what, const QString& command, const CommandResult& result);
		// A refused move into a locked block (T-085): status bar and Messages panel, as a failed view.open.
		void showLockRefusal(const Diagnostic& diagnostic);
		void showMessages();
		void showProperties();
		void placeDropped(const QString& definition, const QPoint& grid);
		// Keyboard-only operation: the panes in their order, the pane of a widget, where F6 puts the focus in a pane.
		std::vector<QWidget*> panes() const;
		QWidget* paneOf(const QWidget* widget) const;
		QWidget* focusTarget(QWidget* pane) const;
		void focusPanel(int step);
		void giveFocus(QWidget* widget, Qt::FocusReason reason);
		void updateFocusFrame();
		// Pages (T-157): the panel's row follows the active centre tab; the report view follows a rebuild of the pages.
		void updateShownPage();
		void followPages();
		// The title block's page (T-166): every sheet view gets its sheet's page in the document from the Pages panel
		// (SheetView::setDocumentPage), when its sheet has a format with paper; schedulePageNumbers() does it once in
		// the next event loop pass (document changes, moves, a rebuild of the pages).
		void updatePageNumbers();
		void schedulePageNumbers();
		void scheduleDockTitleBars();
		// The page view.previousPage, view.nextPage, view.firstPage or view.lastPage (`step` -1, 1, -2, 2) opens; -1 none.
		int pageTarget(int step);
		void addPageCommands();

		ProjectSession* m_session = nullptr;
		ActionHub* m_hub = nullptr;
		FileWorkflow* m_files = nullptr;
		SheetView* m_view = nullptr;	// the current one of m_views
		std::vector<SheetView*> m_views;
		CentreArea* m_centre = nullptr;
		int m_nextViewNumber = 1;
		QUuid m_tabsProject;	// the project the open tabs belong to (saveTabs)
		PropertiesPanel* m_properties = nullptr;
		QStackedWidget* m_propertiesStack = nullptr;	// T-143: the PropertiesPanel and the symbol editors' panels
		QPointer<QWidget> m_activePage;
		bool m_symbolPagesShown = false;	// T-143: the dock was shown for a symbol editor once
		std::unique_ptr<OperateTool> m_operateTool;
		std::unique_ptr<SelectTool> m_selectTool;
		std::unique_ptr<WireTool> m_wireTool;
		std::unique_ptr<PlaceTool> m_placeTool;
		std::unique_ptr<BindTool> m_bindTool;
		std::unique_ptr<InsertTools> m_insertTools;	// labels and drawing (T-113)
		std::vector<PlaceTool::PartAction> m_partActions;
		std::map<QString, QDockWidget*> m_panels;	// by name: library, properties, messages
		RibbonWidget::Ribbon* m_ribbon = nullptr;
		RibbonWidget::RibbonTab* m_homeTab = nullptr;
		RibbonWidget::RibbonTab* m_insertTab = nullptr;
		RibbonWidget::RibbonTab* m_simulationTab = nullptr;
		RibbonWidget::RibbonTab* m_blockTab = nullptr;
		ProjectNavigator* m_navigator = nullptr;
		PagesPanel* m_pages = nullptr;
		ScopePanel* m_scope = nullptr;
		ScriptsPanel* m_scripts = nullptr;
		TestsPanel* m_tests = nullptr;
		PhasorPanel* m_phasor = nullptr;
		bool m_phasorPlaced = false;	// T-177: tabbed with Properties on its first show, or placed by a saved layout
		bool m_pageNumbersPending = false;
		bool m_dockTitleBarsPending = false;
		bool m_destroying = false;	// set first in the destructor
		QPointer<ReportPageView> m_reportView;
		FindBar* m_findBar = nullptr;
		CommandPalette* m_palette = nullptr;
		std::map<QUuid, QPointer<AppearanceEditor>> m_appearanceTabs;	// by definition
		SymbolEditors* m_symbolEditors = nullptr;	// symbol editor tabs and the Symbol ribbon tab (T-118)
		MessagesPanel* m_messages = nullptr;
		StatusBar* m_status = nullptr;
		UpdateNotice* m_updates = nullptr;
		AppTheme* m_theme = nullptr;
		bool m_saveLayout = false;
		bool m_defaultSizesPending = false;
		SimulationControls* m_simulation = nullptr;
		ComponentBrowser* m_library = nullptr;
		SheetFormatBox* m_sheetFormat = nullptr;
		QToolBar* m_ribbonBar = nullptr;
		FocusFrame* m_focusFrame = nullptr;
		std::map<QWidget*, QPointer<QWidget>> m_lastFocus;	// by pane
	};
}
