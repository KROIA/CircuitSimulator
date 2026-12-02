// @file WireTool.cpp
// @brief WireTool: click-by-click orthogonal wire chains kept in the tool and committed as one edit.addWire (T-129),
// snapping to pins, labels and wires, the connect ring, the posture and its `/` switch, finish and discard.
#include "ui/WireTool.h"
#include "edit/Operations.h"
#include "model/SheetFormat.h"
#include "model/BusNets.h"
#include "render/HitTest.h"
#include "render/Theme.h"
#include "render/WireStyles.h"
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
		constexpr double kConnectPenPixels = 2.5;	// the connect ring's pen
		constexpr double kConnectDotPixels = 2.5;	// radius of the dot inside the connect ring
		constexpr double kGridPixels = 20;			// a wire style's width is in pixels at 100 % (T-233)
		constexpr double kElbowOpacity = 0.55;		// a typed preview's elbow to the mouse (T-233)

		const Definition* shownBlock(const SheetView& view)
		{
			return view.project() ? view.project()->definition(view.block()) : nullptr;
		}

		// The point of a label of a known kind (it connects) within `radius` of `grid`, the nearest.
		std::optional<QPoint> nearestLabelPoint(const Definition& block, Id sheet, const QPointF& grid, double radius)
		{
			const Sheet* s = block.sheet(sheet);
			if (!s)
				return std::nullopt;
			std::optional<QPoint> best;
			double bestDistance = 0;
			for (const Label& label : s->labels())
			{
				if (label.kind == Label::Kind::Unknown)
					continue;
				const QPointF d = QPointF(label.position) - grid;
				const double distance = std::hypot(d.x(), d.y());
				if (distance <= radius && (!best || distance < bestDistance))
				{
					best = label.position;
					bestDistance = distance;
				}
			}
			return best;
		}

		// `p` lies on the straight run a-b (ends included).
		bool onRun(const QPoint& p, const QPoint& a, const QPoint& b)
		{
			if (a.x() == b.x())
				return p.x() == a.x() && p.y() >= std::min(a.y(), b.y()) && p.y() <= std::max(a.y(), b.y());
			if (a.y() == b.y())
				return p.y() == a.y() && p.x() >= std::min(a.x(), b.x()) && p.x() <= std::max(a.x(), b.x());
			return p == a || p == b;
		}
	}

	WireTool::WireTool(ActionHub& hub)
		: m_hub(hub)
	{}

	WireTool::~WireTool() = default;

	QString WireTool::logicTypeAt(const SheetView& view, const QPoint& grid)
	{
		const Definition* block = shownBlock(view);
		if (!block)
			return QString();
		constexpr double kOnPoint = 0.01;
		const std::shared_ptr<const BusNets> nets = busNets(*view.project(), *block);
		if (const std::optional<PinHit> pin = nearestPin(*view.project(), *block, view.sheet(), grid, kOnPoint))
		{
			const auto found = nets->logicPins.find(pin->pin);
			return found != nets->logicPins.end() ? found->second : QString();
		}
		if (const Sheet* sheet = block->sheet(view.sheet()))
			for (const Label& label : sheet->labels())
				if (label.kind != Label::Kind::Unknown && label.position == grid)
				{
					const auto found = nets->logicLabels.find(label.id());
					return found != nets->logicLabels.end() ? found->second : QString();
				}
		if (const std::optional<WirePointHit> wire = nearestWirePoint(*block, view.sheet(), grid, kOnPoint))
		{
			const auto found = nets->logicWires.find(wire->wire);
			return found != nets->logicWires.end() ? found->second : QString();
		}
		return QString();
	}

	bool WireTool::wouldMismatch(const SheetView& view, const QPoint& point)
	{
		const Definition* block = shownBlock(view);
		if (!block || m_chain.isEmpty())
			return false;
		if (!m_scratch || m_scratchStamp != block->stamp())
		{
			m_scratchEdit.reset();	// rolls back on the old copy before it goes
			m_scratch = std::make_unique<Project>(*view.project());
			m_scratchEdit = std::make_unique<Transaction>(*m_scratch, QStringLiteral("preview"));
			m_scratchStamp = block->stamp();
		}
		Wire wire;
		for (const QPoint& p : m_chain)
			wire.points.push_back(p);
		const QList<QPoint> elbow = lShape(m_chain.back(), point, m_posture == Posture::Vertical);
		for (qsizetype i = 1; i < elbow.size(); ++i)
			wire.points.push_back(elbow[i]);
		m_scratchEdit->rollBack();
		const bool mismatch = addWire(*m_scratchEdit, view.block(), view.sheet(), wire) != 0 && m_scratchEdit->logicTypeMismatch().has_value();
		m_scratchEdit->rollBack();
		return mismatch;
	}

	bool WireTool::active() const
	{
		return !m_hub.session().context().simulating();
	}

	std::optional<QPoint> WireTool::start() const
	{
		if (m_chain.isEmpty())
			return std::nullopt;
		return m_chain.back();
	}

	QPoint WireTool::snap(const SheetView& view, const QPointF& viewport, bool connections)
	{
		const QPointF grid = view.toGrid(viewport);
		if (const Definition* block = shownBlock(view))
		{
			const double radius = std::max(0.5, kPinSnapPixels / view.pixelsPerGrid());
			if (const std::optional<PinHit> pin = nearestPin(*view.project(), *block, view.sheet(), grid, radius))
				return pin->position;
			if (connections)
			{
				if (const std::optional<QPoint> label = nearestLabelPoint(*block, view.sheet(), grid, radius))
					return *label;
				if (const std::optional<WirePointHit> wire = nearestWirePoint(*block, view.sheet(), grid, radius))
					return wire->position;
			}
		}
		const QPoint free(int(std::lround(grid.x())), int(std::lround(grid.y())));
		// Page mode (T-136): a free point stays inside the frame's drawing area.
		if (view.project())
			if (const std::optional<QRectF> area = drawingArea(*view.project(), view.block(), view.sheet()))
				return clampToArea(*area, free);
		return free;
	}

	bool WireTool::connectsAt(const SheetView& view, const QPoint& grid)
	{
		const Definition* block = shownBlock(view);
		if (!block)
			return false;
		constexpr double kOnPoint = 0.01;	// grid points: on it or not
		return nearestPin(*view.project(), *block, view.sheet(), grid, kOnPoint).has_value()
			|| nearestLabelPoint(*block, view.sheet(), grid, kOnPoint).has_value()
			|| nearestWirePoint(*block, view.sheet(), grid, kOnPoint).has_value();
	}

	QList<QPoint> WireTool::lShape(const QPoint& from, const QPoint& to, bool verticalFirst)
	{
		const QPoint corner = verticalFirst ? QPoint(from.x(), to.y()) : QPoint(to.x(), from.y());
		QList<QPoint> points{ from };
		if (corner != from && corner != to)
			points.append(corner);
		points.append(to);
		return points;
	}

	bool WireTool::onChain(const QPoint& point) const
	{
		if (m_chain.size() == 1)
			return m_chain.front() == point;
		for (qsizetype i = 1; i < m_chain.size(); ++i)
			if (onRun(point, m_chain[i - 1], m_chain[i]))
				return true;
		return false;
	}

	void WireTool::activate(SheetView& view)
	{
		m_chain.clear();
		m_posture = Posture::Undecided;
		m_mouse.reset();
		m_connects = false;
		view.setFocus(Qt::OtherFocusReason);	// Esc and the tool keys reach the view, not the ribbon
	}

	void WireTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		m_chain.clear();	// an unfinished chain is dropped with the tool
		m_startType.clear();
		m_refused = false;
		m_tried.reset();
		m_scratchEdit.reset();
		m_scratch.reset();
	}

	void WireTool::setMouse(const SheetView& view, const QPoint& point)
	{
		m_mouse = point;
		m_connects = connectsAt(view, point) || (!m_chain.isEmpty() && point != m_chain.back() && onChain(point));
		if (!m_connects || m_chain.isEmpty() || point == m_chain.back())
		{
			m_refused = false;
			m_tried.reset();
			return;
		}
		const auto tried = std::make_tuple(point, m_chain.size(), m_posture == Posture::Vertical);
		if (m_tried && *m_tried == tried)
			return;
		m_tried = tried;
		m_refused = wouldMismatch(view, point);
	}

	bool WireTool::commit(SheetView& view)
	{
		if (m_chain.size() >= 2)
		{
			QVariantList points;
			for (const QPoint& p : m_chain)
				points.append(p);
			if (!m_hub.run(QStringLiteral("edit.addWire"), { { "points", points } }).ok)
				return false;	// refused: the chain stays, Esc discards it
		}
		m_chain.clear();
		m_startType.clear();
		m_posture = Posture::Undecided;
		if (m_mouse)
			setMouse(view, *m_mouse);	// the new wire may lie under the mouse now
		view.toolStateChanged();
		view.update();
		return true;
	}

	void WireTool::discard(SheetView& view)
	{
		m_chain.clear();
		m_startType.clear();
		m_posture = Posture::Undecided;
		if (m_mouse)
			setMouse(view, *m_mouse);
		view.toolStateChanged();
		view.update();
	}

	bool WireTool::click(SheetView& view, const QPoint& point)
	{
		if (m_chain.isEmpty())
		{
			m_chain.append(point);
			m_startType = logicTypeAt(view, point);
			m_posture = Posture::Undecided;
			setMouse(view, point);
			view.toolStateChanged();
			view.update();
			return false;
		}
		const QPoint last = m_chain.back();
		if (point == last)
			return commit(view);	// a click on the last point finishes there
		// Ends on a connection: checked before the piece is added (the chain then lies there too).
		const bool connects = connectsAt(view, point) || onChain(point);
		if (m_posture == Posture::Undecided)	// clicked without a move: the click decides
		{
			const QPoint d = point - last;
			m_posture = std::abs(d.x()) >= std::abs(d.y()) ? Posture::Horizontal : Posture::Vertical;
		}
		const QList<QPoint> piece = lShape(last, point, m_posture == Posture::Vertical);
		for (qsizetype i = 1; i < piece.size(); ++i)
			m_chain.append(piece[i]);
		m_posture = Posture::Undecided;	// the next piece gets its own posture
		if (connects && commit(view))
			return true;
		setMouse(view, point);
		view.toolStateChanged();
		view.update();
		return false;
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
		click(view, snap(view, event->position(), true));
		return true;
	}

	bool WireTool::mouseDoubleClick(SheetView& view, QMouseEvent* event)
	{
		if (!active() || event->button() != Qt::LeftButton)
			return false;
		event->accept();
		// The first press of the double click added its point (or finished on a connection already): finish there.
		if (!m_chain.isEmpty())
		{
			const QPoint point = snap(view, event->position(), true);
			if (point == m_chain.back() || !click(view, point))
				commit(view);
		}
		return true;	// never a press: it would start a new chain where the last one ended
	}

	bool WireTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (!active())
			return false;
		const QPoint point = snap(view, event->position(), true);
		if (!m_chain.isEmpty() && m_posture == Posture::Undecided && point != m_chain.back())
		{
			// The first move away from the last point decides the posture.
			const QPoint d = point - m_chain.back();
			m_posture = std::abs(d.x()) >= std::abs(d.y()) ? Posture::Horizontal : Posture::Vertical;
		}
		const bool connected = m_connects;
		const bool moved = point != m_mouse;
		setMouse(view, point);	// also when only the sheet changed under the mouse
		if (moved || m_connects != connected)
			view.update();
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
		if (!m_chain.isEmpty())
			commit(view);	// finishes at the last point; the elbow to the mouse is not drawn
		else
			m_hub.run(QStringLiteral("tool.select"));	// replaces this tool; nothing may follow
		return true;
	}

	bool WireTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		if (!active())
			return false;
		if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier)
			return true;
		// `/` switches the posture while a chain is open (else it stays the window's shortcut). On some layouts it
		// needs Shift.
		Qt::KeyboardModifiers modifiers = event->modifiers();
		modifiers.setFlag(Qt::ShiftModifier, false);
		modifiers.setFlag(Qt::KeypadModifier, false);
		return event->key() == Qt::Key_Slash && modifiers == Qt::NoModifier && !m_chain.isEmpty();
	}

	bool WireTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (!shortcutOverride(view, event))
			return false;
		event->accept();
		if (event->key() == Qt::Key_Slash)
		{
			m_posture = m_posture == Posture::Vertical ? Posture::Horizontal : Posture::Vertical;
			if (m_mouse)
				setMouse(view, *m_mouse);	// the elbow turned: it may connect elsewhere
			view.toolStateChanged();
			view.update();
		}
		else if (!m_chain.isEmpty())
			discard(view);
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
		pen.setCapStyle(Qt::RoundCap);
		if (!m_chain.isEmpty())
		{
			// The chain so far, solid; the elbow to the mouse, dashed. On a logic net (T-233): both in the style of its
			// type, the elbow fainter.
			QPen chainPen = pen;
			QPen elbowPen = pen;
			elbowPen.setStyle(Qt::DashLine);
			if (!m_startType.isEmpty())
			{
				const WireStyles styles = currentWireStyles();
				const WireStyle& style = styles.of(m_startType);
				chainPen.setColor(wireColour(styles, theme, m_startType));
				chainPen.setWidthF(std::max(style.width / kGridPixels, pixel));
				const QList<qreal> dashes = wireDashes(style.pattern);
				if (!dashes.isEmpty())
				{
					chainPen.setCapStyle(Qt::FlatCap);
					chainPen.setDashPattern(dashes);
				}
				elbowPen = chainPen;
				QColor faint = chainPen.color();
				faint.setAlphaF(float(kElbowOpacity));
				elbowPen.setColor(faint);
			}
			painter.setPen(chainPen);
			if (m_chain.size() > 1)
			{
				QPolygonF chain;
				for (const QPoint& p : m_chain)
					chain << QPointF(p);
				painter.drawPolyline(chain);
			}
			painter.setPen(elbowPen);
			QPolygonF line;
			for (const QPoint& p : lShape(m_chain.back(), *m_mouse, m_posture == Posture::Vertical))
				line << QPointF(p);
			painter.drawPolyline(line);
		}
		if (m_refused)
		{
			// The refusal (T-233): the ring bold in the warning colour, struck through, no dot.
			pen.setColor(theme.warn);
			pen.setWidthF(kConnectPenPixels * pixel);
			painter.setPen(pen);
			const double r = kRingPixels * pixel;
			painter.drawEllipse(QPointF(*m_mouse), r, r);
			const double d = r * std::sqrt(0.5);
			painter.drawLine(QPointF(*m_mouse) + QPointF(-d, d), QPointF(*m_mouse) + QPointF(d, -d));
		}
		else if (m_connects)
		{
			// The connect ring: bold, with a dot inside.
			pen.setWidthF(kConnectPenPixels * pixel);
			painter.setPen(pen);
			painter.drawEllipse(QPointF(*m_mouse), kRingPixels * pixel, kRingPixels * pixel);
			painter.setPen(Qt::NoPen);
			painter.setBrush(theme.sel);
			painter.drawEllipse(QPointF(*m_mouse), kConnectDotPixels * pixel, kConnectDotPixels * pixel);
		}
		else
		{
			painter.setPen(pen);
			painter.drawEllipse(QPointF(*m_mouse), kRingPixels * pixel, kRingPixels * pixel);
		}
		painter.restore();
	}

	QCursor WireTool::cursor() const
	{
		return QCursor(Qt::CrossCursor);
	}

	QString WireTool::statusHint() const
	{
		if (!m_chain.isEmpty())
			return QCoreApplication::translate("CircuitSimulator::WireTool", "Wire from %1, %2: click to add a corner; a click on a pin, wire or label ends it; double-click or right-click finishes, Esc discards, / switches the corner")
				.arg(m_chain.back().x())
				.arg(m_chain.back().y());
		return QCoreApplication::translate("CircuitSimulator::WireTool", "Wire: click to start; right-click or Esc returns to Select");
	}
}
