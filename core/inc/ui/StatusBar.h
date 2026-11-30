// @file StatusBar.h
// @brief The main window's status bar (06-ui-layout, section 1; B1): tool hint, cursor position, zoom, mode,
// simulation time and speed reached, warning and error counts, and the red short-circuit state.
#pragma once

#include "commands/ProjectSession.h"
#include <QStatusBar>

class QLabel;
class QToolButton;

namespace CircuitSimulator
{
	class SheetView;

	// Fields from left to right, by object name:
	//   statusBar.hint      the active tool's hint (SheetView::statusHintChanged); hidden while a temporary message
	//                       (showMessage, a hovered button's status tip) shows, also one shown before the window (I-027)
	//   statusBar.position  the cursor in grid units, "x, y" (SheetView::cursorGridPositionChanged)
	//   statusBar.zoom      "150 %" (SheetView::zoomChanged)
	//   statusBar.mode      Edit / Simulation / Simulation (paused) / Simulation (paused at condition: Q1.output = true)
	//                       (T-182: the Pause When condition the run paused at; follows every frame)
	//   statusBar.time      while simulating: the simulation time, and while a run goes on the speed reached
	//   statusBar.replay    while a replay (sim.replay, T-204) is not finished: "replaying (n of m)", n = stimuli applied
	//                       plus expectations checked, m = all of them; hidden otherwise
	//   statusBar.short     shown while a short circuit is active (a frame has over-current wire segments)
	//   statusBar.warning   while simulating and a runtime warning is active (I-006, the web app's status line):
	//                       "<warning sign> M1: <message>" of the first active one, elided to kWarningChars characters;
	//                       the tooltip lists all active ones. Hidden when none is active and when the simulation stops.
	//   statusBar.update    (left of the counts; added by UpdateNotice, T-223) "Version X available" once an update
	//                       check found a newer version; a click takes the update. Hidden otherwise.
	//   statusBar.counts    warnings and errors of the Messages panel (setCounts); a click emits messagesRequested
	// A value message (showValue, T-181) is a temporary message for kValueMessageMs: "R1 Wiper position: 45 %" after the
	// operate tool adjusted an analog action (wheel, key pair).
	// While a short circuit is active the bar turns red and its "shortCircuit" property is true. In bind mode
	// (setBindMode, the bind tool is active) it is orange and its "bindMode" property is true; red wins.
	class CIRCUIT_SIMULATOR_API StatusBar : public QStatusBar
	{
		Q_OBJECT
	public:
		StatusBar(ProjectSession& session, SheetView& view, QWidget* parent = nullptr);
		static constexpr int kWarningChars = 60;	// average characters before the warning field elides
		static constexpr int kValueMessageMs = 1000;	// how long showValue's message stays (T-181)

		~StatusBar() override;

		// Follows `view` (hint, position, zoom) instead of the one before: the current sheet view (T-065).
		void setView(SheetView& view);

		bool shortCircuit() const { return m_shortCircuit; }
		bool bindMode() const { return m_bindMode; }
		int warnings() const { return m_warnings; }
		int errors() const { return m_errors; }

		// Shows `text` as a temporary message for kValueMessageMs in the status bar of the window that holds `widget`;
		// nothing when that window has none (T-181).
		static void showValue(const QWidget* widget, const QString& text);

	public slots:
		void setCounts(int warnings, int errors);
		void setToolHint(const QString& hint);
		void setBindMode(bool on);

	signals:
		void messagesRequested();

	private:
		void updateMode();
		void updateModeText();
		void showFrame(const std::shared_ptr<const Frame>& frame);
		void setShortCircuit(bool active);
		void showWarnings(const Frame* frame);
		void showReplay(const Frame* frame);
		void updateStyle();
		QLabel* addField(const char* name, const QString& toolTip);

		ProjectSession& m_session;
		std::vector<QMetaObject::Connection> m_viewConnections;
		QLabel* m_hint = nullptr;
		QLabel* m_position = nullptr;
		QLabel* m_zoom = nullptr;
		QLabel* m_mode = nullptr;
		QLabel* m_time = nullptr;
		QLabel* m_replay = nullptr;
		QLabel* m_short = nullptr;
		QLabel* m_warning = nullptr;
		QToolButton* m_counts = nullptr;
		bool m_shortCircuit = false;
		bool m_bindMode = false;
		int m_warnings = 0;
		int m_errors = 0;
	};
}
