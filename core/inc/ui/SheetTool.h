// @file SheetTool.h
// @brief Tool interface of the sheet view (05-editor-architecture, section 4): a tool turns mouse and key input into
// command calls, holds only temporary state and draws it as an overlay.
#pragma once

#include "CircuitSimulator_base.h"
#include <QCursor>
#include <QString>

class QKeyEvent;
class QPointF;
class QMouseEvent;
class QPainter;
class QWheelEvent;

namespace CircuitSimulator
{
	class Definition;
	class SheetView;

	// The view forwards input to its active tool. Panning with the middle button stays with the view and never
	// reaches the tool; wheel and key events the tool does not take (returns false) go to the view (zoom, fit).
	// Positions are viewport pixels; SheetView::toGrid maps them to the sheet.
	// This base class is the default tool: it takes nothing and draws nothing (pan and zoom only).
	class CIRCUIT_SIMULATOR_API SheetTool
	{
	public:
		virtual ~SheetTool() = default;

		// The view made this tool active or replaced it. Drop temporary state in deactivate.
		virtual void activate(SheetView& view);
		virtual void deactivate(SheetView& view);

		// Return true when the event was taken.
		virtual bool mousePress(SheetView& view, QMouseEvent* event);
		virtual bool mouseMove(SheetView& view, QMouseEvent* event);
		virtual bool mouseRelease(SheetView& view, QMouseEvent* event);
		// The second press of a double click (its release follows as mouseRelease). Not taken, it reaches
		// mousePress like any press.
		virtual bool mouseDoubleClick(SheetView& view, QMouseEvent* event);
		virtual bool keyPress(SheetView& view, QKeyEvent* event);
		virtual bool keyRelease(SheetView& view, QKeyEvent* event);
		virtual bool wheel(SheetView& view, QWheelEvent* event);
		// The mouse left the view (QEvent::Leave), or the view was fitted or zoomed to a viewport without the mouse over it:
		// drop what marks the place under the mouse (a hover mark, I-029).
		virtual void mouseLeave(SheetView& view);
		// A key the window's shortcuts would take (R, Esc, ...): return true to have it delivered to keyPress
		// instead (QEvent::ShortcutOverride). Do not change state here; keyPress follows.
		virtual bool shortcutOverride(SheetView& view, QKeyEvent* event);

		// Draws temporary state (rubber band, preview) after the sheet. The painter is in grid units like the
		// renderer; SheetView::pixelsPerGrid converts pixel sizes.
		virtual void paintOverlay(const SheetView& view, QPainter& painter) const;
		// The view's block as it will be when the tool's drag ends (a move preview, T-093): the view draws it in place of
		// its block, with the same renderer, so the preview looks exactly like the result. nullptr: draw the block.
		virtual const Definition* previewBlock() const;

		// Cursor over the sheet and the status-bar hint (B1). After a change call SheetView::toolStateChanged.
		virtual QCursor cursor() const;
		virtual QString statusHint() const;
		// The tooltip at a viewport point (QEvent::ToolTip); empty shows none.
		virtual QString toolTip(const SheetView& view, const QPointF& position) const;
	};
}
