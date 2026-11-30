// @file SheetView.h
// @brief The sheet view (05-editor-architecture, sections 8 and 9): a raster QPainter widget (D-040) that keeps pan
// and zoom, draws one sheet with the SheetRenderer, forwards input to the active tool and answers the test hooks.
#pragma once

#include "commands/ProjectSession.h"
#include "commands/CommandRegistry.h"
#include "commands/InstancePaths.h"	// instancePathsOf, instancePathText
#include "model/Wires.h"
#include "render/AnimationState.h"
#include "render/SheetRenderer.h"
#include "render/Theme.h"
#include "simulation/Runtime.h"
#include "ui/SheetTool.h"
#include <QElapsedTimer>
#include <QEvent>
#include <QPointer>
#include <QWidget>
#include <functional>
#include <map>
#include <optional>
#include <tuple>

class QComboBox;
class QLabel;
class QLineEdit;
class QTimer;
class QToolButton;

namespace CircuitSimulator
{
	// Shows one sheet of one block definition, and while simulating the frame of one instance path.
	// Zoom 1 = 100 % = 20 px per grid. Pixels are Qt's device-independent pixels, so the high-DPI scaling of Qt
	// makes the size DPI-aware. Wheel zoom stays within 20-300 %; fit (F) may go lower on a large sheet.
	// The grid is hidden below 40 %, texts below 5 %. Only the region being repainted is drawn.
	// Navigation: middle button pans, the wheel zooms around the cursor, F fits the sheet into the view.
	// The session's cursor (CommandContext::cursor, where edit.paste puts a fragment) follows the mouse, snapped to
	// the grid; when the mouse leaves the view it goes to the middle of the view.
	// Simulation overlays (T-049): current-flow dots and the net colour legend in the bottom-right corner, shown only
	// while a frame is shown and the legend is switched on. Both are on by default. The view handles no key for them:
	// view.toggleFlow (C) and view.toggleLegend go through the window's actions (addSheetViewCommands()).
	// Keyboard cursor (T-056, I9): the session's cursor is also the keyboard cursor, drawn as a cross in the theme's
	// selection colour while the view has focus. The arrow keys move it by one grid step, Shift+arrow by
	// kCursorBigStep; the view pans to keep it inside. Enter (Return) is a left click at the cursor for the active
	// tool: the press on the key press, the release on the key release, Shift and Ctrl go along as with the mouse.
	// Both go through the tool's mouse handlers (a synthetic move, press, release), so they do what a click does.
	// The view claims these keys from the window's shortcuts (AppSettingsStore reserves them); a key the active tool
	// claims (an action key of the operate tool) goes to the tool first.
	// Attention (I-009): attend() draws an element of the shown sheet in the theme's highlight colour (orange), its
	// intensity pulsing like a sine for kAttentionSeconds, so a message's location catches the eye. It runs on the
	// wall clock with a timer of its own (in edit and simulation mode); another attend() replaces it.
	// Several views (T-065, 05 section 5): each view keeps its own location, selection, tool and zoom. Only the
	// current view (setCurrent, the focused or last focused one; a lone view is current) writes the session's
	// context: on becoming current its block, sheet, selection and cursor, afterwards the cursor as the mouse moves
	// and the selection the session reports while the session is at the view's location.
	// Per-instance live view (T-070, 03 section 6): a view's location also has an instance path (block instances from
	// the project's root, as CommandContext::instancePath); the current view writes it into the session's context too.
	// With a session the view shows the session's frames at livePath() of its location, so views of different
	// instances of one definition show their own values; a view of a definition without an instance of the simulated
	// tree shows no frame.
	// Navigation (T-075, 06 section 1, B9): openInstance() pushes into a block instance of the shown sheet (a double
	// click on it, with the select tool in edit mode, where the shared definition is edited, and with the operate tool
	// while simulating; both through enterInstance, so in edit mode a tab that shows the block already comes forward
	// instead, T-145); openParent() pops out one level (view.up, Alt+Up or PageUp, always; Esc as the last step of
	// the Esc chain, when the tool had nothing to cancel and the selection is empty); openChild() goes down one level
	// (view.down, PageDown; T-094): into the selected block instance, else one level back towards the place the view
	// last came up from (see openChild). Below the root a breadcrumb "sheetView.<n>.breadcrumb" in the top-left corner
	// shows the path: the root's name, then per level the instance's tag and its definition's name
	// ("Main › A1 (Light) › A3 (Stage)"), on a panel in the view's theme. Each level is a button
	// "sheetView.<n>.breadcrumb.<level>" (0 = the root). The levels above the shown one look like links (theme's
	// selection colour, underlined under the mouse, pointing-hand cursor, tooltip "Go to ...") and pop to their level
	// with one click (enterLevel: in edit mode the tab that shows that block and sheet already comes forward instead,
	// T-145; else openLevel, one history step); the shown level is bold in the ink colour and does nothing. It
	// follows renames. After the levels, the label "sheetView.<n>.breadcrumb.readOnly" ("read-only") shows while the
	// shown definition is read-only (embedded from a library, Definition::readOnly; T-083).
	// Instance chooser (D-042): a block definition other than the root shown without a path (from a tab, the navigator
	// or a message) takes its first instance in walk order (instancePathsOf), or keeps the path it had when the view
	// already showed that block; the breadcrumb then ends with the combo box "sheetView.<n>.breadcrumb.instances" that
	// lists all its instances ("A1/A3") and moves the view to the one chosen. A definition the root does not reach has
	// no instance: the breadcrumb shows its name and a disabled "No instance", and no live values.
	// History: every move of the location (block, sheet or path) puts the place before it on the view's back list and
	// empties the forward list; back() and forward() (view.back, Alt+Left; view.forward, Alt+Right) walk it, skipping
	// places that no longer exist.
	// Viewport per level (T-139): a move away from a place remembers its viewport (the grid point in the middle of the
	// view and the zoom), and the navigation moves (openInstance, openParent, openLevel, openChild, back, forward,
	// chooseInstance) show a place visited before with its remembered viewport instead of fitting it, so the middle
	// stays when the view was resized meanwhile. Kept per view, in memory, until setDocument/setSession.
	// Net highlight (T-132, view.highlightNet, key H): the part of one net on the shown sheet (sheetNet: its wire
	// segments, the pins on it, its net labels, potentials and page references) is drawn in the theme's highlight
	// colour in the view's overlay, over the sheet; the selection stays as it is. The command highlights the net of
	// the wire, pin or label under the mouse; with the mouse elsewhere the net of the first selected wire or label;
	// otherwise it arms picking (netHighlightArmed): the next left click on a wire, pin or label highlights its net, any
	// click ends picking and goes no further, and the command again cancels it. While a net is highlighted the next
	// click (any button but the middle one) clears it and then does what it always does; Esc clears it (and picking)
	// before anything else. Another sheet or location, a document change and a mode change (simulation start or stop)
	// clear it too; it works in edit and simulation mode.
	class CIRCUIT_SIMULATOR_API SheetView : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr double kPixelsPerGrid = 20;
		static constexpr double kMinZoom = 0.2;
		static constexpr double kMaxZoom = 3;
		static constexpr double kMinFitZoom = 0.01;
		static constexpr double kFrameMargin = 3;	// grid units around the area bringIntoView frames (T-135)
		static constexpr double kGridMinZoom = 0.4;
		static constexpr double kTextMinZoom = 0.05;
		static constexpr double kWheelFactor = 1.2;	// zoom step per wheel notch
		// Prebuild for the next wheel zoom (I-039, 05 section 8 step 2f): kPrebuildIdleMs after the last wheel zoom the
		// view prepares the zoom one notch in and one out, about the mouse (else the last wheel position), in slices of
		// one event loop pass each: kPrebuildBands glyph warm-up bands (warmGlyphs) and then the static-layer image
		// (StaticLayerCache::prepare) per zoom. A paint at a new zoom takes a prepared image that fits exactly
		// (StaticLayerCache::adopt; the mouse stayed), else draws its own with the glyphs already cached. Any key, mouse
		// button or wheel event, a resize, hiding, a drag preview or another zoom or origin stops it. At most two
		// prepared images are kept besides the view's own; hiding drops them.
		static constexpr int kPrebuildIdleMs = 150;
		static constexpr int kPrebuildBands = 6;
		static constexpr int kCursorBigStep = 5;	// grid steps of Shift+arrow
		static constexpr double kAttentionSeconds = 4;	// how long attend() pulses
		static constexpr double kAttentionPeriod = 0.8;	// s per pulse
		// Drag and drop of a part (library panel, T-044): the definition id as UTF-8 text. In edit mode the view
		// accepts it and emits definitionDropped with the grid point nearest to the drop.
		static constexpr const char* kDefinitionMimeType = "application/x-circuitsimulator-definition";

