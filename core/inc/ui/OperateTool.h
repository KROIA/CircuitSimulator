// @file OperateTool.h
// @brief The operate tool (05-editor-architecture, section 6; 02 section 4; T-048): in simulation mode mouse and key
// sources of the running model's action bindings drive their actions through sim.input; hover shows live values.
#pragma once

#include "commands/ProjectSession.h"
#include "render/Probe.h"
#include "ui/CrossReferenceNavigation.h"
#include "ui/SheetTool.h"
#include <QCoreApplication>
#include <QPointF>
#include <QStringList>
#include <map>
#include <optional>

class QMenu;

namespace CircuitSimulator
{
	// Mouse (left button, on a part of the shown block instance): every action whose binding (the instance's, else the
	// definition's default) has a mouse source is sent as sim.input, target `#<instance>.<action>` (`#<block instance>/` per level before it).
	//   Hold: true on press, false on release (wherever the mouse is then). Shift+press locks it: it stays on after
	//   the release until the next press anywhere, which releases every locked action (lock-press, D5). A press on a
	//   part that was locked only releases it.
	//   Toggle: one toggle per press.
	//   A part whose `tripped` signal is on and that has a `reset` action (a source after a short circuit): the press
	//   holds `reset` instead (a rising edge resets it).
	//   A part with no mouse binding becomes the selection, so the Properties panel shows its live values.
	//   A press on empty space pans the sheet.
	// Keys (the focused view): a key bound as a key source of any action of the running model (all block levels)
	// wins over the window's shortcuts (shortcutOverride) and drives the action like a mouse source, with press and
	// release; auto-repeat is ignored. The same key on several actions operates all of them. A key no action uses
	// goes on to the window's shortcuts (Space, F, C, ...).
	// Analog actions (T-181; 02 section 4a): the mouse wheel over a part whose analog action has a mouse source sends
	// sim.input {kind adjust, steps} with one step per notch (120 eighths of a degree; partial deltas add up), up raises
	// the value; without such a part (or with a modifier) the wheel goes to the view (zoom). A key pair source: `key`
	// adjusts by +1 step, `keyDown` by -1, on every press including auto-repeat. A press on such a part operates none
	// of its analog actions. After each adjust the status bar shows the expected value for one second
	// (StatusBar::showValue, "R1 Wiper position: 45 %"): the frame's value plus the steps sent since the last step,
	// clamped to the range.
	// Hover: the tooltip probes the point (probe()): a pin's net potential (magnitude, phase, label) and current, a
	// wire's net potential, a part's signals.
	// Double click (T-070) on a block instance pushes the view into it (SheetView::openInstance); hover and operating
	// use the view's instance path (livePath), so a view of A1/A3 operates and probes the parts of that instance.
	// A double click on a cross-reference text (T-116) shows the place it names (followCrossReference).
	// Ctrl+press (Ctrl alone) on a page reference with a partner (T-158) jumps to the partner as the select tool does
	// (PageReferenceJumps: another sheet is one history step, the partner comes into view and pulses; the selection is
	// cleared, simulation mode selects parts only). It operates nothing and releases no locked action. The status
	// hint names the page reference under the mouse; the cursor is the pointing hand anyway.
	// Right click on a part (T-173) selects it and opens its menu (contextMenu). First (I-048) one entry per on/off
	// action a hand operates, bound or not (not hidden, no device source in the binding), by its localized label, with
	// a bound key as shortcut text: a toggle action (a mouse or key source in Toggle mode) runs sim.input {kind toggle};
	// a momentary one is a short press, sim.input {value true} at the next step and {value false} at the shown frame's
	// time + 0.2 s of simulated time (so it acts while paused and at any speed, and lands in the stimulus log; the
	// document does not change). Then "Add to Scope" with the part's signals the Scope can show (the behaviour's,
	// compile's behaviourSignals, that are scopeable(): booleans and enumerations, T-231) and its logic pins (T-201: "K1.OUT", the pin's net), each running scope.add {signal} with its
	// notation; "All Signals" adds them all. The menu itself
	// operates nothing; a right click elsewhere, or on a part with neither, opens no menu.
	// Nets (T-232): a press on a wire or a label (no part there) selects it, nothing more (no editing; the press still
	// pans), so the Scope highlights its net's lane. A right click on a wire or label of a logic net selects it and opens
	// "operate.contextMenu" with the one entry "Add <net> to Scope" ("operate.menu.scope.net", scope.add with
	// ScopePanel::netNotation()); on a power net no menu.
	// In edit mode, and on a view that shows no instance of the simulated tree (livePath is nullopt), it takes nothing.
	class CIRCUIT_SIMULATOR_API OperateTool : public SheetTool
	{
		Q_DECLARE_TR_FUNCTIONS(CircuitSimulator::OperateTool)
	public:
		explicit OperateTool(ProjectSession& session);

