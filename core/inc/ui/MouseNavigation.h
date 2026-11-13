// @file MouseNavigation.h
// @brief The mouse buttons of block navigation (T-094): a mouse button bound to view.up, view.down, view.back or
// view.forward (AppSettingsStore group navigation) runs that command anywhere in the main window.
#pragma once

#include "CircuitSimulator_base.h"
#include <QObject>

class QWidget;

namespace CircuitSimulator
{
	class ActionHub;

	// An application event filter: a press (or double click) of a bound mouse button on a widget of `window` (the
	// window itself, its docks, also floating ones; not a dialog or another window) runs the command
	// (ActionHub::run) when it is enabled, in edit mode and while simulating. The press, the double click and the release of a bound
	// button are taken before any widget or tool sees them, also when the action is disabled. The binding is read at
	// each press, so a changed setting applies at once. A child of the hub (gone with it).
	class CIRCUIT_SIMULATOR_API MouseNavigation : public QObject
	{
	public:
		MouseNavigation(QWidget& window, ActionHub& hub);
		~MouseNavigation() override;

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		// `widget` lies in the window (through parents; floating docks count, other windows do not).
		bool inWindow(const QWidget* widget) const;

		QWidget& m_window;
		ActionHub& m_hub;
	};
}