		// The object name is "sheetView.<number>" (06-ui-layout, section 7).
		explicit SheetView(int number, QWidget* parent = nullptr);
		~SheetView() override;

		// Shows `sheet` of `block` in `project`; the project must outlive the view (or the next call). Call update()
		// after changing the project. Drops a session set before. Fits the sheet into the view.
		void setDocument(const Project* project, const QUuid& block, Id sheet);
		// Shows the session's project and repaints on documentChanged and framePublished; the frame is dropped when
		// the simulation stops. A null `block` follows the session's current block and sheet. Fits the sheet.
		void setSession(ProjectSession* session, const QUuid& block = {}, Id sheet = 0);
		// Shows `sheet` of `block` of the session's project at instance `path` (a null block follows the session again;
		// an empty path below the root picks an instance, see the instance chooser above).
		// Drops the view's own selection, and when the location changes the frame (then shows the session's latest
		// frame at the new location); fits the sheet when `fit` is set. Emits locationMoved when the location changed.
		void setLocation(const QUuid& block, Id sheet, bool fit, const InstancePath& path = {});
		// The shown sheet's page in the document (T-166; the main window sets it from the Pages panel's numbering), drawn
		// in the title block's Page cell ("Page n of N"); count 0: none (the cell stays empty). Repaints on a change.
		void setDocumentPage(int number, int count);
		int documentPageNumber() const { return m_pageNumber; }
		int documentPageCount() const { return m_pageCount; }
		// Pushes into the block instance `instance` of the shown sheet: its definition's first sheet at the path one
		// level deeper. False (nothing changes) when `instance` is no block instance of the shown sheet.
		// A locked block (T-085) is not opened: the view stays, emits openRefused (edit.locked) and returns true.
		bool openInstance(Id instance);
		// Pops out one level: the sheet of the parent block that holds the instance, at the path one level up (a
		// definition without an instance: the root). False at the root.
		bool openParent();
		bool canOpenParent() const;
		// Goes down one level (view.down, T-094): into the selected block instance when the selection is exactly one
		// block instance (enterInstance); else into the block instance under the mouse (I-013; also while simulating,
		// where a click does not select); otherwise, when the view came up out of a block (openLevel, the breadcrumb,
		// view.up, Esc) and still shows a level above that place, one level down towards it (the last level is the
		// sheet it left). False when there is nowhere to go. A locked block is refused as by openInstance.
		bool openChild();
		bool canOpenChild() const;
		// Pops to breadcrumb level `level` (0 = the root, 1 = the first block instance, ...): the sheet of that level's
		// block that holds the next level's instance. False (nothing changes) at or below the shown level, and when that
		// block is locked (T-085; then emits openRefused).
		bool openLevel(std::size_t level);
		// A place a view can show: a block definition, one of its sheets and an instance path.
		struct Place
		{
			QUuid block;
			Id sheet = 0;
			InstancePath path;
		};
		// The place openInstance(instance) goes to (its definition's first sheet one level deeper); nullopt when
		// `instance` is no block instance of the shown sheet. A locked block is not checked.
		std::optional<Place> instancePlace(Id instance) const;
		// Tab reuse (T-145): before a move the user asks for (enterInstance: a double click or view.down into a block
		// instance; enterLevel: a breadcrumb click) the view offers it to the redirect. True means another view (a tab
		// of the window) shows the place now and this view stays where it is. With `anySheet` any sheet of the block
		// counts, else only `sheet`. MainWindow sets it; it takes nothing while simulating. Null: no redirect.
		using Redirect = std::function<bool(SheetView& from, const QUuid& block, Id sheet, const InstancePath& path, bool anySheet)>;
		void setRedirect(Redirect redirect) { m_redirect = std::move(redirect); }
		// openInstance, unless the redirect gives the move to another view (any sheet of the block; T-145). A locked
		// block goes to openInstance (its refusal).
		bool enterInstance(Id instance);
		// openLevel, unless the redirect gives the move to another view (the same block and sheet; T-145).
		bool enterLevel(std::size_t level);
		// The refusal of opening the locked `block` (T-085): edit.locked, source Edit, arguments its id and English name.
		static Diagnostic lockedRefusal(const Definition& block);
		// History of the view's locations (see above); places in a locked block other than the shown one are skipped.
		bool back();
		bool forward();
		bool canGoBack() const { return !m_back.empty(); }
		bool canGoForward() const { return !m_forward.empty(); }
		void clearHistory();
		// The instance chooser is shown (the block was opened without a path) and the instance paths it offers.
		bool choosesInstance() const { return m_chooser; }
		// Moves to instance `index` of instancePathsOf(block()); false when there is none such.
		bool chooseInstance(int index);
		// Test hook: the breadcrumb's levels joined by " › "; empty while it is hidden.
		QString breadcrumbText() const;
		// The block instances from the project's root down to the shown instance of block(); empty for the root.
		InstancePath instancePath() const;
		// The current view writes the session's context (see above). Becoming current writes the view's block,
		// sheet, selection and cursor into it.
		void setCurrent(bool current);
		bool isCurrent() const { return m_current; }
		// The view's selection: the session's while it is current at the session's location, else its own copy.
		const std::vector<Id>& selection() const;
		// The frame to colour from (null = edit mode) and the instance path of the block in the frame's model.
		// Each frame advances the view's animation state (I-005) on the frame's simulation time: rate rules (the
		// motor's turning arc) move by the simulated time since the last frame and transitions ease, so the symbols
		// move only while frames arrive (running or single steps) and stand still while paused; the view has no
		// timer of its own. Null, another block or a jump back in time starts the animation over.
		void setFrame(std::shared_ptr<const Frame> frame, const InstancePath& blockPath = {});
		// The frame shown; null in edit mode.
		const std::shared_ptr<const Frame>& frame() const { return m_frame; }
		// The instance path of the shown block in the frame's model (setFrame).
		const InstancePath& framePath() const { return m_blockPath; }
		// Shows the latest frame of the session's simulation at the view's location (none while editing).
		void refreshFrame();
		// Test hook: the animation values the view draws (empty in edit mode).
		const AnimationState& animation() const { return m_animation; }
		void setTheme(Theme::Kind theme);
		Theme::Kind theme() const { return m_theme; }

