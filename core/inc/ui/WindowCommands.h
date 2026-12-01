// @file WindowCommands.h
// @brief The main window's own commands and action wiring (T-226): view and find commands, the nudges, the settings,
// project, block and about dialogs, the block actions (name dialog, Lock), the simulation actions (pause, step,
// snapshots and the snapshot menu), the overlay switches and the output tools.
#pragma once

#include "CircuitSimulator_base.h"
#include <QObject>
#include <functional>

namespace CircuitSimulator
{
	class ActionHub;
	class MainWindow;
	class ProjectSession;

	// Works on the window's public API only, read when a command or action runs (not when it is installed), so it may
	// be made before the window's parts. Its commands and actions hold the window, not this object; dialogs and the
	// snapshot menu ("menu.sim.restore", its entries "sim.restore.<k>") are the window's children. The window calls,
	// in this order: addCommands() where it registers its commands (before the action hub), installClipboard() first
	// among the actions (before SheetToolSet::installActions: move mode replaces paste), installEditActions() before
	// SimulationControls, installViewActions() after the panels' actions and before the window takes the hub's actions
	// as shortcuts.
	class CIRCUIT_SIMULATOR_API WindowCommands : public QObject
	{
		Q_OBJECT

	public:
		WindowCommands(MainWindow& window, ProjectSession& session);
		~WindowCommands() override;

		// view.fit, view.zoomIn, view.zoomOut, view.find, view.commandPalette, the sheet view's commands
		// (addSheetViewCommands), edit.nudgeLeft/Right/Up/Down, dialog.settings, dialog.projectSettings, view.searchParts,
		// dialog.blockParameters, dialog.projectProperties, dialog.blockAppearance {definition?} and help.about.
		void addCommands();
		// edit.copyImage, and copy, cut and paste on the system clipboard (setUpClipboard).
		void installClipboard(ActionHub& hub);
		// The edit and simulation actions: rotate, mirror and delete follow the selection; sim.start and erc.run need a
		// project, erc.run runs `check`; block.fromSelection and block.new ask for the name, sheet.add shows the new
		// sheet, dialog.blockAppearance and block.lock are enabled while `blockTabVisible`; sim.pause, sim.step,
		// sim.snapshot and sim.restore with the snapshot menu.
		void installEditActions(ActionHub& hub, std::function<bool()> blockTabVisible, std::function<void()> check);
		// The overlay switches (view.toggleFlow, view.toggleLegend, checked as the current view) and the output tools
		// (file.print, dialog.export, dialog.exportReports).
		void installViewActions(ActionHub& hub);

	private:
		void installBlockActions(ActionHub& hub, const std::function<bool()>& blockTabVisible);

		MainWindow& m_window;
		ProjectSession& m_session;
	};
}
