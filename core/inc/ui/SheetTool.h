// @file SheetTool.h
// @brief Tool interface of the sheet view (05-editor-architecture, section 4): a tool turns mouse and key input into
// command calls, holds only temporary state and draws it as an overlay.
#pragma once

#include "CircuitSimulator_base.h"
#include <QCursor>
#include <QString>

class QKeyEvent;
class QMouseEvent;
class QPainter;
class QWheelEvent;

namespace CircuitSimulator
{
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
		virtual bool keyPress(SheetView& view, QKeyEvent* event);
		virtual bool keyRelease(SheetView& view, QKeyEvent* event);
		virtual bool wheel(SheetView& view, QWheelEvent* event);

		// Draws temporary state (rubber band, preview) after the sheet. The painter is in grid units like the
		// renderer; SheetView::pixelsPerGrid converts pixel sizes.
		virtual void paintOverlay(const SheetView& view, QPainter& painter) const;

		// Cursor over the sheet and the status-bar hint (B1). After a change call SheetView::toolStateChanged.
		virtual QCursor cursor() const;
		virtual QString statusHint() const;
	};
}