		// Current-flow dots while simulating (view.toggleFlow, key C).
		void setFlowVisible(bool visible);
		bool flowVisible() const { return m_flowVisible; }
		// The legend while simulating (view.toggleLegend).
		void setLegendEnabled(bool enabled);
		bool legendEnabled() const { return m_legendEnabled; }
		// The legend is drawn: enabled and simulating (a frame is shown).
		bool legendVisible() const { return m_legendEnabled && m_frame != nullptr; }

		const Project* project() const;
		QUuid block() const;
		Id sheet() const;

		// Null restores the default tool (pan and zoom only). The view does not own the tool; it must outlive its
		// time as the active tool.
		void setTool(SheetTool* tool);
		SheetTool& tool() const { return *m_tool; }
		// The active tool changed its cursor or status hint.
		void toolStateChanged();
		// The active tool opened `element` (a double click on a part, SelectTool): emits elementActivated.
		void activateElement(Id element);

		// In-place text edit (T-113): a line edit "sheetView.<n>.textEdit" over the view with its left edge at the grid
		// point `at`, vertically centred on it, holding `text` (all selected) and offering `completions` (popup,
		// case-insensitive). It follows pan and zoom. Enter, or the field losing the focus, closes it and calls `done`
		// with the text, once; Esc closes it without calling. Another editText, closeTextEdit, a new tool or another
		// location closes an open one without calling. The view gets the focus back.
		void editText(const QPointF& at, const QString& text, const QStringList& completions, std::function<void(const QString&)> done);
		void closeTextEdit();
		// The open in-place editor; nullptr when there is none.
		QLineEdit* textEdit() const { return m_textEdit; }

