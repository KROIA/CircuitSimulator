// @file MainWindow.h
// @brief Main window of the window app (06-ui-layout, section 1). T-033 slice: a ribbon with File (open, examples)
// and Simulation (start/stop, pause), one sheet view in the centre driven by a ProjectSession, a mode status bar.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ProjectSession.h"
#include "ui/OperateTool.h"
#include <QMainWindow>
#include <memory>

class QAction;
class QLabel;

namespace RibbonWidget
{
	class Ribbon;
	class RibbonTab;
}

namespace CircuitSimulator
{
	class SheetView;

	// Object names (GUI tests): "mainWindow"; ribbon "ribbon" with tabs "ribbon.tab.file" and
	// "ribbon.tab.simulation"; buttons "ribbon.file.open", "ribbon.file.example.latch",
	// "ribbon.file.example.stardelta", "ribbon.sim.start" (start/stop), "ribbon.sim.pause"; the QAction behind each
	// button has the name without "ribbon." ("file.open", "sim.start", ...); the sheet view "sheetView.1"; the
	// status-bar mode label "statusBar.mode".
	// The session runs sim.start threaded (tests switch it off through session()). In simulation mode the view's
	// tool is the operate tool and the Simulation tab is current.
	class CIRCUIT_SIMULATOR_API MainWindow : public QMainWindow
	{
		Q_OBJECT
	public:
		explicit MainWindow(QWidget* parent = nullptr);
		~MainWindow() override;

		ProjectSession& session() { return *m_session; }
		SheetView& sheetView() { return *m_view; }

		// Runs file.open; a failure shows in the status bar. Used by File > Open, the examples and the command line.
		bool openProject(const QString& path);

	private:
		void createRibbon();
		void openWithDialog();
		void startStop();
		void setPaused(bool paused);
		void updateMode();
		void updateTitle();
		void showFailure(const QString& what, const CommandResult& result);

		ProjectSession* m_session = nullptr;
		SheetView* m_view = nullptr;
		std::unique_ptr<OperateTool> m_operateTool;
		RibbonWidget::Ribbon* m_ribbon = nullptr;
		RibbonWidget::RibbonTab* m_fileTab = nullptr;
		RibbonWidget::RibbonTab* m_simulationTab = nullptr;
		QAction* m_open = nullptr;
		QAction* m_latch = nullptr;
		QAction* m_starDelta = nullptr;
		QAction* m_startStop = nullptr;
		QAction* m_pause = nullptr;
		QLabel* m_modeLabel = nullptr;
	};
}
