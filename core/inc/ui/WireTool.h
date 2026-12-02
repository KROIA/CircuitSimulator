// @file WireTool.h
// @brief The wire tool (05-editor-architecture, section 4; T-042; KiCad style since T-129): click by click an
// orthogonal chain that the tool keeps until it is finished, then one edit.addWire (one undo step per chain).
#pragma once

#include "edit/Transaction.h"
#include "ui/ActionHub.h"
#include "ui/SheetTool.h"
#include <QList>
#include <QPoint>
#include <memory>
#include <optional>
#include <tuple>

namespace CircuitSimulator
{
	// Edit mode only (in simulation mode it takes nothing). Points snap to a pin, else a label point, else a point on a
	// wire within kPinSnapPixels (at least half a grid), else to the nearest grid point (snap).
	// - The first left click starts a chain. Every further click adds the piece from the last point to the clicked one:
	//   one straight run, or two at right angles (an elbow). The chain stays in the tool (nothing is in the document
	//   yet) until it is finished; finishing runs one edit.addWire with the whole chain, so one undo step per chain
	//   (T-129 decision 1).
	// - Finishing: a click that lands on a connection (a pin, a label point, a point on a wire of the sheet, or a point
	//   of the chain itself; connectsAt) adds its piece and finishes; a double click finishes at its point; a click on
	//   the last point and a right click finish at the last point. A chain of one point finishes as nothing.
	// - Esc discards the unfinished chain (T-129 decision 2); with no chain Esc and a right click return to the select
	//   tool (tool.select).
	// - Posture: which way the elbow turns. After each point the first mouse move that leaves the point decides it:
	//   mostly sideways (|dx| >= |dy|) runs horizontally first, mostly up or down vertically first. While a chain is open,
	//   `/` switches it, and the switched posture holds until the next point.
	// - The preview is the chain so far (solid) and the elbow to the mouse (dashed), with a ring at the snapped mouse
	//   point; where a click would connect, the ring is drawn bold with a dot inside (the connect ring).
	// - Typed logic wires (T-233, D-072): a chain that starts on a logic net (a pin, wire or label of it) is previewed in
	//   the style of that net's signal type (startType(); colour, width and pattern of currentWireStyles()), the elbow
	//   to the mouse fainter. Where a click would connect nets of different signal types, the connect ring shows the
	//   refusal instead (warn colour, struck through; mouseRefused()): the tool tries the chain on a copy of the project
	//   and asks Transaction::logicTypeMismatch(), the check that refuses the commit.
	// Commands go through the action hub, so a refused chain reaches ActionHub::commandFailed and stays open.
	class CIRCUIT_SIMULATOR_API WireTool : public SheetTool
	{
	public:
		static constexpr double kPinSnapPixels = 8;

		explicit WireTool(ActionHub& hub);
		~WireTool() override;

		void activate(SheetView& view) override;
		void deactivate(SheetView& view) override;
		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseMove(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		bool mouseDoubleClick(SheetView& view, QMouseEvent* event) override;
		bool keyPress(SheetView& view, QKeyEvent* event) override;
		bool shortcutOverride(SheetView& view, QKeyEvent* event) override;
		void paintOverlay(const SheetView& view, QPainter& painter) const override;
		QCursor cursor() const override;
		QString statusHint() const override;

		// The grid point a click at `viewport` uses: a pin of the shown sheet within kPinSnapPixels, else the nearest
		// grid point. With `connections` (the wire tool) a label point, else the nearest point on a wire within the same
		// distance comes before the grid point (T-129), so a click near a wire lands on it at any zoom. The label tool
		// snaps to pins only. In page mode the grid point is clamped into the frame's drawing area (T-136), so wire
		// corners and labels are drawn inside it.
		static QPoint snap(const SheetView& view, const QPointF& viewport, bool connections = false);
		// The points of the run from `from` to `to`: horizontal first (vertical first with `verticalFirst`); the corner
		// is left out when the two lie on one line.
		static QList<QPoint> lShape(const QPoint& from, const QPoint& to, bool verticalFirst = false);
		// A wire ending at `grid` would connect there: a pin, a label point or a point on a wire of the shown sheet lies
		// on it.
		static bool connectsAt(const SheetView& view, const QPoint& grid);

		// The last point while a chain is being drawn.
		std::optional<QPoint> start() const;
		// The points of the open chain (empty when none is open).
		const QList<QPoint>& chain() const { return m_chain; }
		// The posture of the next piece: vertical first.
		bool verticalFirst() const { return m_posture == Posture::Vertical; }
		// The snapped mouse point and whether a click there would connect (the connect ring).
		std::optional<QPoint> mousePoint() const { return m_mouse; }
		bool mouseConnects() const { return m_connects; }
		// A click at the mouse point would connect nets of different signal types (T-233): refused, the ring shows it.
		bool mouseRefused() const { return m_refused; }
		// The signal type of the logic net the open chain starts on (bit, int, real); empty when none is open or it
		// starts on no logic net.
		const QString& startType() const { return m_startType; }
		// The signal type of the logic net at `grid` on the shown sheet (a pin, a label point or a wire point there);
		// empty when there is none.
		static QString logicTypeAt(const SheetView& view, const QPoint& grid);

	private:
		enum class Posture
		{
			Undecided,	// drawn horizontal first until the mouse leaves the last point; `/` and the mouse decide it
			Horizontal,
			Vertical
		};

		// A left click at `point`; true when it finished the chain.
		bool click(SheetView& view, const QPoint& point);
		// Commits the chain (one edit.addWire) and closes it; a chain of one point closes without a command. False
		// when the command was refused (the chain stays open).
		bool commit(SheetView& view);
		void discard(SheetView& view);
		void setMouse(const SheetView& view, const QPoint& point);
		// `point` lies on the open chain (a point or inside one of its pieces).
		bool onChain(const QPoint& point) const;
		bool active() const;
		// The chain plus the elbow to `point` would join logic nets of different types (tried on m_scratch).
		bool wouldMismatch(const SheetView& view, const QPoint& point);

		ActionHub& m_hub;
		QList<QPoint> m_chain;
		Posture m_posture = Posture::Undecided;
		std::optional<QPoint> m_mouse;	// snapped; none until the mouse moved over the view
		bool m_connects = false;		// a click at m_mouse would connect
		bool m_refused = false;			// ... and the commit would refuse it (edit.logicTypeMismatch)
		QString m_startType;			// the signal type at the chain's first point
		// A copy of the project the chain is tried on (T-233), made when needed and again after the shown block changed.
		std::unique_ptr<Project> m_scratch;
		std::unique_ptr<Transaction> m_scratchEdit;
		quint64 m_scratchStamp = 0;
		std::optional<std::tuple<QPoint, qsizetype, bool>> m_tried;	// the mouse point, chain size and posture last tried
	};
}