		// Pan and zoom: `origin` is the grid point at the top-left corner of the viewport. In page mode (a sheet with a
		// format, T-136) every origin the view takes (pan, zoom about a point, fit, a restored viewport, bringIntoView,
		// a resize) is clamped so that the centre of the view stays on the paper.
		double zoom() const { return m_zoom; }
		QPointF origin() const { return m_origin; }
		double pixelsPerGrid() const { return kPixelsPerGrid * m_zoom; }
		// Zooms to `zoom` (clamped to 20-300 %) keeping the grid point under `anchor` (viewport) in place.
		void setZoom(double zoom, const QPointF& anchor);
		// Test hooks of the prebuild (I-039): starts it now and runs all its slices at once; it is running; the prepared
		// images kept (0 to 2); how many paints took one.
		void prebuildNow();
		bool prebuilding() const { return !m_prebuildTargets.empty(); }
		int preparedImages() const;
		int adoptedImages() const { return m_adopted; }
		void setOrigin(const QPointF& origin);
		// Fits the sheet's content into the view (zoom 100 % on an empty sheet). Without the mouse over the view, the
		// session's cursor goes to the middle of the view. F, the pending fit after setDocument/setSession/setLocation
		// and the first resize call it; the symbol editor's canvas fits the symbol instead (T-142).
		virtual void fit();
		// The same for `bounds` (grid units) instead of the content, e.g. the paper (view.fitPage, T-104).
		void fitRect(const QRectF& bounds);
		// Pans (zoom unchanged) so that `element` (as viewportPosition finds it) is in the centre of the view; false
		// when it is not on the shown sheet.
		bool centreOn(Id element);
		// Brings `elements` (instances, wires, labels or devices of the shown sheet; others are skipped) into view (T-135): when
		// their area (the boxes attend() draws) lies fully inside the viewport nothing moves; else the view centres on
		// it, keeping the zoom when the area plus kFrameMargin grid units on each side fits and zooming out just enough
		// when it does not (never in; not below kMinFitZoom). While the view has no size it waits for the first resize
		// (after a pending fit or viewport). False when none of them is on the shown sheet.
		bool bringIntoView(const std::vector<Id>& elements);
		// The grid area of `elements` on the shown sheet bringIntoView frames (null when none is on it); a test hook.
		QRectF elementArea(const std::vector<Id>& elements) const;
		// Pulses `element` (an instance or a wire of the shown sheet) in the highlight colour; false when it is not on
		// the shown sheet.
		bool attend(Id element);
		// Test hooks: the element attend() pulses (0 when none or the time is up) and its intensity now, 0 to 1.
		Id attention() const { return m_attention; }
		double attentionIntensity() const;

