// @file MainWindow.h
// @brief Main window of the window app (06-ui-layout, sections 1-3): the ribbon on the action hub, one sheet view in
// the centre driven by a ProjectSession, the panels, a mode status bar.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ProjectSession.h"
#include "ui/ActionHub.h"
#include "ui/OperateTool.h"
#include "ui/SelectTool.h"
#include <QMainWindow>
#include <map>
#include <memory>

class QAction;
class QDockWidget;
class QLabel;

namespace RibbonWidget
{
	class Ribbon;
	class RibbonButtonGroup;
	class RibbonTab;
}

namespace CircuitSimulator
{
	class SheetView;

	// Object names (GUI tests, 06 section 7): "mainWindow"; the ribbon toolbar "ribbon" with the tabs
	// "ribbon.tab.<file|home|insert|view|simulation>" and one button per command "ribbon.<command id>"
	// (the examples: "ribbon.file.example.latch", "ribbon.file.example.stardelta"); the QAction behind a button is
	// named like the command; the panels "dock.library", "dock.properties", "dock.messages"; the sheet view
	// "sheetView.1"; the status-bar mode label "statusBar.mode".
	// Registers the window's commands into the session's registry: view.fit, view.zoomIn, view.zoomOut,
	// view.panel.<library|properties|messages> {visible?}, tool.select (the select tool, T-041), tool.wire and
	// tool.bind (disabled until their tools exist), help.about.
	// The session runs sim.start threaded (tests switch it off through session()). In simulation mode the view's
	// tool is the operate tool, Home and Insert are hidden and the Simulation tab is current; back in edit mode it is
	// the select tool. The view's status hints go to the status bar.
	class CIRCUIT_SIMULATOR_API MainWindow : public QMainWindow
	{
		Q_OBJECT
	public:
		explicit MainWindow(QWidget* parent = nullptr);
		~MainWindow() override;

		ProjectSession& session() { return *m_session; }
		SheetView& sheetView() { return *m_view; }
		ActionHub& actionHub() { return *m_hub; }
		RibbonWidget::Ribbon& ribbon() { return *m_ribbon; }

		// Runs file.open; a failure shows in the status bar. Used by File > Open, the examples and the command line.
		bool openProject(const QString& path);

	private:
		void addWindowCommands();
		void addPanel(const QString& name, const QString& title, Qt::DockWidgetArea area);
		void setUpActions();
		void createRibbon();
		RibbonWidget::RibbonTab* addTab(const QString& name, const QString& title);
		void addButtons(RibbonWidget::RibbonButtonGroup* group, const QStringList& ids);
		void openWithDialog();
		void save();
		void check();
		void updateMode();
		void updateTitle();
		void showFailure(const QString& what, const CommandResult& result);

		ProjectSession* m_session = nullptr;
		ActionHub* m_hub = nullptr;
		SheetView* m_view = nullptr;
		std::unique_ptr<OperateTool> m_operateTool;
		std::unique_ptr<SelectTool> m_selectTool;
		std::map<QString, QDockWidget*> m_panels;	// by name: library, properties, messages
		RibbonWidget::Ribbon* m_ribbon = nullptr;
		RibbonWidget::RibbonTab* m_homeTab = nullptr;
		RibbonWidget::RibbonTab* m_insertTab = nullptr;
		RibbonWidget::RibbonTab* m_simulationTab = nullptr;
		QAction* m_latch = nullptr;
		QAction* m_starDelta = nullptr;
		QLabel* m_modeLabel = nullptr;
	};
}
