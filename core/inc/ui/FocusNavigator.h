// @file FocusNavigator.h
// @brief Keyboard-only operation of the main window (T-056, T-226): F6 pane cycling, Tab in pane order and the focus
// frame over the pane that holds the focus.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/CommandRegistry.h"
#include <QPointer>
#include <QWidget>
#include <functional>
#include <map>
#include <vector>

class QColor;
class QMainWindow;

namespace RibbonWidget
{
	class Ribbon;
}

namespace CircuitSimulator
{
	class FocusFrame;

	// The panes of `window` (given in their order by `panes`, the current sheet view by `currentView`) and the focus
	// between them. view.nextPanel (F6) and view.previousPanel (Shift+F6) move the focus to the next or previous shown
	// pane: to the widget there that had it last, else the current sheet view, the ribbon's tab bar or the pane's first
	// focusable widget. Tab walks the focusable widgets of the shown panes in pane order. The frame "focusFrame", a
	// direct child of the window, outlines the pane of the window's focus widget in the theme's selection colour.
	// Keyboard-only operation (T-056, I9): the panes are, in this order, the ribbon, the component browser, the Project
	// panel, the Pages panel, the sheet view, the Properties panel and the Phasors, Messages, Scope, Scripts and Tests
	// panels (hidden panels are left out; MainWindow::panes). Item views in the panels leave Tab to this
	// (PanelDocks::leaveItemViewsOnTab). The sheet view's keyboard cursor: SheetView.
	class CIRCUIT_SIMULATOR_API FocusNavigator
	{
	public:
		FocusNavigator(QMainWindow& window, std::function<std::vector<QWidget*>()> panes, std::function<QWidget*()> currentView);
		~FocusNavigator();
		FocusNavigator(const FocusNavigator&) = delete;
		FocusNavigator& operator=(const FocusNavigator&) = delete;

		// Registers view.nextPanel and view.previousPanel; `navigator` gives the window's navigator when one runs.
		static void addCommands(CommandRegistry& registry, std::function<FocusNavigator*()> navigator);

		// The ribbon pane (the toolbar `bar` holding `ribbon`); paneOf() finds no pane before it is set.
		void setRibbon(QWidget* bar, RibbonWidget::Ribbon* ribbon);
		// Moves the focus to the next (`step` 1) or previous (-1) pane that takes it.
		void step(int step);
		// Tab (`next`) or Shift+Tab in pane order; false when the focus widget is in no shown pane of the window.
		bool moveInOrder(bool next);
		// The application's focus moved to `now`: its pane remembers it; the frame follows.
		void noteFocus(QWidget* now);
		// The frame follows the window's focus widget.
		void update();
		// The pane with the focus frame; null when none.
		QWidget* focusedPane() const;
		// The pane holding `widget`; null for none (or before the ribbon and a current view exist).
		QWidget* paneOf(const QWidget* widget) const;
		void setColour(const QColor& colour);

	private:
		QWidget* focusTarget(QWidget* pane) const;
		void giveFocus(QWidget* widget, Qt::FocusReason reason);

		QMainWindow& m_window;
		std::function<std::vector<QWidget*>()> m_panes;
		std::function<QWidget*()> m_currentView;
		QWidget* m_ribbonBar = nullptr;
		RibbonWidget::Ribbon* m_ribbon = nullptr;
		FocusFrame* m_frame = nullptr;	// a child of the window
		std::map<QWidget*, QPointer<QWidget>> m_lastFocus;	// by pane
	};
}
