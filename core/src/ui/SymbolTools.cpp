// @file SymbolTools.cpp
// @brief The symbol editor's canvas tools: the ShapeTools' symbol target, select, text field and pin.
#include "ui/SymbolTools.h"
#include "ui/SelectTool.h"
#include "ui/SheetView.h"
#include <QCoreApplication>
#include <QKeyEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kOverlayPenPixels = 1.2;

		QPointF snapped(const QPointF& grid, Qt::KeyboardModifiers modifiers)
		{
			if (modifiers & Qt::AltModifier)
				return grid;
			const double step = SymbolEditor::kSnap;
			return QPointF(std::round(grid.x() / step) * step, std::round(grid.y() / step) * step);
		}

		QPointF cornerOf(const QRectF& box, int corner)
		{
			switch (corner)
			{
			case 0:
				return box.topLeft();
			case 1:
				return box.topRight();
			case 2:
				return box.bottomRight();
			default:
				break;
			}
			return box.bottomLeft();
		}

		bool isPress(const QMouseEvent* event, Qt::MouseButton button)
		{
			return event->button() == button;
		}
	}

	bool isSheetCommandKey(const QKeyEvent* event)
	{
		const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
		if (modifiers & (Qt::AltModifier | Qt::MetaModifier))
			return false;
		const int key = event->key();
		if (modifiers & Qt::ControlModifier)
			return !(modifiers & Qt::ShiftModifier) && (key == Qt::Key_X || key == Qt::Key_C || key == Qt::Key_V || key == Qt::Key_D || key == Qt::Key_A);
		switch (key)
		{
		case Qt::Key_Delete:
		case Qt::Key_Backspace:
		case Qt::Key_Escape:
		case Qt::Key_Return:
		case Qt::Key_Enter:
		case Qt::Key_F2:
		case Qt::Key_Space:
			return true;
		default:
			break;
		}
		const QString text = event->text();
		return !text.isEmpty() && text.front().isPrint();
	}

	// ---- SymbolShapeTarget ----

	SymbolShapeTarget::SymbolShapeTarget(SymbolEditor& editor)
		: m_editor(editor)
	{}

	bool SymbolShapeTarget::editable() const
	{
		return m_editor.editable();
	}

	QPointF SymbolShapeTarget::snap(const QPointF& grid, Qt::KeyboardModifiers modifiers) const
	{
		return snapped(grid, modifiers);
	}

	bool SymbolShapeTarget::addShape(const SymbolShape& shape, const QString& imageFile)
	{
		if (!imageFile.isEmpty() || shape.type == SymbolShape::Type::Image)
			return false;	// no image tool in the symbol editor
		return m_editor.addShape(shape);
	}

	void SymbolShapeTarget::leave()
	{
		m_editor.setTool(SymbolEditor::Tool::Select);
	}

	// ---- SymbolSelectTool ----

	SymbolSelectTool::SymbolSelectTool(SymbolEditor& editor)
		: m_editor(editor)
	{}

	void SymbolSelectTool::deactivate(SheetView& view)
	{
		cancel(view);
		m_state = State::Idle;
	}

	std::optional<QRectF> SymbolSelectTool::selectionBox() const
	{
		if (!m_editor.selectionResizable())
			return std::nullopt;
		const QRectF box = m_editor.scene().boundsOf(m_editor.selection());
		return box.isNull() ? std::nullopt : std::optional<QRectF>(box);
	}

	int SymbolSelectTool::handleAt(const SheetView& view, const QPointF& viewport) const
	{
		const std::optional<QRectF> box = selectionBox();
		if (!box)
			return -1;
		for (int corner = 0; corner < 4; ++corner)
		{
			const QPointF at = view.toViewport(cornerOf(*box, corner));
			if (std::abs(at.x() - viewport.x()) <= kHandlePixels && std::abs(at.y() - viewport.y()) <= kHandlePixels)
				return corner;
		}
		return -1;
	}

	QPointF SymbolSelectTool::moveDelta(Qt::KeyboardModifiers modifiers) const
	{
		const QPointF delta = m_mouseGrid - m_pressGrid;
		const bool pins = std::any_of(m_editor.selection().begin(), m_editor.selection().end(),
									  [](const SymbolItem& item) { return item.kind == SymbolItem::Kind::Pin; });
		if (pins)
			return QPointF(std::round(delta.x()), std::round(delta.y()));
		return snapped(delta, modifiers);
	}

	void SymbolSelectTool::resizeScale(Qt::KeyboardModifiers modifiers, QPointF& origin, double& sx, double& sy) const
	{
		const QPointF corner = cornerOf(m_resizeBox, m_handle);
		origin = cornerOf(m_resizeBox, (m_handle + 2) % 4);
		const QPointF target = snapped(m_mouseGrid, modifiers);
		const double width = corner.x() - origin.x();
		const double height = corner.y() - origin.y();
		sx = std::abs(width) > 1e-9 ? std::max(kMinScale, (target.x() - origin.x()) / width) : 1.0;
		sy = std::abs(height) > 1e-9 ? std::max(kMinScale, (target.y() - origin.y()) / height) : 1.0;
	}

	bool SymbolSelectTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (!isPress(event, Qt::LeftButton))
			return false;
		if (!m_editor.editable())
			return true;
		m_pressViewport = event->position();
		m_pressGrid = view.toGrid(event->position());
		m_mouseGrid = m_pressGrid;
		m_modifiers = event->modifiers();
		m_handle = handleAt(view, event->position());
		if (m_handle >= 0)
		{
			m_resizeBox = *selectionBox();
			m_state = State::Resize;
			return true;
		}
		const double tolerance = std::max(kMinHit, kHitPixels / view.pixelsPerGrid());
		m_pressItem = m_editor.scene().itemAt(m_pressGrid, tolerance);
		if (!m_pressItem)
		{
			m_state = State::Band;
			return true;
		}
		const bool toggle = m_modifiers & (Qt::ShiftModifier | Qt::ControlModifier);
		const std::vector<SymbolItem>& selection = m_editor.selection();
		if (!toggle && std::find(selection.begin(), selection.end(), *m_pressItem) == selection.end())
			m_editor.setSelection({ *m_pressItem });
		m_state = State::Pressed;
		return true;
	}

	bool SymbolSelectTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		m_mouseGrid = view.toGrid(event->position());
		switch (m_state)
		{
		case State::Idle:
		case State::Cancelled:
			return false;
		case State::Pressed:
			if (QLineF(m_pressViewport, event->position()).length() < kDragPixels)
				return true;
			m_state = (m_modifiers & (Qt::ShiftModifier | Qt::ControlModifier)) ? State::Band : State::Move;
			if (m_state == State::Band)
			{
				view.update();
				view.toolStateChanged();	// the hint names window or crossing
				return true;
			}
			[[fallthrough]];
		case State::Move:
		{
			const QPointF delta = moveDelta(event->modifiers());
			m_editor.setPreview(delta.isNull() ? std::nullopt : std::optional<SymbolDraft>(m_editor.moved(delta)));
			view.toolStateChanged();
			return true;
		}
		case State::Resize:
		{
			QPointF origin;
			double sx = 1;
			double sy = 1;
			resizeScale(event->modifiers(), origin, sx, sy);
			m_editor.setPreview(m_editor.scaled(origin, sx, sy));
			return true;
		}
		case State::Band:
			view.update();
			view.toolStateChanged();
			return true;
		}
		return false;
	}

	bool SymbolSelectTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		if (!isPress(event, Qt::LeftButton))
			return false;
		m_mouseGrid = view.toGrid(event->position());
		const State was = m_state;
		m_state = State::Idle;
		const bool toggle = m_modifiers & (Qt::ShiftModifier | Qt::ControlModifier);
		switch (was)
		{
		case State::Idle:
			return false;
		case State::Cancelled:
			break;
		case State::Pressed:
		{
			std::vector<SymbolItem> selection = m_editor.selection();
			if (!m_pressItem)
				selection.clear();
			else if (!toggle)
				selection = { *m_pressItem };
			else if (const auto found = std::find(selection.begin(), selection.end(), *m_pressItem); found != selection.end())
				selection.erase(found);
			else
				selection.push_back(*m_pressItem);
			m_editor.setSelection(selection);
			break;
		}
		case State::Move:
		{
			const QPointF delta = moveDelta(event->modifiers());
			m_editor.setPreview(std::nullopt);
			if (!delta.isNull())
				m_editor.commit(m_editor.moved(delta));
			break;
		}
		case State::Resize:
		{
			QPointF origin;
			double sx = 1;
			double sy = 1;
			resizeScale(event->modifiers(), origin, sx, sy);
			m_editor.setPreview(std::nullopt);
			if (sx != 1.0 || sy != 1.0)
				m_editor.commit(m_editor.scaled(origin, sx, sy));
			break;
		}
		case State::Band:
		{
			std::vector<SymbolItem> selection = toggle ? m_editor.selection() : std::vector<SymbolItem>();
			for (const SymbolItem& item : m_editor.scene().itemsIn(QRectF(m_pressGrid, m_mouseGrid).normalized(), areaSelectionOf(m_pressGrid, m_mouseGrid)))
				if (std::find(selection.begin(), selection.end(), item) == selection.end())
					selection.push_back(item);
			m_editor.setSelection(selection);
			break;
		}
		}
		m_pressItem.reset();
		view.update();
		view.toolStateChanged();
		return true;
	}

	bool SymbolSelectTool::mouseDoubleClick(SheetView& view, QMouseEvent* event)
	{
		if (!isPress(event, Qt::LeftButton) || !m_editor.editable())
			return false;
		const double tolerance = std::max(kMinHit, kHitPixels / view.pixelsPerGrid());
		const std::optional<SymbolItem> item = m_editor.scene().itemAt(view.toGrid(event->position()), tolerance);
		if (!item || !m_editor.itemText(*item))
			return false;
		m_state = State::Idle;
		m_editor.setSelection({ *item });
		editTextAt(view, *item);
		return true;
	}

	void SymbolSelectTool::editTextAt(SheetView& view, const SymbolItem& item)
	{
		const std::optional<QString> text = m_editor.itemText(item);
		if (!text)
			return;
		SymbolEditor& editor = m_editor;
		view.editText(editor.itemTextPosition(item), *text, item.kind == SymbolItem::Kind::Text ? editor.textCompletions() : QStringList(),
					  [&editor, item](const QString& edited) { editor.setItemText(item, edited); });
	}

	bool SymbolSelectTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		const int key = event->key();
		if (event->modifiers() == Qt::ControlModifier && key == Qt::Key_A)
		{
			std::vector<SymbolItem> all;
			const SymbolDraft& draft = m_editor.draft();
			for (std::size_t k = 0; k < draft.symbol.shapes.size(); ++k)
				all.push_back({ SymbolItem::Kind::Shape, k });
			for (std::size_t k = 0; k < draft.symbol.texts.size(); ++k)
				all.push_back({ SymbolItem::Kind::Text, k });
			for (const PinDecl& pin : draft.pins)
				all.push_back({ SymbolItem::Kind::Pin, std::size_t(pin.id()) });
			m_editor.setSelection(all);
			return true;
		}
		switch (key)
		{
		case Qt::Key_Delete:
		case Qt::Key_Backspace:
			if (m_state == State::Idle && m_editor.editable())
				m_editor.deleteSelection();
			return true;
		case Qt::Key_Escape:
			if (m_state != State::Idle)
				cancel(view);
			else
				m_editor.setSelection({});
			return true;
		case Qt::Key_F2:
			if (m_state == State::Idle && m_editor.editable() && m_editor.selection().size() == 1)
				editTextAt(view, m_editor.selection().front());
			return true;
		default:
			break;
		}
		return false;
	}

	bool SymbolSelectTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		return isSheetCommandKey(event);
	}

	void SymbolSelectTool::cancel(SheetView& view)
	{
		if (m_state == State::Move || m_state == State::Resize)
			m_editor.setPreview(std::nullopt);
		if (m_state != State::Idle)
			m_state = State::Cancelled;
		m_pressItem.reset();
		view.update();
		view.toolStateChanged();
	}

	void SymbolSelectTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		const Theme& theme = Theme::get(view.theme());
		const double pixel = 1 / view.pixelsPerGrid();
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		if (m_state == State::Band)
			SelectTool::paintArea(painter, theme, m_pressGrid, m_mouseGrid, pixel);
		else if (m_state != State::Move && m_state != State::Resize && m_editor.editable())
			if (const std::optional<QRectF> box = selectionBox())
			{
				const double side = kHandlePixels * pixel;
				painter.setPen(QPen(theme.sel, kOverlayPenPixels * pixel));
				painter.setBrush(theme.bg);
				for (int corner = 0; corner < 4; ++corner)
					painter.drawRect(QRectF(cornerOf(*box, corner) - QPointF(side, side) / 2, QSizeF(side, side)));
			}
		painter.restore();
	}

	const Definition* SymbolSelectTool::previewBlock() const
	{
		return m_editor.previewBlock();
	}

	QCursor SymbolSelectTool::cursor() const
	{
		return m_state == State::Move ? QCursor(Qt::SizeAllCursor) : QCursor(Qt::ArrowCursor);
	}

	QString SymbolSelectTool::statusHint() const
	{
		if (m_state == State::Band)
			return areaSelectionOf(m_pressGrid, m_mouseGrid) == AreaSelection::Crossing
				? QCoreApplication::translate("CircuitSimulator::SymbolSelectTool", "Crossing (dragged to the left): release to select everything the frame touches; Esc cancels")
				: QCoreApplication::translate("CircuitSimulator::SymbolSelectTool", "Window (dragged to the right): release to select what lies wholly inside the frame; Esc cancels");
		return QCoreApplication::translate("CircuitSimulator::SymbolSelectTool",
										   "Select: click or drag a box; drag to move, drag a corner to resize; double-click a text to edit it; Delete removes");
	}

	// ---- SymbolTextFieldTool ----

	SymbolTextFieldTool::SymbolTextFieldTool(SymbolEditor& editor)
		: m_editor(editor)
	{}

	bool SymbolTextFieldTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (isPress(event, Qt::RightButton))
		{
			m_editor.setTool(SymbolEditor::Tool::Select);
			return true;
		}
		if (!isPress(event, Qt::LeftButton))
			return false;
		if (!m_editor.editable())
			return true;
		const QPointF at = snapped(view.toGrid(event->position()), event->modifiers());
		SymbolEditor& editor = m_editor;
		view.editText(at, QString(), editor.textCompletions(), [&editor, at](const QString& text) { editor.addTextField(at, text); });
		return true;
	}

	bool SymbolTextFieldTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		return isPress(event, Qt::LeftButton) || isPress(event, Qt::RightButton);
	}

	bool SymbolTextFieldTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		if (event->key() != Qt::Key_Escape)
			return false;
		m_editor.setTool(SymbolEditor::Tool::Select);
		return true;
	}

	bool SymbolTextFieldTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		return isSheetCommandKey(event);
	}

	QCursor SymbolTextFieldTool::cursor() const
	{
		return QCursor(Qt::IBeamCursor);
	}

	QString SymbolTextFieldTool::statusHint() const
	{
		return QCoreApplication::translate("CircuitSimulator::SymbolTextFieldTool",
										   "Text field: click and type a template such as {tag}, Enter adds it; Esc or right-click returns to Select");
	}

	// ---- SymbolPinTool ----

	SymbolPinTool::SymbolPinTool(SymbolEditor& editor)
		: m_editor(editor)
	{}

	void SymbolPinTool::deactivate(SheetView& view)
	{
		m_points.clear();
		m_mouse.reset();
		view.update();
	}

	bool SymbolPinTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (isPress(event, Qt::RightButton))
		{
			m_editor.setTool(SymbolEditor::Tool::Select);
			return true;
		}
		if (!isPress(event, Qt::LeftButton))
			return false;
		if (!m_editor.editable())
			return true;
		const QPointF grid = view.toGrid(event->position());
		const QPoint point(int(std::lround(grid.x())), int(std::lround(grid.y())));
		if (std::find(m_points.begin(), m_points.end(), point) != m_points.end())
			return true;	// collected already
		m_points.push_back(point);
		if (int(m_points.size()) >= m_editor.pinsPerGesture())
		{
			const std::vector<QPoint> points = std::move(m_points);
			m_points.clear();
			m_editor.addPins(points);
		}
		view.update();
		view.toolStateChanged();
		return true;
	}

	bool SymbolPinTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		const QPointF grid = view.toGrid(event->position());
		const QPoint point(int(std::lround(grid.x())), int(std::lround(grid.y())));
		if (m_mouse != point)
		{
			m_mouse = point;
			view.update();
		}
		return false;
	}

	bool SymbolPinTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		return isPress(event, Qt::LeftButton) || isPress(event, Qt::RightButton);
	}

	bool SymbolPinTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (event->key() != Qt::Key_Escape)
			return false;
		if (!m_points.empty())
		{
			m_points.clear();
			view.update();
			view.toolStateChanged();
		}
		else
			m_editor.setTool(SymbolEditor::Tool::Select);
		return true;
	}

	bool SymbolPinTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		return isSheetCommandKey(event);
	}

	void SymbolPinTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		const Theme& theme = Theme::get(view.theme());
		const double pixel = 1 / view.pixelsPerGrid();
		const double radius = kRingPixels * pixel;
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(QPen(theme.sel, kOverlayPenPixels * pixel));
		painter.setBrush(Qt::NoBrush);
		for (const QPoint& point : m_points)
			painter.drawEllipse(QPointF(point), radius, radius);
		if (m_mouse && m_editor.editable())
		{
			painter.setPen(QPen(theme.sel, kOverlayPenPixels * pixel, Qt::DotLine));
			painter.drawEllipse(QPointF(*m_mouse), radius, radius);
		}
		painter.restore();
	}

	QCursor SymbolPinTool::cursor() const
	{
		return QCursor(Qt::CrossCursor);
	}

	QString SymbolPinTool::statusHint() const
	{
		const int needed = m_editor.pinsPerGesture();
		if (needed > 1)
			return QCoreApplication::translate("CircuitSimulator::SymbolPinTool", "Pin: click %1 grid points, the pins are added together (%2 so far); Esc cancels")
				.arg(needed)
				.arg(m_points.size());
		return QCoreApplication::translate("CircuitSimulator::SymbolPinTool", "Pin: click a grid point to add a pin; Esc or right-click returns to Select");
	}
}