		// Net highlight (see above). highlightNet: the net of the wire or label `element`, or of `pin`, on the shown
		// sheet; false (nothing changes) when it is not there. highlightNetAt: of the label, else the pin, else the wire
		// at a viewport point.
		bool highlightNet(Id element);
		bool highlightNet(const PinRef& pin);
		bool highlightNetAt(const QPointF& viewport);
		void armNetHighlight();
		bool netHighlightArmed() const { return m_netPicking; }
		// Ends the highlight and picking.
		void clearNetHighlight();
		// Test hook: what is highlighted on the shown sheet; nullptr when nothing is.
		const SheetNet* netHighlight() const;
		// The mouse position over the view (the last move or press of the mouse, not of the keyboard cursor); nullopt
		// while the mouse is not over it.
		std::optional<QPointF> pointer() const { return m_pointer; }

		QPointF toGrid(const QPointF& viewport) const;
		QPointF toViewport(const QPointF& grid) const;

		// The keyboard cursor (the grid point the mouse or the arrow keys left it at).
		QPoint cursorGrid() const { return m_cursorGrid; }
		// Whether the keyboard cursor is drawn: while the view has the focus; while simulating (T-214) only after an
		// arrow key or Enter, until the mouse moves again. Keyboard operation works either way.
		bool keyboardCursorShown() const { return hasFocus() && (m_frame == nullptr || m_cursorByKeys); }
		// Moves the keyboard cursor to `grid` like the arrow keys: pans to keep it inside and moves the tool's
		// mouse there.
		void setCursorGrid(const QPoint& grid);

