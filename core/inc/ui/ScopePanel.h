// @file ScopePanel.h
// @brief The Scope panel (06-ui-layout section 3 dock.scope, D-060 Q6; T-173): recorded signals over time as a timing
// diagram (render/TraceRenderer.h), with a time window, follow-live, two cursors and the exports.
#pragma once

#include "CircuitSimulator_base.h"
#include "render/TraceRenderer.h"
#include "ui/ActionHub.h"
#include <QPointer>
#include <QWidget>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QAction;
class QCheckBox;
class QComboBox;
class QLabel;
class QMenu;
class QScrollArea;
class QScrollBar;
class QTimer;
class QToolButton;
class QTreeWidget;

namespace CircuitSimulator
{
	class ScopeDiagram;

	// The lanes are signals in notation (03 section 6), resolved in the simulated block (the root while editing). They
	// are kept across runs. They and the time window are saved with the project (Project::scope by ids, T-174): every
	// change writes them into the session's project (no undo step; the document becomes modified, I-041; the next save
	// writes them; measurement lanes too, I-043), and file.open, file.new and file.close put the new project's lanes and window in place of the old
	// ones (a saved lane whose part is gone is skipped). Restoring lanes does not show the dock. A lane's alias is saved
	// with it (ScopeTrace::alias); unlike the lanes, setting it (scope.alias) is an undo step (T-229).
	// The Scope shows logic and boolean signals only (T-231, D-071, scopeable()): scope.add refuses an analog signal
	// (potential of an electrical pin, current, measurement, analog signal or action) with scope.unsupportedSignal. A
	// saved lane of such a signal (a project of an older version) is not shown but kept in the project, after the shown
	// lanes, until scope.clear (hiddenSignals(); the main window reports them once as an info message after file.open).
	// Nets (T-232, D-071): a lane `@SIG` or `@#17` is a logic net (SignalRef::Kind::Net; a power net is refused like
	// any analog signal). Its notation follows the net: after an edit (documentChanged) a net lane whose notation no
	// longer names its net takes the net's notation now, so renaming the net label renames the lane. The sheet menus
	// offer "Add to Scope" on a wire or label of a logic net (netNotation()). While the selection (both modes) holds a
	// wire or label of a lane's net, that lane is highlighted: its row in scope.lanes in the selection colour and bold,
	// its row in the diagram tinted (TimingLane::highlighted; not in the exports).
	// While a run goes on the panel shows the latest frame's traces; after it stops, the last frame stays until the next
	// run starts. A potential or pin current lane is recorded from the moment it is added (trace.add; at the start of a
	// later run), a signal over the whole run (D-060 Q5).
	// Layout: a tool row, then the lane table on the left and the diagram on the right, the time scroll bar below it.
	//   scope.window       QComboBox: the shown time, 1 s, 5 s, 10 s (default), 60 s or All (from 0 to now); any other
	//                      width (zoom, a saved window) adds the entry "Custom (<width>)" last while it is shown (T-229)
	//   scope.follow       QCheckBox "Follow": the window ends at the latest time; scrolling and zooming turn it off
	//   scope.showAllButton  QToolButton of the action scope.showAll ("Show All", Ctrl+0 within the panel): window All
	//   scope.readout      QLabel: the cursor times and their distance with its frequency,
	//                      "1: 0.116 s   2: 3.116 s   Δt = 3 s   1/Δt = 0.3333 Hz" (TraceRenderer::deltaText)
	//   scope.hover        QLabel: the time and the value of the lane under the mouse
	//   scope.exportButton, scope.clearButton  QToolButtons of scope.export and scope.clear
	//   scope.lanes        QTreeWidget: per lane its name (the alias, else the notation; the notation as tooltip) and its
	//                      values at cursor 1 and cursor 2; Delete removes; F2 or a double click on the name edits the
	//                      alias (scope.alias; an empty text or the notation clears it)
	//   scope.lanes.up, scope.lanes.down, scope.lanes.remove   QToolButtons for the current lane
	//   scope.diagram      the diagram (in a vertical scroll area): left click sets cursor 1, Shift+click cursor 2,
	//                      dragging moves it; a click snaps to the nearest change of a lane within 6 px. The wheel
	//                      scrolls the time; Ctrl+wheel zooms it around the time under the mouse (zoomAt). Right click:
	//                      Clear Cursors, Show All, Remove Lane. Drops of a signal (kMimeType, the notation as text) add it.
	//                      With both cursors set the diagram shows the Δt arrow (TraceRenderer), the exports too.
	//   scope.scroll       QScrollBar: the window's start while not showing all
	// Repaint (D-038): the diagram is drawn into a cached image at most once per 1/60 s (a frame, a lane, the window,
	// the size or the theme changed) and only while the panel is visible; cursors and the hover line are drawn over it.
	// Commands (the session's registry, edit and simulation mode):
	//   scope.add {signal} -> notation    adds a lane (once); the panel's dock shows (signalAdded)
	//   scope.remove {signal}             removes a lane (command.badArgument when there is none)
	//   scope.clear                       removes every lane and the cursors (enabled with lanes)
	//   scope.alias {signal, alias?}      sets the alias of a lane (T-229, D-071): its name in the panel and the exports
	//                                     (TimingLane::name, the CSV header); an empty alias or the notation clears it.
	//                                     One undo step (ProjectChange::scopeAlias) when the lane is saved with the
	//                                     project; command.badArgument (scope.alias, signal) when there is no such lane
	//   scope.export {file?}              writes the shown lanes, window and cursors by the file's suffix: .svg, .png
	//                                     (the Print theme) or .csv (timingCsv); without `file` the ribbon asks for one
	//                                     (test hook setFilePrompt). Enabled with lanes; command.badArgument (scope.export,
	//                                     file) for another suffix; file.writeFailed.
	class CIRCUIT_SIMULATOR_API ScopePanel : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr const char* kMimeType = "application/x-circuitsim-signal";
		static constexpr int kRepaintInterval = 16;	// ms, at most one diagram render per frame (60 Hz)
		static constexpr double kSnapPixels = 6.0;
		static constexpr double kZoomStep = 1.25;	// Ctrl+wheel: the window per notch is narrower (up) or wider by this

