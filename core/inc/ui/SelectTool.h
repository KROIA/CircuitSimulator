// @file SelectTool.h
// @brief The select and move tool (05-editor-architecture, sections 4 and 5; T-041): the default edit-mode tool.
// Click selects, Ctrl+click adds or removes, Shift+drag selects an area, a drag on a part or wire moves the selection
// (one edit.move on release; Alt: detached, T-129), a drag on a wire end moves that point (one edit.moveWireVertex,
// T-093), a double click on a wire or U selects its connection (T-129), a drag on empty space pans; the right button
// opens the context menu; a right-button drag selects an area (T-154); Ctrl+click on a page reference goes to its
// counterpart (T-156).
#pragma once

#include "render/HitTest.h"
#include "ui/ActionHub.h"
#include "ui/CrossReferenceNavigation.h"
#include "ui/MoveMode.h"
#include "ui/SheetTool.h"
#include <QColor>
#include <QMetaObject>
#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QStringList>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QMenu;

namespace CircuitSimulator
{
	class Project;
	class Transaction;
	struct Theme;

	// Left button, edit mode only (in simulation mode it takes nothing):
	// - press on an element (instance or wire) not selected: it becomes the selection; on one already selected the
	//   selection stays (a release without moving makes the element the only selection). Ctrl+press toggles the
	//   element in the selection. Moving past the drag distance previews the move: the view draws the sheet as the
	//   move will leave it (previewBlock(): edit.move run on a copy of the project, so the parts, the wires that
	//   follow them and the junctions look exactly as after the release); the release runs one edit.move with the
	//   selection and the grid offset (one undo step). Wires are segments (T-129): a click on a wire selects that one
	//   segment, and the drag is KiCad's drag (attached wires follow, an end on a pin that stays keeps it through a new
	//   piece, labels on it ride along). Alt held at the press moves detached (edit.move {detach: true}): only the
	//   selection moves. The preview runs the same edit, detached or not, so it always matches the result.
	// - press without modifiers on a wire vertex (an end, or a corner of an old polyline, within the hit tolerance, not
	//   inside a part's box) (T-093): the wire becomes the selection and the vertex the selected vertex; a drag
	//   moves the point by whole grid steps, previewed the same way, and the release runs one edit.moveWireVertex
	//   (every segment ending there follows; an end may leave a pin, T-129). When the point merged away (result -1)
	//   no vertex stays selected. Where several segments end at the point, the hit is (vertexAt, deterministic): a
	//   selected segment first, else the segment whose direction from the point is nearest to the direction of the
	//   mouse from it (only one pointing within 90 degrees of it counts), else the lowest id.
	//   Each selected wire shows grips at its ends (grips(): hollow squares in `sel`); the hovered vertex is marked
	//   hollow, the selected vertex filled. A refused move shows no preview and the release reports the refusal.
	// - press on a part's text (T-134, T-133; instanceLabelAt(): its tag, a text field outside its drawing, its contact
	//   mirror or "/1.3" text), not on a net label over it: the part becomes the only selection, as a click on it. Without
	//   modifiers a drag moves only that text, by 0.25 grid steps on the sheet, previewed like a move; the release runs one
	//   edit.setInstanceText {instance, key, x, y} with the new offset in the part's frame (one undo step; none when it
	//   ends where it started). With Ctrl or Shift the text counts as its part (toggle, rubber band). Below the text zoom
	//   texts are not hit. A click (or drag) on a contact mirror also selects the mirror itself (T-220,
	//   selectedMirror()): it is drawn with a wider frame, and Delete (edit.delete's key, claimed in shortcutOverride
	//   before the window's shortcut) hides only the mirror: edit.setInstanceText {key xref, shown: false}, one undo
	//   step; the part stays. Properties "Show contact mirror" brings it back. Any other press, Esc or another
	//   selection ends it. The ribbon's Delete still deletes the selected part.
	// - press on empty space: a drag pans the sheet (the web app's behaviour); a click without moving clears the
	//   selection (with Ctrl it keeps it).
	// - Shift+press anywhere: rubber band; the release selects what it takes (HitTest elementsIn). As in KiCad (T-170)
	//   the horizontal direction decides (areaSelectionOf): dragged left to right it is a window (what lies wholly
	//   inside: a part's body and pins, not its movable texts), right to left a crossing (also what it touches: a
	//   part's body, a pin or a movable text, a wire segment, a label or a graphic's stroke). The vertical direction
	//   does not matter. paintArea draws a window solid, a crossing dashed with another tint.
	//   Ctrl+Shift adds to the selection. A Shift+click without moving acts as a click.
	// - double click on a part (instance): it becomes the only selection and the view reports it
	//   (SheetView::activateElement; the main window shows the Properties panel and focuses the tag field). On a
	//   block instance the view pushes into it instead (SheetView::openInstance, T-075): the block's definition,
	//   shared by all its instances, is edited there.
	// - double click on a label or a text graphic (T-113): the in-place editor opens over it (editText).
	// - double click on a wire (T-129): edit.selectConnection {connection: true} on it, the run up to junctions, pins
	//   and labels; again on the selection that made: the whole net on the sheet (the first click of the second double
	//   click shrinks the selection to one segment; the double click puts the connection back first, so the command
	//   sees it unchanged). U selects the whole net at once (I-037).
	// - double click on a cross-reference text (T-116; before the above): a contact mirror row, a follower's "/1.3" or
	//   a page reference's partner text shows the place it names and selects the target (followCrossReference).
	// - Ctrl+press (Ctrl alone) on a page reference label with a partner (T-156): the view goes to the next same-name
	//   page reference (CrossReferences::nextPageReference: on the label jumped from last, the partner after the one
	//   reached then, so several partners cycle; else the first after the label in sheet, x, y order) the way a
	//   cross-reference text does (followCrossReference: another sheet is one step of the view's history, so view.back
	//   returns; the target is brought into view and becomes the selection). The selection is not toggled. While Ctrl
	//   is held over such a label the cursor is a pointing hand.
	// Movable texts (T-155): each movable text of the selected parts (instanceLabels) and the one under the mouse get a
	// thin frame in `sel` (labelFrames()); a dragged text, or the texts of a dragged selection, at the place the preview
	// draws them. None for a refused move, while an area is drawn, in move mode or below the text zoom. Drawn in the
	// tool overlay only, so never in print or export.
	// Right button: a drag past the drag distance draws a rubber band as Shift+drag does (T-154; Ctrl at the press
	// adds) and no menu opens; Esc cancels it. A right click without moving opens the context menu on release
	// (contextMenu). On a part's text it is the part's menu with "Reset Label Position"
	// (sheet.menu.resetLabel) first, enabled when the text was moved: edit.setInstanceText {x: 0, y: 0}. The Menu key
	// opens it at the mouse. On a block instance it also
	// offers Lock or Unlock, whichever changes the block it places (sheet.menu.lock / sheet.menu.unlock, T-096), and
	// first Open in New Tab (the action of view.openInNewTab, T-145), when that command is registered. On a wire or a
	// label of a logic net it ends with "Add <net> to Scope" (sheet.menu.scope.net, T-232: scope.add with
	// ScopePanel::netNotation()); not on a power net.
	// While the selection is pressed or dragged, the keys of edit.rotate (R) and edit.mirror (Shift+M) turn and mirror
	// the dragged selection at once (I-050), as move mode does: the preview shows it turned about the pivot the
	// commands use, moved by the drag's offset; the release runs edit.mirror, edit.rotate {steps} and edit.move as one
	// undo step "edit.move" (in page mode the move goes first when a turn alone would leave the frame; a refused turned
	// move changes nothing); Esc cancels the drag with its turns. During a wire vertex or part text drag these keys do
	// nothing (they do not reach the window's shortcuts either).
	// Keys: Esc cancels a drag or rubber band, else clears the selection (with nothing selected the view pops out of a
	// block instance, SheetView). The keys of edit.rotate (R), edit.mirror (Shift+M), edit.delete (Del) and
	// edit.selectConnection (U) and edit.moveSelection (M) trigger these actions when the window's shortcuts did not take
	// the key first.
	// After every document change, ids the current block no longer has (a wire merged away by normalizeWires) leave
	// the selection (pruneSelection).
	// F2 edits the only selected label or text graphic in place (editText).
	// Move mode (T-137, T-138; MoveMode): startMove (edit.moveSelection, M) lets the selection float, startPaste (the
	// interactive edit.paste and edit.duplicate) a fragment. The floating elements follow the mouse by whole grid steps,
	// relative to the view's cursor point at the start (SheetView::cursorGrid: the mouse, or the keyboard cursor, so
	// the arrows and Enter work too). They are drawn as a ghost in the tool overlay (the sheet's static layers stay as
	// they are): what the commit would change, in `sel` at reduced opacity. The keys of edit.rotate (R) and edit.mirror
	// (Shift+M) turn and mirror them; a left click places them as one undo step (MoveMode::commit); Esc or a right click
	// cancels and leaves the document and the undo stack as they were. A move the edit would refuse shows no ghost and
	// a click does not place it. A document change from elsewhere (undo, another command), another sheet in the view,
	// leaving the tool or simulation mode cancel it too.
	// A move the edit refuses shows dashed outlines at the new place instead of the preview: the boxes of the selected
	// instances, labels and graphics and the lines of the selected wires.
	// Commands go through the action hub, so failures reach ActionHub::commandFailed.
	class CIRCUIT_SIMULATOR_API SelectTool : public SheetTool
	{
	public:
		// Context menu ids by what was clicked (ActionHub::createMenu leaves out ids not registered (yet)).
		static const QStringList kPartMenu;
		static const QStringList kWireMenu;
		static const QStringList kEmptyMenu;
		// Object name of the context menu.
		static constexpr const char* kMenuName = "sheetView.contextMenu";
		// The command the context menu offers first on a block instance (T-145; MainWindow registers it).
		static constexpr const char* kOpenInNewTab = "view.openInNewTab";