		// Test hooks (section 9). The viewport position of an element of the shown sheet, given by id or notation:
		// an instance: the centre of its box; a device: its first instance on this sheet; a wire: the middle of its
		// first segment. With `pin` (terminal designation or pin name, case-insensitive) the pin of the instance;
		// for a device the first of its instances on this sheet with that pin. Notation: `K1`, `-k1`, `#17` and
		// `K1.13` (= element `K1`, pin `13`). nullopt when it names nothing on this sheet. The point may lie
		// outside the widget.
		std::optional<QPointF> viewportPosition(Id element, const QString& pin = {}) const;
		std::optional<QPointF> viewportPosition(const QString& notation, const QString& pin = {}) const;
		// The topmost element (instance or wire id) at a viewport point; 0 when there is none.
		Id elementAt(const QPointF& viewport) const;

	signals:
		// The grid point nearest to the mouse, on every change while the mouse is over the view.
		void cursorGridPositionChanged(const QPoint& grid);
		void zoomChanged(double zoom);
		void statusHintChanged(const QString& hint);
		// A part was opened for editing (activateElement); the main window shows its properties.
		void elementActivated(Id element);
		// A part was dropped on the view (kDefinitionMimeType); the main window places it there.
		void definitionDropped(const QString& definition, const QPoint& grid);
		// The view's block, sheet or instance path changed (setLocation, openInstance, openParent).
		void locationMoved();
		// A move into a locked block was refused (T-085): edit.locked (source Edit; definition id, English name).
		void openRefused(const CircuitSimulator::Diagnostic& diagnostic);
		// The block instance under the mouse changed (I-013): view.down's enabled state follows.
		void hoveredBlockChanged();

	protected:
		// ShortcutOverride: the tool may claim the key (SheetTool::shortcutOverride); Hide drops the static-layer image.
		bool event(QEvent* event) override;
		void paintEvent(QPaintEvent* event) override;
		void resizeEvent(QResizeEvent* event) override;
		void mousePressEvent(QMouseEvent* event) override;
		void mouseMoveEvent(QMouseEvent* event) override;
		void mouseReleaseEvent(QMouseEvent* event) override;
		void mouseDoubleClickEvent(QMouseEvent* event) override;
		void leaveEvent(QEvent* event) override;
		void wheelEvent(QWheelEvent* event) override;
		void keyPressEvent(QKeyEvent* event) override;
		void keyReleaseEvent(QKeyEvent* event) override;
		void focusInEvent(QFocusEvent* event) override;
		void focusOutEvent(QFocusEvent* event) override;
		void dragEnterEvent(QDragEnterEvent* event) override;
		void dragMoveEvent(QDragMoveEvent* event) override;
		void dropEvent(QDropEvent* event) override;
		bool eventFilter(QObject* watched, QEvent* event) override;	// Esc in the in-place editor

