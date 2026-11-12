// @file SelectTool.h
// @brief The select and move tool (05-editor-architecture, sections 4 and 5; T-041): the default edit-mode tool.
// Click selects, Ctrl+click adds or removes, Shift+drag selects an area, a drag on a part moves the selection
// (one edit.move on release), a drag on empty space pans; the right button opens the context menu.
#pragma once

#include "ui/ActionHub.h"
#include "ui/SheetTool.h"
#include <QPoint>
#include <QPointF>
#include <QStringList>
#include <vector>

class QMenu;

namespace CircuitSimulator
{
	// Left button, edit mode only (in simulation mode it takes nothing):
	// - press on an element (instance or wire) not selected: it becomes the selection; on one already selected the
	//   selection stays (a release without moving makes the element the only selection). Ctrl+press toggles the
	//   element in the selection. Moving past the drag distance previews the move as an overlay; the release runs
	//   one edit.move with the selection and the grid offset (one undo step).
	// - press on empty space: a drag pans the sheet (the web app's behaviour); a click without moving clears the
	//   selection (with Ctrl it keeps it).
	// - Shift+press anywhere: rubber band; the release selects what lies wholly inside (HitTest elementsIn).
	//   Ctrl+Shift adds to the selection. A Shift+click without moving acts as a click.
	// - double click on a part (instance): it becomes the only selection and the view reports it
	//   (SheetView::activateElement; the main window shows the Properties panel and focuses the tag field). On a
	//   block instance the view pushes into it instead (SheetView::openInstance, T-075): the block's definition,
	//   shared by all its instances, is edited there.
	// Right button: the context menu (contextMenu). The Menu key opens it at the mouse.
	// Keys: Esc cancels a drag or rubber band, else clears the selection (with nothing selected the view pops out of a
	// block instance, SheetView). The keys of edit.rotate (R), edit.mirror
	// (Shift+M) and edit.delete (Del) trigger these actions when the window's shortcuts did not take the key first.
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

		explicit SelectTool(ActionHub& hub);

		void deactivate(SheetView& view) override;
		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseMove(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		bool mouseDoubleClick(SheetView& view, QMouseEvent* event) override;
		bool keyPress(SheetView& view, QKeyEvent* event) override;
		void paintOverlay(const SheetView& view, QPainter& painter) const override;
		QCursor cursor() const override;
		QString statusHint() const override;

		// What a right click at `viewport` does before the menu opens: the element there becomes the selection
		// unless it is already part of it, empty space clears it, and the session's cursor is the nearest grid point
		// (for "paste here"). Returns the menu for that element (kPartMenu, kWireMenu or kEmptyMenu), named
		// kMenuName; the caller owns it.
		QMenu* contextMenu(SheetView& view, const QPointF& viewport);

		// A move is being dragged (past the drag distance and not cancelled) and its grid offset.
		bool dragging() const { return m_state == State::Drag; }
		QPoint dragOffset() const { return m_offset; }
		// A rubber band is being drawn.
		bool banding() const { return m_state == State::Band && m_moved; }

	private:
		enum class State
		{
			Idle,
			Pressed,	// on a selected element; becomes Drag past the drag distance
			Drag,
			Band,
			Pan,
			Cancelled	// Esc during a drag or rubber band: the rest of the press is ignored
		};

		std::vector<Id> selection() const;
		void select(std::vector<Id> ids);
		void openMenu(SheetView& view, const QPointF& viewport);
		void setState(SheetView& view, State state);

		ActionHub& m_hub;
		State m_state = State::Idle;
		QPointF m_pressViewport;
		QPointF m_pressGrid;
		QPointF m_currentGrid;
		QPointF m_panFrom;
		QPoint m_offset;
		Id m_hit = 0;
		bool m_moved = false;		// past the drag distance since the press
		bool m_collapse = false;	// a click without moving makes m_hit the only selection
		bool m_additive = false;	// Ctrl held at the press
	};
}
