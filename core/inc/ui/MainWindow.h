// @file MainWindow.h
// @brief Main window of the window app (06-ui-layout, sections 1-3): the ribbon on the action hub, one sheet view in
// the centre driven by a ProjectSession, the panels, a mode status bar.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ProjectSession.h"
#include "ui/ActionHub.h"
#include "ui/OperateTool.h"
#include "ui/PlaceTool.h"
#include "ui/SelectTool.h"
#include "ui/WireTool.h"
#include <QMainWindow>
#include <map>
#include <memory>

class QAction;
class QDockWidget;

namespace RibbonWidget
{
	class Ribbon;
	class RibbonButtonGroup;
	class RibbonTab;
}

namespace CircuitSimulator
{
	class AppTheme;
	class FileWorkflow;
	class MessagesPanel;
	class PropertiesPanel;
	class SheetView;
	class StatusBar;

	// Object names (GUI tests, 06 section 7): "mainWindow"; the ribbon toolbar "ribbon" with the tabs
	// "ribbon.tab.<file|home|insert|view|simulation>" and one button per command "ribbon.<command id>"
	// (the examples: "ribbon.file.example.latch", "ribbon.file.example.stardelta"; the recent files menu button
	// "ribbon.file.openRecent", see FileWorkflow); the QAction behind a button is named like the command; the panels
	// "dock.library", "dock.properties" (with the PropertiesPanel), "dock.messages" (with the MessagesPanel); the sheet
	// view "sheetView.1"; the status bar "statusBar" and its fields (StatusBar).
	// Diagnostics go to the Messages panel: Simulation > Check (erc.run) and a failed start show it; failed commands
	// (ActionHub::commandFailed) and failed file workflows (FileWorkflow::failed, which also shows a message box) add
	// rows, through one path (showFailure). A click on the status-bar counts opens the panel.
	// A part opened in the view (a double click with the select tool, SheetView::elementActivated) shows the
	// Properties panel with its tag field focused.
	// Registers the window's commands into the session's registry: view.fit, view.zoomIn, view.zoomOut,
	// view.panel.<library|properties|messages> {visible?}, tool.select (the select tool, T-041), tool.wire (the
	// wire tool, T-042), tool.place {definition} (the place tool armed with a part, by id or English name; the
	// action alone re-arms the last part), tool.bind (disabled until T-043), help.about. The window loads the
	// standard library (:/library/electrical-basics.csim) as the session's library: edit.place embeds from it.
	// The Insert tab has one button per part of the standard library, one group per category (PlaceTool::
	// createPartActions): the action "tool.place.<definition id without braces>", its button
	// "ribbon.tool.place.<definition id without braces>"; the part shortcuts (1-0, G, E, T, Q, K, L, M, D) are
	// window shortcuts of these actions.
	// The session runs sim.start threaded (tests switch it off through session()). In simulation mode the view's
	// tool is the operate tool, Home and Insert are hidden and the Simulation tab is current; back in edit mode it is
	// the select tool. The active tool's status hint shows in the status bar field "statusBar.hint".
	// App theme (T-050): view.theme and the View tab's group "Theme" with the buttons "ribbon.view.theme.<system|
	// light|dark>"; a switch repaints the view and the panels (application palette) and re-colours the ribbon tabs.
	class CIRCUIT_SIMULATOR_API MainWindow : public QMainWindow
	{
		Q_OBJECT
	public:
		explicit MainWindow(QWidget* parent = nullptr);
		~MainWindow() override;

		ProjectSession& session() { return *m_session; }
		SheetView& sheetView() { return *m_view; }
		ActionHub& actionHub() { return *m_hub; }
		PropertiesPanel& propertiesPanel() { return *m_properties; }
		RibbonWidget::Ribbon& ribbon() { return *m_ribbon; }
		MessagesPanel& messages() { return *m_messages; }
		StatusBar& status() { return *m_status; }
		FileWorkflow& files() { return *m_files; }
		AppTheme& appTheme() { return *m_theme; }

		// Opens through the file workflow (save prompt, lock; a failure in a message box and the Messages panel); a
		// resource path opens as an untitled copy. Used by the examples and the command line.
		bool openProject(const QString& path);

	private:
		void addWindowCommands();
		void addPanel(const QString& name, const QString& title, Qt::DockWidgetArea area);
		void setUpActions();
		void createRibbon();
		void setUpThemes();
		RibbonWidget::RibbonTab* addTab(const QString& name, const QString& title);
		void addButtons(RibbonWidget::RibbonButtonGroup* group, const QStringList& ids);
		void check();
		void updateMode();
		void showFailure(const QString& what, const QString& command, const CommandResult& result);
		void showMessages();
		void showProperties();

		ProjectSession* m_session = nullptr;
		ActionHub* m_hub = nullptr;
		FileWorkflow* m_files = nullptr;
		SheetView* m_view = nullptr;
		PropertiesPanel* m_properties = nullptr;
		std::unique_ptr<OperateTool> m_operateTool;
		std::unique_ptr<SelectTool> m_selectTool;
		std::unique_ptr<WireTool> m_wireTool;
		std::unique_ptr<PlaceTool> m_placeTool;
		std::vector<PlaceTool::PartAction> m_partActions;
		std::map<QString, QDockWidget*> m_panels;	// by name: library, properties, messages
		RibbonWidget::Ribbon* m_ribbon = nullptr;
		RibbonWidget::RibbonTab* m_homeTab = nullptr;
		RibbonWidget::RibbonTab* m_insertTab = nullptr;
		RibbonWidget::RibbonTab* m_simulationTab = nullptr;
		QAction* m_latch = nullptr;
		QAction* m_starDelta = nullptr;
		MessagesPanel* m_messages = nullptr;
		StatusBar* m_status = nullptr;
		AppTheme* m_theme = nullptr;
	};
}