	private:
		const Definition* blockDefinition() const;
		// `origin` moved so that the view's centre lies on the paper of the shown sheet (T-136); unchanged without one.
		// At `zoom` when given (the prebuild), else the view's.
		QPointF clampedOrigin(const QPointF& origin, std::optional<double> zoom = std::nullopt) const;
		// The renderer settings of a paint at `zoom` (grid and text switches) as paintEvent sets them.
		void configureRenderer(SheetRenderer& renderer, const Definition& definition, double zoom) const;
		// The prebuild (I-039): its targets from the view and the mouse, one slice, and stopping it.
		void startPrebuild();
		void prebuildSlice();
		void cancelPrebuild();
		void attachSession(ProjectSession* session);
		// Current and the session is at this view's location: the session's selection is the view's.
		bool sharesSelection() const;
		void requestFit();
		// The session's cursor (edit.paste, edit.place) and the keyboard cursor to the grid point nearest to `viewport`.
		void setSessionCursor(const QPointF& viewport);
		// Arrows and Enter (keyboard cursor); true when taken.
		bool cursorKeyPress(QKeyEvent* event);
		// A synthetic mouse event of the keyboard cursor at `grid`, through the same handlers as the mouse.
		void sendCursorMouse(QEvent::Type type, const QPoint& grid, Qt::KeyboardModifiers modifiers);
		void releaseCursorKey();
		bool acceptsDrop(const QDropEvent* event) const;
		// Closes the in-place editor; with `commit` calls its `done`.
		void finishTextEdit(bool commit);
		// Puts the in-place editor at its grid point after a pan or zoom.
		void placeTextEdit();
		void paintAttention(QPainter& painter, const Theme& theme) const;
		void paintNetHighlight(QPainter& painter, const Theme& theme) const;
		// Ends picking only: the cursor and status hint of the tool come back.
		void endNetPicking();
		// The frame at the view's live path, or none (livePath).
		void showFrame(std::shared_ptr<const Frame> frame);
		// Moves to (block, sheet, path); as the current view also the session's location, with an empty selection.
		void moveTo(const QUuid& block, Id sheet, const InstancePath& path);
		// `block` is locked and not the shown one (T-085): true, and emits openRefused when `report` is set.
		bool lockedAway(const QUuid& block, bool report);
		void updateBreadcrumb();
		// The place openLevel(level) goes to (see there); nullopt when there is none. A locked block is not checked.
		std::optional<Place> levelPlace(std::size_t level) const;
		Redirect m_redirect;
		bool stepHistory(std::vector<Place>& from, std::vector<Place>& to);
		// The viewport of a place (T-139): the grid point in the middle of the view and the zoom.
		struct Viewport
		{
			QPointF centre;
			double zoom = 1;
		};
		// Shows `viewport` instead of the pending fit; waits for the first resize while the view has no size.
		void applyViewport(const Viewport& viewport);
		std::map<std::tuple<QUuid, Id, InstancePath>, Viewport> m_viewports;	// per place left
		std::optional<Viewport> m_viewportPending;
		// The selected block instance openChild() enters (0 = none) and the place one level down towards m_leftChild.
		Id selectedBlockInstance() const;
		// The block instance of the shown sheet `instance` is, 0 when it is none (or a block without sheets).
		Id blockInstance(Id instance) const;
		// The block instance under the mouse (I-013): set on each mouse move over the view, 0 when the mouse left it.
		void setHoveredBlock(Id instance);
		Id m_hoveredBlock = 0;
		std::optional<Place> placeTowardsLeftChild() const;
		// The place the view last came up from (openLevel); kept while the view is on its path upwards.
		std::optional<Place> m_leftChild;

		SheetTool m_defaultTool;
		SheetTool* m_tool = &m_defaultTool;
		QPointer<ProjectSession> m_session;
		std::vector<QMetaObject::Connection> m_connections;
		const Project* m_project = nullptr;
		QUuid m_block;	// null with a session: the session's current block, sheet and instance path
		Id m_sheet = 0;
		InstancePath m_instancePath;
		bool m_chooser = false;		// the block was opened without a path: the breadcrumb offers its instances
		std::vector<Place> m_back;
		std::vector<Place> m_forward;
		bool m_navigating = false;	// back() or forward() moves: no history entry
		QWidget* m_breadcrumb = nullptr;
		std::vector<QToolButton*> m_crumbs;		// one per level, reused
		std::vector<QLabel*> m_crumbSeparators;	// before each level but the first
		QComboBox* m_instances = nullptr;		// the instance chooser
		QLabel* m_readOnly = nullptr;			// the read-only marker
		bool m_current = true;
		std::vector<Id> m_selection;	// kept while not sharing the session's (sharesSelection)
		std::shared_ptr<const Frame> m_frame;
		InstancePath m_blockPath;
		AnimationState m_animation;	// advanced by setFrame
		QUuid m_animatedBlock;		// the block m_animation holds values of
		StaticLayerCache m_staticLayers;	// layers 1-3 as an image (T-122)
		// The prebuild (I-039): the zooms one notch in and out with their origins, the slice it is at, the view it was
		// started from (another zoom, origin or size stops it), and the images prepared for the targets.
		struct PrebuildTarget
		{
			double zoom = 1;
			QPointF origin;
		};
		std::vector<PrebuildTarget> m_prebuildTargets;
		int m_prebuildStep = 0;
		double m_prebuildZoom = 0;
		QPointF m_prebuildOrigin;
		QSize m_prebuildSize;
		StaticLayerCache m_prepared[2];
		QTimer* m_prebuildIdle = nullptr;	// single shot, kPrebuildIdleMs after the last wheel zoom
		QTimer* m_prebuildSlice = nullptr;	// 0 ms: one slice per event loop pass
		QPointF m_wheelAnchor;				// the last wheel zoom's position
		double m_paintedZoom = 0;			// the zoom of the last paint (a new one may take a prepared image)
		int m_adopted = 0;
		int m_pageNumber = 0;	// setDocumentPage
		int m_pageCount = 0;
		Theme::Kind m_theme = Theme::Kind::Dark;
		bool m_flowVisible = true;
		bool m_legendEnabled = true;

