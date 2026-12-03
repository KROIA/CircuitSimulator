// @file CentreViews.h
// @brief The sheet views and the editor tabs of the main window's centre (06-ui-layout section 1, T-226): adding,
// closing, splitting and reusing tabs, the current view and the active page, the open tabs per project, the
// appearance editors.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/CommandRegistry.h"
#include "commands/InstancePaths.h"
#include "model/Diagnostic.h"
#include "render/Theme.h"
#include <QObject>
#include <QPointer>
#include <QUuid>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	class ActionHub;
	class AppearanceEditor;
	class CentreArea;
	class ProjectSession;
	class SheetTool;
	class SheetView;
	class SymbolEditors;

	// The pages of the CentreArea the window builds: the sheet views "sheetView.<n>" (the first made at once by the
	// window: setCurrentView(addView(...))), the appearance editors and the other pages added with addCentreTab. The
	// window follows through the signals, all emitted synchronously; it connects currentViewChanged and
	// activePageChanged before the first addView. The late setters give it what the window makes later.
	// Sheet tabs and split view (T-065, T-126; 06 section 1, 07 section 2): the centre is a CentreArea "centreArea"
	// (below the find bar) of plain document tabs, no dock widgets: tab groups "tabGroup.<n>" in nested splitters, each
	// tab a page, the sheet view "sheetView.<n>" itself. The current view (MainWindow::sheetView) is the focused one,
	// else the one focused last (a click on its tab makes it current too). Each view keeps its own location, selection,
	// tool and zoom; the current one writes the session's context (SheetView::setCurrent). Every view repaints on each
	// published frame. view.split opens the current location in a new view in a new group right of the current view's
	// group, view.splitDown below it (the new view becomes current); view.closeTab (Ctrl+F4) closes the current view
	// and is disabled for the last one (the last tab has no close button either). The three are in the View tab's group
	// "Window". A tab's context menu (CentreArea::createMenu) has Close, Close Others, Split Right and Split Down (a
	// sheet view: a new view of its location; another page moves into the new group) and Move to Other Group. A group
	// whose last tab closes goes, and its splitter collapses. When the session moves to another location
	// (ProjectSession::locationChanged, or the context after a command such as undo or redo differs from the current
	// view), the tab that shows it becomes current, else a new tab opens. file.open, file.new and file.close keep only
	// the first view, on the new project's root. With MainWindow::restoreLayout() the open tabs are saved per project
	// id (AppSettingsStore::openTabs) and restored when the project opens again. A tab below the root is titled with
	// the short instance path, the block and the sheet ("A1/A3 Stage / Sheet 1"). Block navigation (breadcrumb, push in
	// and pop out, view.up, view.down, view.back, view.forward) is per view: SheetView; a new project starts every
	// view's history anew. A Messages row jumps through showLocation to the tab and instance path of its location
	// (MessagesPanel::setLocator).
	// Tab reuse (T-145): in edit mode a double click on a block instance, view.down into one and a breadcrumb click
	// (SheetView::enterInstance, enterLevel) raise another tab that shows that block already (any of its sheets for an
	// instance, the same sheet for a breadcrumb level; viewShowing) instead of moving the view; editing is per
	// definition, so any instance path will do. Without such a tab the view moves itself as before. While simulating
	// the view always moves itself: each instance has its own state, and a tab of the block may show another one.
	// view.openInNewTab {instance?} (edit mode; "Open in New Tab", first in the sheet view's context menu of a block
	// instance) opens the instance's block (its first sheet, at the instance's path) in a new tab of the current group,
	// or raises the tab that shows the block already (viewShowing, any sheet); refused with edit.notBlock for no block
	// instance of the current sheet and edit.locked for a locked block no tab shows.
	// Appearance editors (T-077): openAppearanceEditor opens the AppearanceEditor of a block (dialog.blockAppearance,
	// WindowCommands) as a centre tab (addCentreTab: the editor "appearanceEditor.<definition id without braces>" is
	// the page, in the current view's group); an open one is raised. The editor tabs close with their definition, on
	// file.open, file.new and file.close, and with their close button.
	class CIRCUIT_SIMULATOR_API CentreViews : public QObject
	{
		Q_OBJECT

	public:
		CentreViews(ProjectSession& session, CentreArea& centre);
		~CentreViews() override;

		// view.split, view.splitDown, view.closeTab and view.openInNewTab (T-065, T-145).
		static void addCommands(CommandRegistry& registry, std::function<CentreViews*()> views);
		// The enabled condition of view.openInNewTab: one block instance selected (T-145).
		void installActions(ActionHub& hub);

		// Late setters: the hub (null while there is none, and when the window closes), the symbol editors, the tool a
		// new view gets (none before the tools exist), the theme of new views and appearance editors (applied to the
		// open ones), and whether the open tabs are saved and restored per project (once the layout was restored).
		void setActionHub(ActionHub* hub);
		void setSymbolEditors(SymbolEditors* editors);
		void setToolChooser(std::function<SheetTool*()> chooser);
		void setTheme(Theme::Kind kind);
		void setTabsPersistent(bool persistent);

		CentreArea& centre() const { return m_centre; }
		// The current sheet view: the focused one, else the one focused last.
		SheetView* currentView() const { return m_view; }
		// All sheet views, oldest first.
		const std::vector<SheetView*>& views() const { return m_views; }

		// A new view (a tab of the current view's group, or in a new group beside `splitFrom`'s: right of it for
		// Qt::Horizontal, below for Qt::Vertical); viewAdded.
		SheetView* addView(const QUuid& block, Id sheet, SheetView* splitFrom, const InstancePath& path = {}, Qt::Orientation split = Qt::Horizontal);
		// Closes `view` unless it is the last one (deleted later); false when it did not close.
		bool closeView(SheetView* view);
		// Makes `view` current; currentViewChanged.
		void setCurrentView(SheetView* view);
		// Raises the tab of `view`, makes it current and gives it the focus.
		void activateView(SheetView& view);
		// MainWindow::showLocation; a refused locked block emits lockRefused.
		SheetView* showLocation(const QUuid& block, Id sheet, const InstancePath& path = {});
		// MainWindow::viewShowing (T-145).
		SheetView* viewShowing(const SheetView* except, const QUuid& block, Id sheet, const InstancePath& path, bool anySheet) const;
		// A page in the centre: a tab of the current view's group, made current there.
		void addCentreTab(QWidget* widget, const QString& title);
		// The tab menu's close and split of `page` (CentreArea::closeRequested, splitRequested).
		void closePage(QWidget* page);
		void splitPage(QWidget* page, Qt::Orientation orientation);
		// Titles and close buttons of the tabs, the enabled state of view.closeTab.
		void updateTabs();
		// After a command: a replaced project resets the tabs; another location shows its tab.
		void followSession(const QString& id);
		// The open tabs of the current project into the application settings (with setTabsPersistent).
		void saveTabs() const;
		// Every view fits its sheet again at its location (a replaced project).
		void refit();
		// The application's focus moved to `now`: the focused view becomes current, a centre page active.
		void followFocus(QWidget* now);

		// The open appearance editor of `definition`; null when none is open.
		AppearanceEditor* appearanceEditor(const QUuid& definition) const;
		// Opens (or raises) the appearance editor of the block `definition`; null for no block or the root.
		AppearanceEditor* openAppearanceEditor(const QUuid& definition);
		// Closes the editors of deleted blocks, or all of them.
		void closeAppearanceEditors(bool all);

		// The active centre page (T-143); activePageChanged.
		void setActivePage(QWidget* page);
		QWidget* activePage() const { return m_activePage; }

	signals:
		void currentViewChanged(SheetView* view);
		void activePageChanged(QWidget* page);
		// A new view, before addView returns.
		void viewAdded(SheetView* view);
		// A view was pushed into or out of a block (T-070); its tab title is updated already.
		void viewLocationMoved(SheetView* view);
		// A move into a locked block was refused (T-085).
		void lockRefused(const Diagnostic& diagnostic);
		// `page` (not a sheet view) is about to be removed and deleted.
		void pageClosing(QWidget* page);
		// Another project: the appearance editors are closed, the symbol editors and the views not yet.
		void resetting();

	private:
		QString tabTitle(const SheetView& view) const;
		void resetViews();
		void restoreTabs();

		ProjectSession& m_session;
		CentreArea& m_centre;
		ActionHub* m_hub = nullptr;
		SymbolEditors* m_symbolEditors = nullptr;
		std::function<SheetTool*()> m_toolChooser;
		std::optional<Theme::Kind> m_theme;
		bool m_tabsPersistent = false;
		SheetView* m_view = nullptr;	// the current one of m_views
		std::vector<SheetView*> m_views;
		int m_nextViewNumber = 1;
		QUuid m_tabsProject;	// the project the open tabs belong to (saveTabs)
		std::map<QUuid, QPointer<AppearanceEditor>> m_appearanceTabs;	// by definition
		QPointer<QWidget> m_activePage;
	};
}
