// @file WireTool.h
// @brief The wire tool (05-editor-architecture, section 4; T-042; web app addWire): click by click, an L-shaped
// orthogonal wire per click through edit.addWire, finished by a click on a pin or a wire (T-093).
#pragma once

#include "ui/ActionHub.h"
#include "ui/SheetTool.h"
#include <QPoint>
#include <optional>

namespace CircuitSimulator
{
	// Edit mode only (in simulation mode it takes nothing). Points snap to a pin within kPinSnapPixels (at least half
	// a grid), else to the nearest grid point.
	// - The first left click starts a wire. Every further click runs one edit.addWire from the last point to the
	//   clicked one: horizontal first, then vertical (the web app's L), a wire of one or two segments, one undo step
	//   per click. A click that lands on a connection (a pin, or a point on a wire of the sheet before this click;
	//   connectsAt) completes the wire: the drawing stops there and the next click starts a new wire (T-093). A click
	//   in free space makes the clicked point the start of the next piece (a fixpoint). A click on the last point
	//   finishes.
	// - The preview is the dashed L from the last point to the mouse, and a ring at the snapped mouse point.
	// - Right click or Esc: while drawing it finishes the wire (the tool stays); otherwise it returns to the select
	//   tool (tool.select), as the web app does.
	// Commands go through the action hub, so a refused wire reaches ActionHub::commandFailed; the drawing goes on
	// from the last point.
	class CIRCUIT_SIMULATOR_API WireTool : public SheetTool
	{
	public:
		static constexpr double kPinSnapPixels = 8;

		explicit WireTool(ActionHub& hub);

		void activate(SheetView& view) override;
		void deactivate(SheetView& view) override;
		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseMove(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		bool keyPress(SheetView& view, QKeyEvent* event) override;
		bool shortcutOverride(SheetView& view, QKeyEvent* event) override;
		void paintOverlay(const SheetView& view, QPainter& painter) const override;
		QCursor cursor() const override;
		QString statusHint() const override;

		// The grid point a click at `viewport` uses: a pin of the shown sheet nearby, else the nearest grid point.
		static QPoint snap(const SheetView& view, const QPointF& viewport);
		// The points of the wire from `from` to `to`: horizontal first, then vertical; the corner is left out when
		// the two lie on one line.
		static QList<QPoint> lShape(const QPoint& from, const QPoint& to);
		// A wire ending at `grid` would connect there: a pin or a point on a wire of the shown sheet lies on it.
		static bool connectsAt(const SheetView& view, const QPoint& grid);

		// The last point while a wire is being drawn.
		std::optional<QPoint> start() const { return m_start; }

	private:
		void finish(SheetView& view);
		bool active() const;

		ActionHub& m_hub;
		std::optional<QPoint> m_start;
		std::optional<QPoint> m_mouse;	// snapped; none until the mouse moved over the view
	};
}
