// @file SimulationControls.h
// @brief The simulation controls of the main window (T-048; 05-editor-architecture section 6, B1): the speed choice
// for sim.start and sim.speed, and Save Recording with a file dialog.
#pragma once

#include "ui/ActionHub.h"
#include <QCoreApplication>
#include <QObject>
#include <vector>

class QAction;
class QMenu;
class QWidget;

namespace CircuitSimulator
{
	// Sets the hub's handlers:
	//   sim.start            runs with the chosen speed (the start of a threaded run)
	//   sim.speed            opens the speed menu (`speedMenu`, object name "menu.sim.speed"); its checkable actions
	//                        "sim.speed.<factor>" (0.1 ... 10) choose the speed, which applies at once while simulating
	//                        (sim.speed) and to the next start
	//   sim.saveRecording    asks for a file (*.stim.json) and runs the command with that path
	class CIRCUIT_SIMULATOR_API SimulationControls : public QObject
	{
		Q_DECLARE_TR_FUNCTIONS(CircuitSimulator::SimulationControls)
	public:
		static const std::vector<double>& speeds();	// 0.1, 0.25, 0.5, 1, 2, 5, 10

		SimulationControls(ActionHub& hub, QWidget* window);

		double speed() const { return m_speed; }
		// Chooses `factor` (one of speeds()) as if picked in the menu; false for another value.
		bool chooseSpeed(double factor);
		QMenu* speedMenu() const { return m_speedMenu; }
		QAction* speedChoice(double factor) const;

	private:
		void saveRecording();
		void updateSpeedText();

		ActionHub& m_hub;
		QWidget* m_window = nullptr;
		QMenu* m_speedMenu = nullptr;
		std::vector<QAction*> m_choices;	// in speeds() order
		double m_speed = 1;
	};
}
