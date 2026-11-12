// @file SelectTool.cpp
// @brief SelectTool: click, Ctrl+click and rubber-band selection, drag to move (one edit.move), pan on empty space,
// the context menu and the edit keys.
#include "ui/SelectTool.h"
#include "render/HitTest.h"
#include "render/Theme.h"
#include "ui/SheetView.h"
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kBandAlpha = 0x2a;			// rubber band fill, as the selection backdrop
		constexpr double kOverlayPenPixels = 1.5;	// preview and rubber band outline

		bool contains(const std::vector<Id>& ids, Id id)
		{
			return std::find(ids.begin(), ids.end(), id) != ids.end();
		}

		QPoint rounded(const QPointF& p)
		{
			return QPoint(int(std::lround(p.x())), int(std::lround(p.y())));
		}

		const Sheet* shownSheet(const SheetView& view, const Definition** block = nullptr)
		{
			const Definition* definition = view.project() ? view.project()->definition(view.block()) : nullptr;
			if (block)
				*block = definition;
			return definition ? definition->sheet(view.sheet()) : nullptr;
		}
	}

	// Ids not registered are left out by ActionHub::createMenu. Duplicate, copy and paste are the clipboard's (T-055);
	// paste is enabled with a fragment on the clipboard. tool.bind is enabled for a coil or contact, edit.unbind for a
	// bound contact (MainWindow). block.fromSelection is enabled with a selection, block.dissolve for one selected block
	// instance (T-076).
	const QStringList SelectTool::kPartMenu = { QStringLiteral("tool.bind"), QStringLiteral("edit.unbind"), QStringLiteral("-"),
												QStringLiteral("edit.rotate"), QStringLiteral("edit.mirror"), QStringLiteral("edit.duplicate"),
												QStringLiteral("edit.copy"), QStringLiteral("-"), QStringLiteral("block.fromSelection"),
												QStringLiteral("block.dissolve"), QStringLiteral("-"), QStringLiteral("edit.delete") };
	const QStringList SelectTool::kWireMenu = { QStringLiteral("edit.delete") };
	const QStringList SelectTool::kEmptyMenu = { QStringLiteral("edit.paste"), QStringLiteral("tool.wire"), QStringLiteral("view.fit") };

	SelectTool::SelectTool(ActionHub& hub)
		: m_hub(hub)
	{
		hub.setEnabledCondition(QStringLiteral("block.fromSelection"), [&hub]() { return !hub.session().context().selection.empty(); });
		hub.setEnabledCondition(QStringLiteral("block.dissolve"), [&hub]() {
			const CommandContext& context = hub.session().context();
			const Definition* block = context.project.definition(context.block);
			const Instance* instance = block && context.selection.size() == 1 ? block->instance(context.selection.front()) : nullptr;
			const Definition* placed = instance ? context.project.definition(instance->definition) : nullptr;
			return placed && placed->kind() == Definition::Kind::Block;
		});
	}

	std::vector<Id> SelectTool::selection() const
	{
		return m_hub.session().context().selection;
	}

	void SelectTool::select(std::vector<Id> ids)
	{
		if (ids != selection())
			m_hub.session().setSelection(ids);
	}

	void SelectTool::setState(SheetView& view, State state)
	{
		m_state = state;
		view.toolStateChanged();
		view.update();
	}

	void SelectTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		m_state = State::Idle;
	}

	bool SelectTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (m_hub.session().context().simulating() || m_state != State::Idle)
			return false;
		if (event->button() == Qt::RightButton)
		{
			event->accept();	// the menu opens on release
			return true;
		}
		if (event->button() != Qt::LeftButton)
			return false;

		m_pressViewport = event->position();
		m_pressGrid = view.toGrid(event->position());
		m_currentGrid = m_pressGrid;
		m_offset = QPoint();
		m_moved = false;
		m_collapse = false;
		m_additive = event->modifiers().testFlag(Qt::ControlModifier);
		m_hit = view.elementAt(event->position());

		State next = State::Pan;
		if (event->modifiers().testFlag(Qt::ShiftModifier))
			next = State::Band;
		else if (m_hit != 0)
		{
			std::vector<Id> ids = selection();
			if (m_additive && contains(ids, m_hit))
			{
				ids.erase(std::find(ids.begin(), ids.end(), m_hit));
				next = State::Cancelled;	// nothing to drag; wait for the release
			}
			else
			{
				m_collapse = !m_additive && contains(ids, m_hit) && ids.size() > 1;
				if (m_additive)
					ids.push_back(m_hit);
				else if (!contains(ids, m_hit))
					ids = { m_hit };
				next = State::Pressed;
			}
			select(std::move(ids));
		}
		else
			m_panFrom = event->position();
		setState(view, next);
		event->accept();
		return true;
	}

	bool SelectTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (m_state == State::Idle)
			return false;
		m_moved = m_moved || (event->position() - m_pressViewport).manhattanLength() >= QApplication::startDragDistance();
		m_currentGrid = view.toGrid(event->position());
		switch (m_state)
		{
		case State::Pan:
			view.setOrigin(view.origin() - (event->position() - m_panFrom) / view.pixelsPerGrid());
			m_panFrom = event->position();
			break;
		case State::Pressed:
			if (m_moved)
				setState(view, State::Drag);
			[[fallthrough]];
		case State::Drag:
			if (m_state == State::Drag)
			{
				const QPoint offset = rounded(m_currentGrid - m_pressGrid);
				if (offset != m_offset)
				{
					m_offset = offset;
					view.toolStateChanged();	// the hint shows the offset
					view.update();
				}
			}
			break;
		case State::Band:
			if (m_moved)
				view.update();
			break;
		default:
			break;
		}
		event->accept();
		return true;
	}

	bool SelectTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		if (event->button() == Qt::RightButton)
		{
			if (m_state != State::Idle || m_hub.session().context().simulating())
				return false;
			event->accept();
			openMenu(view, event->position());
			return true;
		}
		if (event->button() != Qt::LeftButton || m_state == State::Idle)
			return false;

		const State state = m_state;
		m_state = State::Idle;	// a failing command must not leave the tool mid-drag
		switch (state)
		{
		case State::Drag:
			if (!m_offset.isNull())
			{
				QVariantList elements;
				for (Id id : selection())
					elements.append(qulonglong(id));
				m_hub.run(QStringLiteral("edit.move"), { { "elements", elements }, { "dx", m_offset.x() }, { "dy", m_offset.y() } });
			}
			break;
		case State::Pressed:
			if (m_collapse)
				select({ m_hit });
			break;
		case State::Band:
			if (m_moved)
			{
				const Definition* block = nullptr;
				std::vector<Id> ids;
				if (shownSheet(view, &block))
					ids = elementsIn(*view.project(), *block, view.sheet(), QRectF(m_pressGrid, m_currentGrid).normalized());
				if (m_additive)
				{
					std::vector<Id> merged = selection();
					for (Id id : ids)
						if (!contains(merged, id))
							merged.push_back(id);
					ids = std::move(merged);
				}
				select(std::move(ids));
			}
			else
				select(m_hit != 0 ? std::vector<Id>{ m_hit } : std::vector<Id>{});
			break;
		case State::Pan:
			if (!m_moved && !m_additive)
				select({});
			break;
		default:
			break;
		}
		m_offset = QPoint();
		setState(view, State::Idle);
		event->accept();
		return true;
	}

	bool SelectTool::mouseDoubleClick(SheetView& view, QMouseEvent* event)
	{
		if (m_hub.session().context().simulating() || event->button() != Qt::LeftButton || event->modifiers() != Qt::NoModifier)
			return false;
		const Definition* block = nullptr;
		const Sheet* sheet = shownSheet(view, &block);
		const Id hit = view.elementAt(event->position());
		if (!sheet || hit == 0 || !block->instance(hit))
			return false;	// a wire or empty space: a plain press
		setState(view, State::Idle);	// the release that follows does nothing
		// A block instance: push into it (T-075); edits there change the shared definition.
		const Definition* placed = view.project()->definition(block->instance(hit)->definition);
		if (placed && placed->kind() == Definition::Kind::Block && view.openInstance(hit))
		{
			event->accept();
			return true;
		}
		select({ hit });
		view.activateElement(hit);
		event->accept();
		return true;
	}

	bool SelectTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (m_hub.session().context().simulating())
			return false;
		if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier)
		{
			if (m_state == State::Pressed || m_state == State::Drag || m_state == State::Band)
				setState(view, State::Cancelled);
			else if (m_state == State::Idle && !selection().empty())
				select({});
			else
				return false;
			event->accept();
			return true;
		}
		if (m_state != State::Idle)
			return false;
		if (event->key() == Qt::Key_Menu)
		{
			const QPointF mouse = view.mapFromGlobal(QCursor::pos());
			openMenu(view, view.rect().contains(mouse.toPoint()) ? mouse : QPointF(view.width(), view.height()) / 2);
			event->accept();
			return true;
		}
		Qt::KeyboardModifiers modifiers = event->modifiers();
		modifiers.setFlag(Qt::KeypadModifier, false);
		const QKeySequence pressed(QKeyCombination(modifiers, Qt::Key(event->key())));
		for (const char* id : { "edit.rotate", "edit.mirror", "edit.delete" })
		{
			QAction* action = m_hub.action(QString::fromLatin1(id));
			if (action && !action->shortcut().isEmpty() && action->shortcut() == pressed)
			{
				if (action->isEnabled())
					action->trigger();
				event->accept();
				return true;
			}
		}
		return false;
	}

	void SelectTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		const bool preview = m_state == State::Drag && !m_offset.isNull();
		if (!preview && !banding())
			return;
		const Theme& theme = Theme::get(view.theme());
		QPen pen(theme.sel, kOverlayPenPixels / view.pixelsPerGrid(), Qt::DashLine);
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(pen);
		painter.setBrush(Qt::NoBrush);
		if (preview)
		{
			// Outlines of the selected instances and wires at their new place.
			if (const Sheet* sheet = shownSheet(view))
			{
				const std::vector<Id> ids = selection();
				const QPointF offset(m_offset);
				for (const Instance& instance : sheet->instances())
					if (contains(ids, instance.id()))
						painter.drawRect(instanceBounds(*view.project(), instance).translated(offset));
				for (const Wire& wire : sheet->wires())
					if (contains(ids, wire.id()))
					{
						QPolygonF line;
						for (const QPoint& p : wire.points)
							line << QPointF(p) + offset;
						painter.drawPolyline(line);
					}
			}
		}
		else
		{
			QColor fill = theme.sel;
			fill.setAlpha(kBandAlpha);
			painter.setBrush(fill);
			painter.drawRect(QRectF(m_pressGrid, m_currentGrid).normalized());
		}
		painter.restore();
	}

	QCursor SelectTool::cursor() const
	{
		switch (m_state)
		{
		case State::Drag:
			return QCursor(Qt::SizeAllCursor);
		case State::Pan:
			return QCursor(Qt::ClosedHandCursor);
		case State::Band:
			return QCursor(Qt::CrossCursor);
		default:
			return QCursor(Qt::ArrowCursor);
		}
	}

	QString SelectTool::statusHint() const
	{
		switch (m_state)
		{
		case State::Drag:
			return QCoreApplication::translate("CircuitSimulator::SelectTool", "Moving by %1, %2 grid; release to place, Esc cancels").arg(m_offset.x()).arg(m_offset.y());
		case State::Band:
			return QCoreApplication::translate("CircuitSimulator::SelectTool", "Release to select what lies inside the frame; Esc cancels");
		default:
			return QCoreApplication::translate("CircuitSimulator::SelectTool", "Click: select, Ctrl+click: add or remove, Shift+drag: select an area, drag empty space: pan, right-click: menu");
		}
	}

	QMenu* SelectTool::contextMenu(SheetView& view, const QPointF& viewport)
	{
		const Id hit = view.elementAt(viewport);
		m_hub.session().setCursor(rounded(view.toGrid(viewport)));
		if (hit == 0)
			select({});
		else if (!contains(selection(), hit))
			select({ hit });

		const Definition* block = nullptr;
		shownSheet(view, &block);
		const QStringList& ids = hit == 0 ? kEmptyMenu : block && block->wire(hit) ? kWireMenu : kPartMenu;
		QMenu* menu = m_hub.createMenu(ids, &view);
		menu->setObjectName(QString::fromLatin1(kMenuName));
		return menu;
	}

	void SelectTool::openMenu(SheetView& view, const QPointF& viewport)
	{
		QMenu* menu = contextMenu(view, viewport);
		menu->setAttribute(Qt::WA_DeleteOnClose);
		menu->popup(view.mapToGlobal(viewport.toPoint()));
	}
}
