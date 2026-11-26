// @file SymbolTools.h
// @brief The tools of the symbol editor's canvas (T-118): the ShapeTools' symbol target, select (move, resize,
// rubber band, in-place text edit), text field and pin.
#pragma once

#include "ui/ShapeTools.h"
#include "ui/SymbolEditor.h"
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	// The edited symbol as a ShapeTarget (T-113 designed the tools for it): editable as SymbolEditor::editable; points
	// snap to SymbolEditor::kSnap (Alt: free); a shape is appended with one definition.setSymbol and becomes the
	// selection; an image is refused (a part has no image import yet); leaving returns to the select tool.
	class CIRCUIT_SIMULATOR_API SymbolShapeTarget : public ShapeTarget
	{
	public:
		explicit SymbolShapeTarget(SymbolEditor& editor);

		bool editable() const override;
		QPointF snap(const QPointF& grid, Qt::KeyboardModifiers modifiers) const override;
		bool addShape(const SymbolShape& shape, const QString& imageFile) override;
		void leave() override;

	private:
		SymbolEditor& m_editor;
	};

	// Select tool of the canvas:
	// - a click selects the element under the mouse (Shift or Ctrl: adds or removes it); on nothing it clears the
	//   selection;
	// - a press on nothing (or a drag with Shift or Ctrl) starts a rubber band: the release selects what it takes
	//   (Shift or Ctrl: adds it). As on the sheet (T-170, SelectTool::paintArea): dragged left to right a window (what
	//   lies wholly inside), right to left a crossing (also what it touches); the vertical direction does not matter;
	// - a drag of an element moves the selection (shapes and text fields by kSnap, Alt free; with a pin by whole grid
	//   steps); a drag of a corner handle of the selection box scales its shapes and text fields about the opposite
	//   corner. The canvas shows the result while dragging (SymbolEditor::setPreview); the release commits it with one
	//   command; Esc cancels;
	// - a double click on a text or text field (or F2 with one selected) edits its text in place;
	// - Delete or Backspace deletes the selection; Ctrl+A selects everything; Esc clears the selection.
	class CIRCUIT_SIMULATOR_API SymbolSelectTool : public SheetTool
	{
	public:
		static constexpr double kHandlePixels = 7;		// side of a resize handle
		static constexpr double kDragPixels = 3;		// a press moving less is a click
		static constexpr double kHitPixels = 5;			// hit tolerance (at least kMinHit grid)
		static constexpr double kMinHit = 0.1;
		static constexpr double kMinScale = 0.05;		// a resize keeps at least this factor

		explicit SymbolSelectTool(SymbolEditor& editor);

		void deactivate(SheetView& view) override;
		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseMove(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		bool mouseDoubleClick(SheetView& view, QMouseEvent* event) override;
		bool keyPress(SheetView& view, QKeyEvent* event) override;
		bool shortcutOverride(SheetView& view, QKeyEvent* event) override;
		void paintOverlay(const SheetView& view, QPainter& painter) const override;
		const Definition* previewBlock() const override;
		QCursor cursor() const override;
		QString statusHint() const override;

		// The corner handle (0 top-left, 1 top-right, 2 bottom-right, 3 bottom-left) at a viewport point; -1 for none.
		int handleAt(const SheetView& view, const QPointF& viewport) const;
		// The box of the selected shapes and text fields as drawn (grid); nullopt when the selection cannot be resized.
		std::optional<QRectF> selectionBox() const;

	private:
		enum class State
		{
			Idle,
			Pressed,	// on an element, not moved yet
			Move,
			Resize,
			Band,
			Cancelled
		};
		// The move of the drag so far, snapped (see above).
		QPointF moveDelta(Qt::KeyboardModifiers modifiers) const;
		// The scale of the resize so far about `origin`.
		void resizeScale(Qt::KeyboardModifiers modifiers, QPointF& origin, double& sx, double& sy) const;
		void editTextAt(SheetView& view, const SymbolItem& item);
		void cancel(SheetView& view);

		SymbolEditor& m_editor;
		State m_state = State::Idle;
		QPointF m_pressViewport;
		QPointF m_pressGrid;
		QPointF m_mouseGrid;
		Qt::KeyboardModifiers m_modifiers;
		std::optional<SymbolItem> m_pressItem;
		int m_handle = -1;
		QRectF m_resizeBox;		// the selection box when a resize started
	};

	// Text field tool: a click opens the in-place editor (completion: {tag} and the part's parameters); Enter adds a text
	// field with that template, left-anchored at the point (key from the template, SymbolEditor::addTextField). Esc or
	// a right click returns to the select tool.
	class CIRCUIT_SIMULATOR_API SymbolTextFieldTool : public SheetTool
	{
	public:
		explicit SymbolTextFieldTool(SymbolEditor& editor);

		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		bool keyPress(SheetView& view, QKeyEvent* event) override;
		bool shortcutOverride(SheetView& view, QKeyEvent* event) override;
		QCursor cursor() const override;
		QString statusHint() const override;

	private:
		SymbolEditor& m_editor;
	};

	// Pin tool: a click puts a pin at the nearest whole grid point. Where the behaviour's pin rule needs several more
	// pins (SymbolEditor::pinsPerGesture, a contact's pair), the clicks are collected (drawn as rings) and the last
	// one adds them with one part.setPins. Esc drops collected points, else returns to the select tool (so does a right
	// click).
	class CIRCUIT_SIMULATOR_API SymbolPinTool : public SheetTool
	{
	public:
		static constexpr double kRingPixels = 5;

		explicit SymbolPinTool(SymbolEditor& editor);

		void deactivate(SheetView& view) override;
		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseMove(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		bool keyPress(SheetView& view, QKeyEvent* event) override;
		bool shortcutOverride(SheetView& view, QKeyEvent* event) override;
		void paintOverlay(const SheetView& view, QPainter& painter) const override;
		QCursor cursor() const override;
		QString statusHint() const override;

		// Test hook: the points collected for the next gesture.
		const std::vector<QPoint>& pending() const { return m_points; }

	private:
		SymbolEditor& m_editor;
		std::vector<QPoint> m_points;
		std::optional<QPoint> m_mouse;
	};

	// True for a key the window's sheet commands take (printable keys such as part shortcuts, R and M, Delete,
	// Backspace, Esc, Enter, F2, Space, Ctrl+X/C/V/D/A): the symbol editor's canvas claims it so it stays there. Undo,
	// redo, save and the other Ctrl shortcuts stay with the window.
	CIRCUIT_SIMULATOR_API bool isSheetCommandKey(const QKeyEvent* event);
}