		void deactivate(SheetView& view) override;	// releases held and locked actions
		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseMove(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		bool mouseDoubleClick(SheetView& view, QMouseEvent* event) override;
		bool keyPress(SheetView& view, QKeyEvent* event) override;
		bool keyRelease(SheetView& view, QKeyEvent* event) override;
		bool wheel(SheetView& view, QWheelEvent* event) override;
		void mouseLeave(SheetView& view) override;
		bool shortcutOverride(SheetView& view, QKeyEvent* event) override;
		QCursor cursor() const override;
		QString statusHint() const override;
		QString toolTip(const SheetView& view, const QPointF& position) const override;

		// The actions held by a Shift+press (sim.input targets).
		const QStringList& locked() const { return m_locked; }
		// The page reference label with a partner under the mouse (T-158); 0 when none.
		Id hoveredPageReference() const { return m_pageReference; }
		// The tooltip text of a probe result in `project` (root block); empty for kind None.
		static QString probeText(const ProbeResult& probe, const Project& project, const Definition& block);
		// The menu of the part at `viewport` (see above; the caller owns it); nullptr when there is no part with signals
		// or operable actions there or the view shows nothing simulated. Object names: the menu "operate.contextMenu",
		// the actions "operate.menu.action.<action>", the submenu "operate.menu.scope", its entries
		// "operate.menu.scope.<signal>", "operate.menu.scope.pin.<pin name>" (a logic pin, T-201) and "operate.menu.scope.all".
		QMenu* contextMenu(SheetView& view, const QPointF& viewport);

	private:
		// A key source of the running model: its sim.input target and mode; for an analog action the steps (+1 or -1)
		// and where it is in the model.
		struct KeyAction
		{
			QString target;
			bool toggle = false;
			int steps = 0;			// analog: the key adjusts by this; 0 for a boolean action
			int component = -1;		// analog: index in the frame's model
			QString action;			// analog: the action key
		};
		std::vector<KeyAction> keyActions(const QKeyEvent* event) const;
		// The view's path in the running model (livePath); nullopt while editing or without an instance.
		std::optional<InstancePath> livePathOf(const SheetView& view) const;
		bool simulatingOn(const SheetView& view) const;
		void release(QStringList& targets);
		void releaseHeld();
		// Sends an adjust of `steps` to the analog action `action` of component `component` of the current frame's model
		// (sim.input target `target`) and shows the expected value in the status bar of `view`'s window.
		void adjust(const SheetView& view, int component, const QString& action, const QString& target, int steps);

		ProjectSession& m_session;
		QStringList m_held;		// hold targets set true by the current press
		QStringList m_locked;	// hold targets set true by a Shift+press, until the next press
		std::map<int, QStringList> m_keysHeld;	// Qt key -> hold targets it set true
		bool m_panning = false;
		QPointF m_panFrom;
		bool m_menuPress = false;	// a right press on the view: the release opens the part's menu
		Id m_pageReference = 0;		// the page reference with a partner under the mouse (T-158)
		int m_wheelRemainder = 0;	// wheel delta not yet a whole notch (eighths of a degree)
		// Analog targets adjusted: the value expected after the steps sent, and the frame time when they were sent. When
		// the frame has moved on since, the steps were applied and the frame's value counts again.
		struct Expected
		{
			double value = 0;
			double frameTime = 0;
		};
		std::map<QString, Expected> m_expected;
		PageReferenceJumps m_jumps;	// the Ctrl+click jumps
	};
}
