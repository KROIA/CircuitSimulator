// @file WireTool.cpp
// @brief WireTool: click-by-click orthogonal wires (one edit.addWire per click), finished on a pin or wire, L preview,
// finish and return to the select tool.
#include "ui/WireTool.h"
#include "render/HitTest.h"
#include "render/Theme.h"
#include "ui/SheetView.h"
#include <QCoreApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kPreviewPenPixels = 1.5;	// as the web app's preview
		constexpr double kRingPixels = 5;			// radius of the ring at the snapped mouse point
	}

	WireTool::WireTool(ActionHub& hub)
		: m_hub(hub)
	{}

	bool WireTool::active() const
	{
		return !m_hub.session().context().simulating();
	}

	QPoint WireTool::snap(const SheetView& view, const QPointF& viewport)
	{
		const QPointF grid = view.toGrid(viewport);
		const Definition* block = view.project() ? view.project()->definition(view.block()) : nullptr;
		if (block)
		{
			const double radius = std::max(0.5, kPinSnapPixels / view.pixelsPerGrid());
			if (const std::optional<PinHit> pin = nearestPin(*view.project(), *block, view.sheet(), grid, radius))
				return pin->position;
		}
		return QPoint(int(std::lround(grid.x())), int(std::lround(grid.y())));
	}

	bool WireTool::connectsAt(const SheetView& view, const QPoint& grid)
	{
		const Definition* block = view.project() ? view.project()->definition(view.block()) : nullptr;
		if (!block)
			return false;
		constexpr double kOnPoint = 0.01;	// grid points: on it or not
		return nearestPin(*view.project(), *block, view.sheet(), grid, kOnPoint).has_value()
			|| nearestWirePoint(*block, view.sheet(), grid, kOnPoint).has_value();
	}

	QList<QPoint> WireTool::lShape(const QPoint& from, const QPoint& to)
	{
		const QPoint corner(to.x(), from.y());
		QList<QPoint> points{ from };
		if (corner != from && corner != to)
			points.append(corner);
		points.append(to);
		return points;
	}

	void WireTool::activate(SheetView& view)
	{
		m_start.reset();
		m_mouse.reset();
		view.setFocus(Qt::OtherFocusReason);	// Esc and the tool keys reach the view, not the ribbon
	}

	void WireTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		m_start.reset();
	}

	void WireTool::finish(SheetView& view)
	{
		m_start.reset();
		view.toolStateChanged();
		view.update();
	}

	bool WireTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (!active())
			return false;
		if (event->button() == Qt::RightButton)
		{
			event->accept();	// finishes or leaves on release, so the release does not reach the next tool
			return true;
		}
		if (event->button() != Qt::LeftButton)
			return false;
		event->accept();

		const QPoint point = snap(view, event->position());
		m_mouse = point;
		if (!m_start)
			m_start = point;
		else if (*m_start == point)
			m_start.reset();
		else
		{
			const bool connects = connectsAt(view, point);	// before the new piece lies there too
			QVariantList points;
			for (const QPoint& p : lShape(*m_start, point))
				points.append(p);
			if (m_hub.run(QStringLiteral("edit.addWire"), { { "points", points } }).ok)
			{
				if (connects)
					m_start.reset();	// complete: the next click starts a new wire
				else
					m_start = point;
			}
		}
		view.toolStateChanged();
		view.update();
		return true;
	}

	bool WireTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (!active())
			return false;
		const QPoint point = snap(view, event->position());
		if (point != m_mouse)
		{
			m_mouse = point;
			view.update();
		}
		event->accept();
		return true;
	}

	bool WireTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		if (!active())
			return false;
		if (event->button() != Qt::RightButton)
		{
			event->accept();
			return event->button() == Qt::LeftButton;
		}
		event->accept();
		if (m_start)
			finish(view);
		else
			m_hub.run(QStringLiteral("tool.select"));	// replaces this tool; nothing may follow
		return true;
	}

	bool WireTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		return active() && event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier;
	}

	bool WireTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (!shortcutOverride(view, event))
			return false;
		event->accept();
		if (m_start)
			finish(view);
		else
			m_hub.run(QStringLiteral("tool.select"));
		return true;
	}

	void WireTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		if (!active() || !m_mouse)
			return;
		const Theme& theme = Theme::get(view.theme());
		const double pixel = 1 / view.pixelsPerGrid();
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setBrush(Qt::NoBrush);
		QPen pen(theme.sel, kPreviewPenPixels * pixel);
		if (m_start)
		{
			pen.setStyle(Qt::DashLine);
			painter.setPen(pen);
			QPolygonF line;
			for (const QPoint& p : lShape(*m_start, *m_mouse))
				line << QPointF(p);
			painter.drawPolyline(line);
			pen.setStyle(Qt::SolidLine);
		}
		painter.setPen(pen);
		painter.drawEllipse(QPointF(*m_mouse), kRingPixels * pixel, kRingPixels * pixel);
		painter.restore();
	}

	QCursor WireTool::cursor() const
	{
		return QCursor(Qt::CrossCursor);
	}

	QString WireTool::statusHint() const
	{
		if (m_start)
			return QCoreApplication::translate("CircuitSimulator::WireTool", "Wire from %1, %2: click a pin or wire to end it there, elsewhere to place a corner; click the same point, right-click or Esc to finish")
				.arg(m_start->x())
				.arg(m_start->y());
		return QCoreApplication::translate("CircuitSimulator::WireTool", "Wire: click to start; right-click or Esc returns to Select");
	}
}