		explicit ScopePanel(ActionHub& hub, QWidget* parent = nullptr);
		~ScopePanel() override;

		// The lanes' notations in order.
		QStringList signalNames() const;
		// Adds a lane; false with the lookup's diagnostics when the notation names nothing, or with
		// scope.unsupportedSignal (notation) when the Scope cannot show it (scopeable(), T-231).
		bool addSignal(const QString& notation, std::vector<Diagnostic>* problems = nullptr);
		bool removeSignal(const QString& notation);
		// Moves lane `from` to index `to`.
		void moveLane(int from, int to);
		void clear();
		// The saved lanes of the project that are not shown (analog signals, T-231), as notations in the project's root.
		QStringList hiddenSignals() const { return m_hiddenNames; }
		// The info message for hiddenSignals() (scope.unsupportedSignal, the notations joined by ", "); nullopt when none.
		std::optional<Diagnostic> hiddenNotice() const;

		// The window width in s; 0 = all. Any width >= 0 (a width that is no preset shows as the Custom entry).
		double timeWindow() const { return m_window; }
		void setTimeWindow(double seconds);
		// Zooms the shown time by `factor` (< 1 narrower) around `time` (TraceRenderer::zoomTime: kMinWindow .. the
		// recorded end); turns Follow off. Nothing before the first frame. Ctrl+wheel: kZoomStep per notch.
		void zoomAt(double time, double factor);
		// The lanes' aliases in order (empty: none).
		QStringList aliases() const;
		bool follow() const { return m_follow; }
		void setFollow(bool on);
		// The time shown now (the latest frame's lanes): from, to, end and the cursors.
		TimingView view() const;

		// Cursor 0 or 1; nullopt clears it.
		std::optional<double> cursor(int index) const;
		void setCursor(int index, std::optional<double> time);
		// The time of a click at diagram x: snapped to a lane's change within kSnapPixels.
		double snappedTime(double x) const;
		// cursor 2 - cursor 1; nullopt unless both are set.
		std::optional<double> delta() const;

		// Writes the export by the suffix (see scope.export).
		bool exportTo(const QString& path, Diagnostic& error) const;
		using FilePrompt = std::function<QString(const QString& suggested)>;
		void setFilePrompt(FilePrompt prompt) { m_prompt = std::move(prompt); }

		void setTheme(Theme::Kind kind);
		// Renders the diagram now (normally at most every kRepaintInterval ms).
		void refresh();
		// How often the diagram was rendered into its cache (for the repaint budget tests).
		int renderCount() const { return m_renders; }
		ScopeDiagram& diagram() const { return *m_diagram; }
		const TraceRenderer* renderer() const { return m_renderer.get(); }
		const TraceRenderer::Layout& layout() const { return m_layout; }

		// Makes `source` (a live value row of the Properties panel) a source of `notation`: its context menu offers
		// "Add to Scope" (signalMenu) and dragging it carries the notation (kMimeType). Nothing when `notation` does not
		// name a signal the Scope can show (scopeable() in the simulated block, else the root; T-231).
		static void makeSignalSource(QWidget* source, ProjectSession& session, const QString& notation);
		// The menu makeSignalSource gives `source` (the caller owns it): the entry "scope.menu.add"; nullptr when
		// `source` is none.
		static QMenu* signalMenu(QWidget* source);