		explicit SelectTool(ActionHub& hub);
		~SelectTool() override;

		void deactivate(SheetView& view) override;
		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseMove(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		bool mouseDoubleClick(SheetView& view, QMouseEvent* event) override;
		// The hovered vertex's mark goes when the mouse leaves the view or the view is fitted without it (I-029).
		void mouseLeave(SheetView& view) override;
		bool keyPress(SheetView& view, QKeyEvent* event) override;
		bool keyRelease(SheetView& view, QKeyEvent* event) override;
		bool shortcutOverride(SheetView& view, QKeyEvent* event) override;
		void paintOverlay(const SheetView& view, QPainter& painter) const override;
		const Definition* previewBlock() const override { return m_preview; }
		QCursor cursor() const override;
		QString statusHint() const override;

		// What a right click at `viewport` does before the menu opens: the element there becomes the selection
		// unless it is already part of it, empty space clears it, and the session's cursor is the nearest grid point
		// (for "paste here"). Returns the menu for that element (kPartMenu, kWireMenu or kEmptyMenu), named
		// kMenuName; the caller owns it.
		QMenu* contextMenu(SheetView& view, const QPointF& viewport);
		// In-place edit (T-113, SheetView::editText) of `element` on the shown sheet: a label's name (edit.renameLabel,
		// offering LabelTool::nameSuggestions) or a text graphic's text (edit.setGraphic); an unchanged or empty text
		// changes nothing. False when `element` is neither.
		bool editText(SheetView& view, Id element);

		// Move mode: the selected elements of the view's sheet float (false in simulation mode, while a drag or
		// another float runs, or with nothing selected on the sheet).
		bool startMove(SheetView& view);
		// Move mode for a fragment (JSON text) whose top-left corner starts at `at`; the commit is one edit.paste, as one
		// undo step labelled `label`. False when it cannot be read or pasted there, and as startMove.
		bool startPaste(SheetView& view, const QByteArray& fragment, const QPoint& at, const QString& label);
		// Move mode is on; its state (offset, turns) for tests and the status hint. nullptr while off.
		bool floating() const { return m_state == State::Float && m_float; }
		const MoveMode* moveMode() const { return floating() ? m_float.get() : nullptr; }

		// A move is being dragged (past the drag distance and not cancelled) and its grid offset.
		bool dragging() const { return m_state == State::Drag; }
		QPoint dragOffset() const { return m_offset; }
		// The turns of the dragged selection (I-050): quarter turns clockwise (0 to 3) after mirroring when
		// dragMirrored(), as move mode keeps them.
		int dragTurns() const { return m_turns; }
		bool dragMirrored() const { return m_mirrored; }
		// A rubber band is being drawn (Shift+drag or a right-button drag), and how it selects (T-170).
		bool banding() const { return m_state == State::Band && m_moved; }
		AreaSelection bandMode() const { return areaSelectionOf(m_pressGrid, m_currentGrid); }

		// Draws a rubber band from `from` to `to` (grid units; `pixel` = one pixel in them) as both select tools show it
		// (T-170): a window with a solid `sel` outline and a `sel` tint, a crossing with a dashed outline and a green
		// tint (areaFill).
		static void paintArea(QPainter& painter, const Theme& theme, const QPointF& from, const QPointF& to, double pixel);
		static QColor areaFill(const Theme& theme, AreaSelection mode);
		// A part's text is being dragged (T-134), and the offset (part frame) the release will set.
		bool draggingLabel() const { return m_state == State::LabelDrag; }
		QPointF labelOffset() const { return m_labelOffset; }
		// A wire vertex is being dragged (dragOffset() is its offset).
		bool draggingVertex() const { return m_state == State::VertexDrag; }
		// The drag moves detached (Alt held at the press).
		bool detached() const { return m_detach; }
		// Test hooks: the wire vertex under the mouse, and the selected one (only while its wire is the only selected
		// element); nullopt when there is none.
		std::optional<WireVertexHit> hoveredVertex() const { return m_hover; }
		std::optional<WireVertexHit> selectedVertex() const;
		// The grips drawn: the ends of each selected wire of the shown sheet (all points of an old polyline), in
		// selection order. None while dragging.
		std::vector<WireVertexHit> grips(const SheetView& view) const;
		// The wire vertex at a viewport point, unless a part's box is there (the tie rule above).
		std::optional<WireVertexHit> vertexAt(const SheetView& view, const QPointF& viewport) const;
		// The boxes (sheet grid units) of the movable texts framed now (T-155; see the class comment).
		std::vector<QRectF> labelFrames(const SheetView& view) const;
		// The contact mirror selected by a click on it (T-220): only while its part is the only selection and the mirror
		// is drawn (instanceLabels(), its box as drawn now); nullopt otherwise. Delete then hides it.
		std::optional<InstanceLabel> selectedMirror(const SheetView& view) const;
		// The page reference label with a partner under the mouse (T-156); 0 when none.
		Id hoveredPageReference() const { return m_pageReference; }
		// The page reference label with a partner at a viewport point of the shown sheet (pageReferenceUnder); 0 when
		// none or simulating.
		Id pageReferenceAt(const SheetView& view, const QPointF& viewport) const;
		// The jump of a Ctrl+click on the page reference `label` of the shown sheet (PageReferenceJumps, see the class
		// comment). False when it has no partner.
		bool followPageReference(SheetView& view, Id label);

	private:
		enum class State
		{
			Idle,
			Pressed,	// on a selected element; becomes Drag past the drag distance
			Drag,
			Band,
			Pan,
			VertexPressed,	// on a wire vertex; becomes VertexDrag past the drag distance
			VertexDrag,
			LabelPressed,	// on a part's text; becomes LabelDrag past the drag distance
			LabelDrag,
			RightPressed,	// right button down; becomes Band past the drag distance, else the menu opens on release
			Cancelled,	// Esc during a drag or rubber band: the rest of the press is ignored
			Float		// move mode (m_float)
		};

		std::vector<Id> selection() const;
		void select(std::vector<Id> ids);
		void openMenu(SheetView& view, const QPointF& viewport);
		// The release of a rubber band: what lies inside becomes the selection (added to it with Ctrl at the press).
		void finishBand(SheetView& view);
		// While idle: follows the mouse (hovered vertex, text and page reference) and Ctrl; true when anything changed.
		bool updateHover(const SheetView& view, const QPointF& viewport, Qt::KeyboardModifiers modifiers);
		// The part's text at a viewport point (instanceLabelAt), unless a net label is there or texts are not drawn.
		std::optional<InstanceLabel> labelAt(const SheetView& view, const QPointF& viewport) const;
		// Delete on the selected contact mirror (T-220): edit.setInstanceText {key xref, shown: false}, one undo step; the
		// part stays. False when no mirror is selected.
		bool hideSelectedMirror(SheetView& view);
		// Adds Lock or Unlock (sheet.menu.lock / sheet.menu.unlock) when `hit` is an instance of a block in `block`.
		void addLockAction(QMenu& menu, const Definition* block, Id hit);
		void setState(SheetView& view, State state);
		// Drops the ids the current block no longer has from the session's selection.
		void pruneSelection();
		// Runs the dragged edit on the scratch copy of the project for previewBlock(); the copy is made at the first
		// step of a drag and dropped with the drag.
		void updatePreview(const SheetView& view);
		void dropPreview();
		bool beginFloat(SheetView& view, std::unique_ptr<MoveMode> mode);
		// Ends move mode without a change (the view, when given, redraws).
		void cancelFloat();
		// The key of a command's action (edit.rotate, ...) was pressed.
		bool isCommandKey(const QKeyEvent* event, const char* id) const;
		// The key of edit.rotate or edit.mirror during a press or drag of the left button (I-050).
		bool isDragTurnKey(const QKeyEvent* event) const;
		// R or Shift+M while dragging the selection (I-050): turns or mirrors it about the pivot the release uses.
		void turnDrag(SheetView& view, bool mirror);
		// The dragged offset from the mouse, kept inside the frame (as turned), and the preview run again when it changed
		// or `force`.
		void updateDrag(SheetView& view, bool force);
		// Mirror and turn `ids` on the scratch copy as the drag's turns say, each step within the frame rule.
		bool turnScratch(const SheetView& view, const std::vector<Id>& ids);
		void ensureScratch(const SheetView& view);
		// The release of a turned drag: edit.mirror, edit.rotate and edit.move as one undo step "edit.move".
		void commitTurnedDrag(const SheetView& view);

		ActionHub& m_hub;
		State m_state = State::Idle;
		QPointF m_pressViewport;
		QPointF m_pressGrid;
		QPointF m_currentGrid;
		QPointF m_panFrom;
		QPoint m_offset;			// of the drag, kept inside the frame in page mode (T-136)
		bool m_clamped = false;		// m_offset is less than the mouse moved: the frame stopped it
		int m_turns = 0;			// of the dragged selection: quarter turns clockwise after mirroring (I-050)
		bool m_mirrored = false;
		bool m_moveFirst = false;	// the turned drag moves before it turns (a turn alone would leave the frame)
		std::optional<QRectF> m_turnedBounds;	// frame points of the selection as turned, in place (clamping, I-052)
		Id m_hit = 0;
		bool m_moved = false;		// past the drag distance since the press
		bool m_collapse = false;	// a click without moving makes m_hit the only selection
		bool m_additive = false;	// Ctrl held at the press
		bool m_detach = false;		// Alt held at the press: the drag moves detached
		bool m_rightPress = false;	// the press was the right button: a rubber band or the menu (T-154)
		bool m_ctrl = false;		// Ctrl held: the page reference cursor (T-156)
		Id m_pageReference = 0;		// the page reference with a partner under the mouse
		PageReferenceJumps m_jumps;	// the Ctrl+click jumps (shared with the operate tool, T-158)
		std::optional<InstanceLabel> m_hoverLabel;	// the movable text under the mouse (T-155)
		std::vector<Id> m_beforePress;	// the selection before the last press (the second double click of a connection)
		std::optional<WireVertexHit> m_hover;
		std::optional<WireVertexHit> m_vertex;	// the selected vertex
		std::optional<InstanceLabel> m_label;	// the text pressed on (T-134)
		std::optional<InstanceLabel> m_selectedMirror;	// the contact mirror clicked last (T-220; see selectedMirror())
		QPointF m_labelOffset;					// its offset while dragged (part frame)
		std::unique_ptr<Project> m_scratch;
		std::unique_ptr<Transaction> m_scratchEdit;	// on m_scratch, rolled back before each step
		const Definition* m_preview = nullptr;
		QMetaObject::Connection m_documentChanged;
		std::unique_ptr<MoveMode> m_float;	// move mode
		SheetView* m_floatView = nullptr;	// the view it runs in (deactivate ends it before a view goes)
		QPointF m_floatStart;				// grid point the offset counts from
		bool m_committing = false;			// the float's own commit changes the document
	};

	// Adds edit.moveSelection (M; MoveModeCommands.cpp, T-137) to the hub's session registry: enabled in edit mode with
	// a selection, it makes `tool` the tool of the focused view (`view`) and starts its move mode. Sets the hub's
	// handlers of edit.paste and edit.duplicate (T-138; call it after setUpClipboard): the keys, ribbon and menu paste
	// the system clipboard's fragment, or duplicate the selection, into move mode, so the copy follows the mouse until
	// a click places it (one undo step labelled edit.paste or edit.duplicate). Paste starts at the session's cursor (the
	// mouse, else the middle of the view), duplicate at the mouse over the view, else 2 grid right and down. When move
	// mode cannot start, the command runs as before and reports why. The commands themselves (scripts, the CLI) are
	// unchanged and place at once.
	CIRCUIT_SIMULATOR_API void addMoveModeCommands(ActionHub& hub, SelectTool& tool, std::function<SheetView*()> view);
}
