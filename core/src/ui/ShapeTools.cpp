// @file ShapeTools.cpp
// @brief ShapeTool (line, polyline, rectangle, circle, arc, text, image), the sheet as its target (edit.addGraphic) and
// the renderer-drawn preview shared with the label tool.
#include "ui/ShapeTools.h"
#include "file/ProjectFile.h"
#include "model/SheetFormat.h"
#include "render/HitTest.h"
#include "render/SheetRenderer.h"
#include "render/Theme.h"
#include "ui/SheetView.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <QKeyEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kGhostOpacity = 0.6;
		constexpr double kRingPenPixels = 1.5;
		constexpr double kSame = 1e-9;	// grid units: two snapped points are the same

		bool samePoint(const QPointF& a, const QPointF& b)
		{
			return QLineF(a, b).length() < kSame;
		}

		// Degrees clockwise on the sheet (y down) from the positive x axis, as SymbolShape angles.
		double angleOf(const QPointF& centre, const QPointF& point)
		{
			return std::atan2(point.y() - centre.y(), point.x() - centre.x()) * 180.0 / std::acos(-1.0);
		}
	}

	// ---- SheetShapeTarget ----

	SheetShapeTarget::SheetShapeTarget(ActionHub& hub)
		: m_hub(hub)
	{}

	bool SheetShapeTarget::editable() const
	{
		const CommandContext& context = m_hub.session().context();
		return !context.simulating() && !context.project.root.isNull();
	}

	QPointF SheetShapeTarget::snap(const QPointF& grid, Qt::KeyboardModifiers modifiers) const
	{
		CS_UNUSED(modifiers);
		const QPoint point(int(std::lround(grid.x())), int(std::lround(grid.y())));
		// Page mode (T-136): shapes are drawn inside the frame's drawing area.
		const CommandContext& context = m_hub.session().context();
		if (const std::optional<QRectF> area = drawingArea(context.project, context.block, context.sheet))
			return QPointF(clampToArea(*area, point));
		return QPointF(point);
	}

	bool SheetShapeTarget::addShape(const SymbolShape& shape, const QString& imageFile)
	{
		QVariantMap args{ { QStringLiteral("shape"), writeShapeJson(shape).toVariantMap() } };
		if (!imageFile.isEmpty())
			args.insert(QStringLiteral("image"), imageFile);
		const CommandResult result = m_hub.run(QStringLiteral("edit.addGraphic"), args);
		if (result.ok)
			m_hub.session().setSelection({ Id(result.data.toULongLong()) });
		return result.ok;
	}

	void SheetShapeTarget::leave()
	{
		m_hub.run(QStringLiteral("tool.select"));
	}

	// ---- ToolGhost ----

	void ToolGhost::clear()
	{
		m_project = Project();
		m_empty = true;
	}

	Definition& ToolGhost::reset()
	{
		m_project = Project();
		Definition block(Definition::Kind::Block);
		m_sheet = block.addSheet(QStringLiteral("ghost"));
		m_block = block.id();
		m_project.root = m_block;
		m_project.addDefinition(block);
		m_empty = false;
		return *m_project.definition(m_block);
	}

	void ToolGhost::setLabel(const Label& label)
	{
		reset().addLabel(m_sheet, label);
	}

	void ToolGhost::setShape(const SymbolShape& shape, const std::optional<Resource>& image)
	{
		Definition& block = reset();
		Graphic graphic;
		graphic.shape = shape;
		if (image && shape.type == SymbolShape::Type::Image)
		{
			Resource resource = *image;
			resource.id = QStringLiteral("ghost");
			graphic.shape.resource = resource.id;
			block.resources.push_back(resource);
		}
		block.addGraphic(m_sheet, graphic);
	}

	void ToolGhost::paint(const SheetView& view, QPainter& painter) const
	{
		const Definition* block = m_empty ? nullptr : m_project.definition(m_block);
		if (!block)
			return;
		// As the place tool's ghost: the selection colour, nothing behind it.
		Theme theme = Theme::get(view.theme());
		theme.bg = Qt::transparent;
		theme.showGrid = false;
		theme.ink = theme.sel;
		theme.label = theme.sel;
		painter.save();
		painter.setOpacity(kGhostOpacity);
		SheetRenderer renderer(m_project, *block, m_sheet, theme);
		renderer.setGridVisible(false);
		renderer.setTextsVisible(view.zoom() >= SheetView::kTextMinZoom);
		renderer.paint(painter, contentBounds(m_project, *block, m_sheet).adjusted(-1, -1, 1, 1));
		painter.restore();
	}

	// ---- ShapeTool ----

	ShapeTool::ShapeTool(ShapeTarget& target, SymbolShape::Type type)
		: m_target(target)
		, m_type(type)
	{}

	bool ShapeTool::setImageFile(const QString& path)
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxResourceBytes)
			return false;
		Resource image;
		image.data = file.readAll();
		QBuffer buffer(&image.data);
		QImageReader reader(&buffer);
		const QByteArray format = reader.format();
		const QSize pixels = reader.size();
		if (format.isEmpty() || !pixels.isValid() || pixels.isEmpty())
			return false;
		image.type = QStringLiteral("image/") + QString::fromLatin1(format);
		m_imageFile = path;
		m_image = std::move(image);
		m_imagePixels = pixels;
		return true;
	}

	std::size_t ShapeTool::pointsNeeded() const
	{
		switch (m_type)
		{
		case SymbolShape::Type::Polyline:
			return 0;
		case SymbolShape::Type::Arc:
			return 3;
		case SymbolShape::Type::Text:
			return 1;
		default:
			return 2;
		}
	}

	std::optional<SymbolShape> ShapeTool::shapeOf(const std::vector<QPointF>& points, bool closed) const
	{
		SymbolShape shape;
		shape.type = m_type;
		const std::size_t count = points.size();
		switch (m_type)
		{
		case SymbolShape::Type::Line:
			if (count < 2 || samePoint(points[0], points[1]))
				return std::nullopt;
			shape.points = { points[0], points[1] };
			break;
		case SymbolShape::Type::Polyline:
			if (count < 2)
				return std::nullopt;
			shape.points = points;
			shape.closed = closed && count >= 3;
			break;
		case SymbolShape::Type::Rect:
		case SymbolShape::Type::Image:
			if (count < 2 || std::abs(points[0].x() - points[1].x()) < kSame || std::abs(points[0].y() - points[1].y()) < kSame)
				return std::nullopt;
			shape.points = { points[0], points[1] };
			if (m_type == SymbolShape::Type::Image)
			{
				shape.stroke.clear();	// an image takes no style
				shape.resource = m_image ? m_image->id : QString();
			}
			break;
		case SymbolShape::Type::Circle:
		case SymbolShape::Type::Arc:
		{
			if (count < 2)
				return std::nullopt;
			shape.position = points[0];
			shape.radius = QLineF(points[0], points[1]).length();
			if (shape.radius < kSame)
				return std::nullopt;
			if (m_type == SymbolShape::Type::Circle)
				break;
			shape.startAngle = angleOf(points[0], points[1]);
			if (count < 3)
			{
				shape.sweepAngle = 360;	// the preview before the end: the whole circle
				break;
			}
			if (samePoint(points[0], points[2]))
				return std::nullopt;
			shape.sweepAngle = std::fmod(angleOf(points[0], points[2]) - shape.startAngle + 720.0, 360.0);
			if (shape.sweepAngle < kSame)
				return std::nullopt;
			break;
		}
		case SymbolShape::Type::Text:
			if (count < 1)
				return std::nullopt;
			shape.position = points[0];
			shape.anchor = TextAnchor::Left;
			break;
		default:
			return std::nullopt;
		}
		return shape;
	}

	void ShapeTool::activate(SheetView& view)
	{
		m_points.clear();
		m_pressed = false;
		m_mouse.reset();
		m_ghost.clear();
		view.setFocus(Qt::OtherFocusReason);	// Esc reaches the view, not the ribbon
	}

	void ShapeTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		m_points.clear();
		m_pressed = false;
		m_ghost.clear();
	}

	QPointF ShapeTool::snapped(const SheetView& view, const QMouseEvent* event) const
	{
		return m_target.snap(view.toGrid(event->position()), event->modifiers());
	}

	void ShapeTool::updateGhost()
	{
		std::vector<QPointF> points = m_points;
		if (m_mouse && (points.empty() || !samePoint(points.back(), *m_mouse)))
			points.push_back(*m_mouse);
		std::optional<SymbolShape> shape = m_points.empty() ? std::nullopt : shapeOf(points);
		if (shape)
			m_ghost.setShape(*shape, m_image);
		else
			m_ghost.clear();
	}

	void ShapeTool::finish(SheetView& view, bool closed)
	{
		std::optional<SymbolShape> shape = shapeOf(m_points, closed);
		m_points.clear();
		m_ghost.clear();
		if (shape)
		{
			if (m_type == SymbolShape::Type::Image)
				shape->resource.clear();	// the target embeds the file; the shape shows it
			m_target.addShape(*shape, m_type == SymbolShape::Type::Image ? m_imageFile : QString());
		}
		view.toolStateChanged();
		view.update();
	}

	void ShapeTool::cancel(SheetView& view)
	{
		m_points.clear();
		m_pressed = false;
		m_ghost.clear();
		view.toolStateChanged();
		view.update();
	}

	bool ShapeTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (!m_target.editable())
			return false;
		if (event->button() == Qt::RightButton)
		{
			event->accept();	// finishes or leaves on release, so the release does not reach the next tool
			return true;
		}
		if (event->button() != Qt::LeftButton)
			return false;
		event->accept();
		const QPointF point = snapped(view, event);
		m_mouse = point;
		m_pressed = true;
		if (m_type == SymbolShape::Type::Text)
		{
			m_pressed = false;
			view.editText(point, QString(), {}, [this, &view, point](const QString& text) {
				if (text.trimmed().isEmpty())
					return;
				std::optional<SymbolShape> shape = shapeOf({ point });
				shape->text = text;
				m_target.addShape(*shape, QString());
				view.update();
			});
			return true;
		}
		if (m_type == SymbolShape::Type::Image && m_imageFile.isEmpty())
			return true;
		if (m_points.empty())
			m_points.push_back(point);
		else if (m_type == SymbolShape::Type::Polyline)
		{
			if (m_points.size() >= 3 && samePoint(point, m_points.front()))
			{
				finish(view, true);
				m_pressed = false;	// the release starts nothing
				return true;
			}
			if (!samePoint(point, m_points.back()))
				m_points.push_back(point);
		}
		else if (!samePoint(point, m_points.back()))
		{
			m_points.push_back(point);
			if (m_points.size() == pointsNeeded())
			{
				finish(view);
				m_pressed = false;
				return true;
			}
		}
		updateGhost();
		view.toolStateChanged();
		view.update();
		return true;
	}

	bool ShapeTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (!m_target.editable())
			return false;
		const QPointF point = snapped(view, event);
		if (!m_mouse || !samePoint(point, *m_mouse))
		{
			m_mouse = point;
			updateGhost();
			view.update();
		}
		event->accept();
		return true;
	}

	bool ShapeTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		if (!m_target.editable())
			return false;
		event->accept();
		if (event->button() == Qt::RightButton)
		{
			if (m_type == SymbolShape::Type::Polyline && m_points.size() >= 2)
				finish(view);
			else if (!m_points.empty())
				cancel(view);
			else
				m_target.leave();	// replaces this tool; nothing may follow
			return true;
		}
		if (event->button() != Qt::LeftButton)
			return false;
		const bool pressed = m_pressed;
		m_pressed = false;
		if (!pressed || m_points.size() != 1)
			return true;
		// The release of the first press: a drag gives the second point, a click on an image places it.
		const QPointF point = snapped(view, event);
		if (!samePoint(point, m_points.front()))
		{
			if (m_type == SymbolShape::Type::Polyline)
				return true;	// corners are clicked
			m_points.push_back(point);
			if (m_points.size() == pointsNeeded())
				finish(view);
			else
			{
				updateGhost();
				view.toolStateChanged();
				view.update();
			}
		}
		else if (m_type == SymbolShape::Type::Image)
		{
			const QPointF size(kImageWidth, kImageWidth * m_imagePixels.height() / m_imagePixels.width());
			m_points.push_back(point + size);
			finish(view);
		}
		return true;
	}

	bool ShapeTool::mouseDoubleClick(SheetView& view, QMouseEvent* event)
	{
		if (!m_target.editable() || m_type != SymbolShape::Type::Polyline || event->button() != Qt::LeftButton || m_points.size() < 2)
			return false;	// a plain press
		event->accept();
		m_pressed = false;
		finish(view);
		return true;
	}

	bool ShapeTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		return m_target.editable() && event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier;
	}

	bool ShapeTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (!shortcutOverride(view, event))
			return false;
		event->accept();
		if (!m_points.empty())
			cancel(view);
		else
			m_target.leave();
		return true;
	}

	void ShapeTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		if (!m_target.editable() || !m_mouse)
			return;
		m_ghost.paint(view, painter);
		const double pixel = 1 / view.pixelsPerGrid();
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setBrush(Qt::NoBrush);
		painter.setPen(QPen(Theme::get(view.theme()).sel, kRingPenPixels * pixel));
		painter.drawEllipse(*m_mouse, kRingPixels * pixel, kRingPixels * pixel);
		painter.restore();
	}

	QCursor ShapeTool::cursor() const
	{
		return QCursor(m_type == SymbolShape::Type::Text ? Qt::IBeamCursor : Qt::CrossCursor);
	}

	QString ShapeTool::statusHint() const
	{
		const bool drawing = !m_points.empty();
		switch (m_type)
		{
		case SymbolShape::Type::Line:
			return drawing ? QCoreApplication::translate("CircuitSimulator::ShapeTool", "Line: click or release at the end; Esc cancels") : QCoreApplication::translate("CircuitSimulator::ShapeTool", "Line: drag, or click the start and the end; Esc or right-click returns to Select");
		case SymbolShape::Type::Polyline:
			return drawing ? QCoreApplication::translate("CircuitSimulator::ShapeTool", "Polyline: click the next corner; double-click or right-click finishes, a click on the first point closes it; Esc cancels")
						   : QCoreApplication::translate("CircuitSimulator::ShapeTool", "Polyline: click the first corner; Esc or right-click returns to Select");
		case SymbolShape::Type::Rect:
			return drawing ? QCoreApplication::translate("CircuitSimulator::ShapeTool", "Rectangle: click or release at the opposite corner; Esc cancels")
						   : QCoreApplication::translate("CircuitSimulator::ShapeTool", "Rectangle: drag, or click two opposite corners; Esc or right-click returns to Select");
		case SymbolShape::Type::Circle:
			return drawing ? QCoreApplication::translate("CircuitSimulator::ShapeTool", "Circle: click or release on the circle; Esc cancels") : QCoreApplication::translate("CircuitSimulator::ShapeTool", "Circle: drag from the centre, or click the centre and a point on the circle; Esc or right-click returns to Select");
		case SymbolShape::Type::Arc:
			return m_points.size() >= 2 ? QCoreApplication::translate("CircuitSimulator::ShapeTool", "Arc: click where it ends (clockwise from the start); Esc cancels")
				: drawing				? QCoreApplication::translate("CircuitSimulator::ShapeTool", "Arc: click or release where it starts; Esc cancels")
										: QCoreApplication::translate("CircuitSimulator::ShapeTool", "Arc: click the centre, then the start, then the end; Esc or right-click returns to Select");
		case SymbolShape::Type::Text:
			return QCoreApplication::translate("CircuitSimulator::ShapeTool", "Text: click to type a text, Enter adds it; Esc or right-click returns to Select");
		case SymbolShape::Type::Image:
			return drawing ? QCoreApplication::translate("CircuitSimulator::ShapeTool", "Image: release or click at the opposite corner; Esc cancels")
						   : QCoreApplication::translate("CircuitSimulator::ShapeTool", "Image: drag a box, or click to place it %1 grid wide; Esc or right-click returns to Select").arg(kImageWidth);
		default:
			return SheetTool::statusHint();
		}
	}
}
