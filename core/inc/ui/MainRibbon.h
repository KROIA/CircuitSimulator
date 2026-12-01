// @file MainRibbon.h
// @brief The main window's ribbon (06-ui-layout section 2, T-226): the toolbar "ribbon" with its tabs, groups and
// buttons on the action hub, the Block tab's visibility, the mode's tabs, the Theme group and the tab colours.
#pragma once

#include "CircuitSimulator_base.h"
#include "render/Theme.h"
#include <QCoreApplication>
#include <QString>
#include <QStringList>
#include <functional>

class QMainWindow;
class QToolBar;

namespace RibbonWidget
{
	class Ribbon;
	class RibbonButtonGroup;
	class RibbonTab;
}

namespace CircuitSimulator
{
	class ActionHub;
	class AppTheme;
	class ComponentBrowser;
	class FileWorkflow;
	class ProjectSession;
	class SheetFormatBox;
	class SheetToolSet;
	class SheetView;
	class SymbolEditors;

	// The tabs "ribbon.tab.<name>" (file, home, insert, view, simulation, tools, block, symbol) and one button per
	// command "ribbon.<command id>" (see MainWindow). Built once the hub has its actions and the window its shortcuts
	// (build); the Theme group comes last in the View tab (addThemeGroup). The widgets are the window's children.
	// The Insert tab starts with the group "Recently used": the buttons "ribbon.insert.recent.<1..6>"
	// (ComponentBrowser::recentActions, hidden while unused); a theme switch draws the recent parts again. Next comes
	// the group "Part" with dialog.newPart (T-119; only when the window has that command). The Insert tab's group
	// "Block" has block.new and the three Port parts (their part actions "tool.place.<id>", in, out, bidirectional; not
	// in a category group of their own); its group "Sheet" has sheet.add and the sheet format dropdown (SheetFormatBox,
	// "ribbon.sheet.format", T-128). The File tab's group "Settings" has dialog.projectProperties,
	// dialog.projectSettings and dialog.settings. The Home tab's group "Find" has view.find and view.commandPalette.
	// In simulation mode (setSimulating) Home and Insert are hidden and the Simulation tab is current. The Simulation
	// tab's Run group also has the speed menu button "ribbon.sim.speed" and a Recording group with
	// "ribbon.sim.saveRecording", "ribbon.sim.replay" (Replay...) and "ribbon.dialog.saveTestScript" (Save as Test
	// Script..., T-204; SimulationControls).
	// Theme (T-050): the View tab's group "Theme" with the buttons "ribbon.view.theme.<system|light|dark>"; setTheme
	// re-colours the ribbon tabs.
	// Blocks (T-077, 06 section 2): the Block tab "ribbon.tab.block" is visible while the current view shows a block
	// definition other than the root, in edit mode (updateBlockTab). Its group "Block" has dialog.blockAppearance, the
	// Parameters button "ribbon.dialog.blockParameters" (T-078) and the Lock button "ribbon.block.lock" (T-085,
	// WindowCommands).
	class CIRCUIT_SIMULATOR_API MainRibbon
	{
		Q_DECLARE_TR_FUNCTIONS(CircuitSimulator::MainRibbon)

	public:
		// `currentView`: the sheet view the Block tab follows.
		MainRibbon(QMainWindow& window, ProjectSession& session, ActionHub& hub, std::function<const SheetView*()> currentView);
		~MainRibbon();

		// The toolbar and the tabs; also ExportTools, LibraryTools and the Renumber dialog's commands (window children).
		void build(FileWorkflow& files, ComponentBrowser& browser, const SheetToolSet& tools, SymbolEditors& editors);
		// The View tab's group "Theme" (AppTheme's actions); keeps the library's tab style sheet for setTheme.
		void addThemeGroup(AppTheme& theme);
		// BUG-4: the tab colours of the theme (on the library's own style sheet).
		void setTheme(Theme::Kind kind);
		// Home and Insert hidden while simulating, the Simulation tab current.
		void setSimulating(bool simulating);
		// The Block tab is visible while the current view shows a block below the root, in edit mode.
		void updateBlockTab();
		// False until the ribbon is built.
		bool blockTabVisible() const;
		// The dropdown reads the hub: it goes before the hub.
		void deleteSheetFormat();

		QToolBar* bar() const { return m_bar; }
		RibbonWidget::Ribbon* ribbon() const { return m_ribbon; }
		SheetFormatBox* sheetFormat() const { return m_sheetFormat; }

	private:
		RibbonWidget::RibbonTab* addTab(const QString& name, const QString& title);
		void addButtons(RibbonWidget::RibbonButtonGroup* group, const QStringList& ids);

		QMainWindow& m_window;
		ProjectSession& m_session;
		ActionHub& m_hub;
		std::function<const SheetView*()> m_currentView;
		QToolBar* m_bar = nullptr;
		RibbonWidget::Ribbon* m_ribbon = nullptr;
		RibbonWidget::RibbonTab* m_homeTab = nullptr;
		RibbonWidget::RibbonTab* m_insertTab = nullptr;
		RibbonWidget::RibbonTab* m_simulationTab = nullptr;
		RibbonWidget::RibbonTab* m_blockTab = nullptr;
		SheetFormatBox* m_sheetFormat = nullptr;
		QString m_libraryStyle;	// the tab widget's style sheet from the library (BUG-4)
	};
}
