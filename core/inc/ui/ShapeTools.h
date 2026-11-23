// @file ShapeTools.h
// @brief The drawing tools for free graphics (05-editor-architecture section 4, B7, D-045 Q7; T-113): line, polyline,
// rectangle, circle, arc, text and image. One tool family for sheet drawing and the symbol editor (T-118): a tool
// collects the points and hands the finished shape to a ShapeTarget, which snaps and stores it.
#pragma once

#include "model/Project.h"
#include "ui/ActionHub.h"
#include "ui/SheetTool.h"
#include <QPointF>
#include <QSize>
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	// Where a shape tool's drawing goes: the sheet (SheetShapeTarget) or a symbol (the symbol editor, T-118). Points are
	// in the target's grid units.
	class CIRCUIT_SIMULATOR_API ShapeTarget
	{
	public:
		virtual ~ShapeTarget() = default;

		// The tools take input now (something editable is shown).
		virtual bool editable() const = 0;
		// The point a drawn point at `grid` snaps to with `modifiers` held.
		virtual QPointF snap(const QPointF& grid, Qt::KeyboardModifiers modifiers) const = 0;
		// Adds `shape` as one undo step; `imageFile` is the file an image shape shows (empty for other shapes). False when
		// it was refused; the target reports why.
		virtual bool addShape(const SymbolShape& shape, const QString& imageFile) = 0;
		// The tool is left (right click or Esc with nothing drawn).
		virtual void leave() = 0;
	};

	// The shown sheet as a ShapeTarget: editable in edit mode with a project open; points snap to whole grid points (Q7);
	// a shape is added with edit.addGraphic {shape, image?} through the action hub (refusals reach
	// ActionHub::commandFailed) and becomes the selection; leaving runs tool.select.
	class CIRCUIT_SIMULATOR_API SheetShapeTarget : public ShapeTarget
	{
	public:
		explicit SheetShapeTarget(ActionHub& hub);

		bool editable() const override;
		QPointF snap(const QPointF& grid, Qt::KeyboardModifiers modifiers) const override;
		bool addShape(const SymbolShape& shape, const QString& imageFile) override;
		void leave() override;

	private:
		ActionHub& m_hub;
	};

	// The preview of a label or graphic being placed: one element on a scratch sheet, drawn with the sheet renderer in
	// the selection colour at reduced opacity, so it looks like the result (LabelTool, ShapeTool).
	class CIRCUIT_SIMULATOR_API ToolGhost
	{
	public:
		void clear();
		void setLabel(const Label& label);
		// `image`: the resource an image shape shows (its id is set to the shape's).
		void setShape(const SymbolShape& shape, const std::optional<Resource>& image = std::nullopt);
		bool empty() const { return m_empty; }
		void paint(const SheetView& view, QPainter& painter) const;

	private:
		Definition& reset();

		Project m_project;
		QUuid m_block;
		Id m_sheet = 0;
		bool m_empty = true;
	};

	// One drawing tool for one shape type (Line, Polyline, Rect, Circle, Arc, Text or Image), edit mode only. Points snap
	// through the target. The preview (ToolGhost) is the shape from the points so far to the mouse, with a ring at the
	// snapped mouse point.
	// - Line, rectangle, circle (centre, then a point on the circle): drag from the first point to the second, or click
	//   both.
	// - Arc: the centre, then the start (radius and start angle), then the end (the arc runs clockwise from the start to
	//   the end's angle); the first two may be a drag.
	// - Polyline: a click per corner; a double click or a right click finishes it (2 points at least), a click on its
	//   first point closes it.
	// - Text: a click opens the in-place editor (SheetView::editText); Enter adds the text, left-anchored at the point.
	// - Image (setImageFile first): drag the box the image is fitted into, or click to place it kImageWidth wide with
	//   its aspect ratio, the top-left corner at the click.
	// Each finished shape is one ShapeTarget::addShape (one undo step); the tool stays for the next one. Esc drops the
	// shape being drawn; Esc or a right click with nothing drawn leaves the tool (ShapeTarget::leave).
	class CIRCUIT_SIMULATOR_API ShapeTool : public SheetTool
	{
	public:
		static constexpr double kImageWidth = 10;		// grid units of an image placed with a click
		static constexpr double kRingPixels = 4;		// radius of the ring at the snapped mouse point

		ShapeTool(ShapeTarget& target, SymbolShape::Type type);

		SymbolShape::Type type() const { return m_type; }
		// Image tool: the file the next images show. False (nothing changes) when it cannot be read as an image.
		bool setImageFile(const QString& path);
		const QString& imageFile() const { return m_imageFile; }

		// The shape from `points` (snapped) for this tool's type; nullopt while they are too few or give no shape (two
		// equal corners, a zero radius). `closed` closes a polyline.
		std::optional<SymbolShape> shapeOf(const std::vector<QPointF>& points, bool closed = false) const;
		// Test hook: the points of the shape being drawn.
		const std::vector<QPointF>& points() const { return m_points; }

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

	private:
		// The number of points that finish the shape; 0 = until finished (polyline).
		std::size_t pointsNeeded() const;
		// Adds the shape of the points (with `closed`), then starts over.
		void finish(SheetView& view, bool closed = false);
		void cancel(SheetView& view);
		void updateGhost();
		QPointF snapped(const SheetView& view, const QMouseEvent* event) const;

		ShapeTarget& m_target;
		SymbolShape::Type m_type;
		std::vector<QPointF> m_points;
		std::optional<QPointF> m_mouse;	// snapped; none until the mouse moved over the view
		bool m_pressed = false;			// the left button is down since a press of this tool
		QString m_imageFile;
		std::optional<Resource> m_image;	// the file's content, for the preview
		QSize m_imagePixels;
		ToolGhost m_ghost;
	};
}