		// T-232: the path of the block `block`, shown at the instance path `path`, in the block the Scope resolves lanes
		// in: livePath() while simulating, else `path` when it leads from the project's root to `block`; nullopt when
		// the view shows no instance of that tree (a definition opened on its own).
		static std::optional<InstancePath> scopePath(const CommandContext& context, const QUuid& block, const InstancePath& path);
		// T-232: the notation of the net of the wire or label `element` of `block` shown at `path` ("@SIG", "@#17"),
		// when the Scope can show it (a logic net, scopeable()); empty otherwise.
		static QString netNotation(const CommandContext& context, const QUuid& block, const InstancePath& path, Id element);
		// The lanes highlighted for the selection (indexes, ascending; T-232).
		std::vector<int> highlightedLanes() const;

	signals:
		// scope.add added a lane (or found it): the dock shows.
		void signalAdded(const QString& notation);

	protected:
		void showEvent(QShowEvent* event) override;
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		friend class ScopeDiagram;
		struct Lane
		{
			QString notation;
			SignalRef ref;
			QString alias;	// T-229; empty: the notation
			bool highlighted = false;	// T-232: the selection holds a wire or label of its net

			const QString& shownName() const { return alias.isEmpty() ? notation : alias; }
		};

		void registerCommands();
		// The lane named `signal` (its notation, case-insensitive, or the reference it names); -1 when none.
		int laneIndex(const QString& signal) const;
		// The saved lane (Project::scope) of a lane: its ids in the project's root and its alias; nullopt when it does
		// not resolve there.
		std::optional<ScopeTrace> savedTraceOf(const Lane& lane) const;
		// Takes the aliases of the saved lanes (after an undo or redo of scope.alias).
		void readAliases();
		// A net lane whose notation no longer names its net takes the net's notation now (a renamed net label, T-232).
		void followNets();
		// Highlights the lanes of the nets of the selected wires and labels (T-232).
		void followSelection();
		// The lanes and window of the session's project (Project::scope), the cursors cleared.
		void restoreSaved();
		// Writes the lanes (by ids, resolved in the project's root) and the window into the session's project.
		void storeSaved();
		void readFrame(const std::shared_ptr<const Frame>& frame);
		// The lanes' references in the root of a new run; adds the potentials and currents as traces.
		void resolveLanes();
		void lanesChanged();
		// Marks the diagram for a render within kRepaintInterval.
		void scheduleRender();
		void render();
		void updateTable();
		void updateReadout();
		void updateScrollBar();
		void showHover(double x, double y);
		QMenu* diagramMenu(const QPointF& position);
		std::vector<TimingLane> timingLanes() const;
		double endTime() const;

		ActionHub& m_hub;
		std::vector<Lane> m_lanes;
		std::vector<ScopeTrace> m_hidden;	// saved lanes not shown (T-231), written back after the lanes
		QStringList m_hiddenNames;			// their notations
		std::shared_ptr<const Frame> m_frame;	// the latest frame shown; kept after the run stops
		std::shared_ptr<const RuntimeModel> m_model;	// the run the lanes are resolved for
		double m_window = 10.0;
		bool m_follow = true;
		double m_from = 0.0;	// the window's start while not following
		std::optional<double> m_cursors[2];
		Theme::Kind m_theme = Theme::Kind::Dark;
		std::unique_ptr<TraceRenderer> m_renderer;
		TraceRenderer::Layout m_layout;
		int m_renders = 0;
		bool m_dirty = true;
		FilePrompt m_prompt;

		QComboBox* m_windowBox = nullptr;
		QAction* m_showAll = nullptr;
		QCheckBox* m_followBox = nullptr;
		QLabel* m_readout = nullptr;
		QLabel* m_hover = nullptr;
		QTreeWidget* m_table = nullptr;
		QScrollArea* m_scrollArea = nullptr;
		ScopeDiagram* m_diagram = nullptr;
		QScrollBar* m_scroll = nullptr;
		QTimer* m_timer = nullptr;
		bool m_updatingScroll = false;
		bool m_updatingTable = false;	// updateTable sets the texts: no alias edit
		bool m_restoring = false;	// restoreSaved runs: nothing is written back
	};

	// The diagram widget of the Scope panel: the cached image, the cursors and the hover line over it, the mouse.
	class CIRCUIT_SIMULATOR_API ScopeDiagram : public QWidget
	{
		Q_OBJECT
	public:
		explicit ScopeDiagram(ScopePanel& panel);

		const QImage& image() const { return m_image; }

	protected:
		void paintEvent(QPaintEvent* event) override;
		void resizeEvent(QResizeEvent* event) override;
		void mousePressEvent(QMouseEvent* event) override;
		void mouseMoveEvent(QMouseEvent* event) override;
		void mouseReleaseEvent(QMouseEvent* event) override;
		void leaveEvent(QEvent* event) override;
		void wheelEvent(QWheelEvent* event) override;
		void contextMenuEvent(QContextMenuEvent* event) override;
		void dragEnterEvent(QDragEnterEvent* event) override;
		void dropEvent(QDropEvent* event) override;

	private:
		friend class ScopePanel;
		ScopePanel& m_panel;
		QImage m_image;		// the cache: the diagram without cursors
		int m_dragging = -1;	// the cursor being dragged
		std::optional<double> m_hoverX;
	};
}
