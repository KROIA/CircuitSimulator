// @file SimulationControls.h
// @brief The simulation controls of the main window (T-048; 05-editor-architecture section 6, B1): the speed choice
// for sim.start and sim.speed, Run Until, the Pause When menu (T-182) and Save Recording with a file dialog.
#pragma once

#include "ui/ActionHub.h"
#include <QCoreApplication>
#include <QObject>
#include <vector>

class QAction;
class QDialog;
class QMenu;
class QWidget;

namespace CircuitSimulator
{
	// Sets the hub's handlers:
	//   sim.start            runs with the chosen speed (the start of a threaded run)
	//   sim.speed            opens the speed menu (`speedMenu`, object name "menu.sim.speed"); its checkable actions
	//                        "sim.speed.<factor>" (0.01 ... 10, and "sim.speed.0" As fast as possible) choose the speed,
	//                        which applies at once while simulating (sim.speed) and to the next start
	//   dialog.runUntil      (registered here; simulation mode) opens the Run Until dialog "dialog.runUntil": a time
	//                        ("dialog.runUntil.byTime", "dialog.runUntil.time" in s, default now + 1 s) or a signal
	//                        condition ("dialog.runUntil.bySignal", ".signal", ".value", ".tolerance"); OK
	//                        ("dialog.runUntil.ok") runs sim.runUntil at the set speed and closes it, a refusal stays in
	//                        the dialog ("dialog.runUntil.message")
	//   sim.pauseWhen        opens the Pause When menu (`pauseWhenMenu`, "menu.sim.pauseWhen"), rebuilt after every command:
	//                        "sim.pauseWhen.protectionTrip" (checkable: any protection trip), one checked entry
	//                        "sim.pauseWhen.condition.<index>" per signal condition (unchecking removes it),
	//                        "sim.pauseWhen.add" (the dialog "dialog.pauseWhen": signal, value, tolerance; OK runs
	//                        sim.pauseWhen) and "sim.pauseWhen.clear" (sim.clearPauseWhen)
	//   sim.saveRecording    asks for a file (*.stim.json) and runs the command with that path
	//   sim.replay           (T-204, Simulation > Recording "Replay...") asks for a stimulus file and runs replay()
	//   dialog.saveTestScript (registered here; simulation mode; "Save as Test Script...") asks for a .test.js file and
	//                        runs saveTestScript()
	// When a run stops by itself (time reached, a pause condition), the hub refreshes, so Pause and Single Step follow.
	class CIRCUIT_SIMULATOR_API SimulationControls : public QObject
	{
		Q_DECLARE_TR_FUNCTIONS(CircuitSimulator::SimulationControls)
	public:
		// 0.01, 0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, then SimulationRunner::asFastAsPossible (0)
		static const std::vector<double>& speeds();

		SimulationControls(ActionHub& hub, QWidget* window);

		double speed() const { return m_speed; }
		// Chooses `factor` (one of speeds()) as if picked in the menu; false for another value.
		bool chooseSpeed(double factor);
		QMenu* speedMenu() const { return m_speedMenu; }
		QAction* speedChoice(double factor) const;
		QMenu* pauseWhenMenu() const { return m_pauseWhenMenu; }

		// Opens the Run Until dialog (an open one is closed first); window-modal, deleted on close.
		QDialog* openRunUntil();
		// Opens the dialog that adds a Pause When signal condition.
		QDialog* openAddPauseWhen();
		// Replays the stimulus file `path` at the chosen speed (sim.replay): when editing it starts the run, while
		// simulating it restarts it from 0. What the file dialog of Replay... runs.
		CommandResult replay(const QString& path);
		// Saves the recording as a scenario test script (sim.saveRecording {format: script}).
		CommandResult saveTestScript(const QString& path);

		// The text of a Pause When entry in the UI language: "Q1.output = true", "Any protection trip".
		static QString conditionText(const PauseWhen& entry);
		// What the last run paused at, for the status bar ("Q1.output = true", "X1 tripped"); empty when nothing.
		static QString pauseHitText(const CommandContext& context);

	private:
		void saveRecording();
		void updateSpeedText();
		void rebuildPauseWhenMenu();

		ActionHub& m_hub;
		QWidget* m_window = nullptr;
		QMenu* m_speedMenu = nullptr;
		QMenu* m_pauseWhenMenu = nullptr;
		std::vector<QAction*> m_choices;	// in speeds() order
		double m_speed = 1;
		bool m_running = false;	// the runner ran at the last frame
	};
}