		double m_zoom = 1;
		QPointF m_origin;
		bool m_fitPending = false;
		bool m_fitUnpainted = false;	// the last fit was not painted yet and the view not moved since: a resize fits again (I-035)
		std::vector<Id> m_framePending;	// bringIntoView before the first resize
		bool m_panning = false;
		QPointF m_panFrom;
		QPoint m_cursorGrid;
		bool m_cursorKeyDown = false;	// Enter is held: the tool got the press, the release is due
		bool m_cursorByKeys = false;	// while simulating: a cursor key showed the keyboard cursor, a mouse move hides it
		Id m_attention = 0;				// attend()
		QElapsedTimer m_attentionClock;
		QTimer* m_attentionTimer = nullptr;
		QLineEdit* m_textEdit = nullptr;	// editText
		QPointF m_textAt;
		std::function<void(const QString&)> m_textDone;
		struct NetHighlight
		{
			QUuid block;
			Id sheet = 0;
			SheetNet net;
		};
		std::optional<NetHighlight> m_netHighlight;
		bool m_netPicking = false;
		bool m_swallowRelease = false;	// the press ended picking: its release goes nowhere
		std::optional<QPointF> m_pointer;
		bool m_cursorMouse = false;	// sendCursorMouse runs: the event is the keyboard cursor's, not the mouse's
	};

	// Adds the commands of the sheet view to `registry` (ids view.*, absent in the CLI; edit and simulation mode). They
	// act on `view()`, the focused sheet view, and fail with command.disabled while it is null:
	//   view.toggleFlow {on?} -> on       current-flow dots, default shortcut C
	//   view.toggleLegend {on?} -> on     the net colour legend while simulating
	// Without `on` they flip the state. Navigation (T-075), enabled while there is somewhere to go:
	//   view.up                           pops out one level (openParent), Alt+Up (and PageUp, AppSettingsStore)
	//   view.down                         goes down one level (openChild, T-094; addViewDownCommand), PageDown
	//   view.back                         the previous location of the view's history, Alt+Left (and mouse Back)
	//   view.forward                      the next one, Alt+Right (and mouse Forward)
	// The keys and mouse buttons of the four are settings (AppSettingsStore group navigation; MouseNavigation).
	//   view.fitPage                      zooms to the paper (fitRect), enabled on a sheet with a format (T-104)
	//   view.highlightNet {element?}      the net highlight (T-132, H; addViewHighlightNetCommand)
	CIRCUIT_SIMULATOR_API void addSheetViewCommands(CommandRegistry& registry, std::function<SheetView*()> view);
	// Adds view.down (ViewDownCommand.cpp); addSheetViewCommands calls it.
	void addViewDownCommand(CommandRegistry& registry, std::function<SheetView*()> view);
	// Adds view.fitPage (ViewFitPageCommand.cpp, T-104): zooms to the paper of a sheet with a format; addSheetViewCommands calls it.
	void addViewFitPageCommand(CommandRegistry& registry, std::function<SheetView*()> view);
	// Adds view.highlightNet {element?} (NetHighlight.cpp, T-132; key H, edit and simulation mode): with `element` (a
	// wire or label of the shown sheet) the view highlights its net, without it as described at SheetView; data
	// {armed, wires, labels, pins: [[instance, pin], ...]}. addSheetViewCommands calls it.
	void addViewHighlightNetCommand(CommandRegistry& registry, std::function<SheetView*()> view);
}
