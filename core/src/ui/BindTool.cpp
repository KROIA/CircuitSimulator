// @file BindTool.cpp
// @brief BindTool: binds contacts to a coil's device by click (Shift+click for several), rubber band and target
// backdrops, return to the select tool.
#include "ui/BindTool.h"
#include "model/Binding.h"
#include "render/HitTest.h"
#include "render/Theme.h"
#include "ui/SheetView.h"
#include <QCoreApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kLinePixels = 1.5;		// rubber band and backdrop outline, as the web app
		constexpr double kDotPixels = 4;		// the dot at the mouse
		constexpr int kBackdropAlpha = 0x2a;	// as the selection backdrop
	}

	BindTool::BindTool(ActionHub& hub)
		: m_hub(hub)
	{}

	const Definition* BindTool::block() const
	{
		const CommandContext& context = m_hub.session().context();
		return context.project.definition(context.block);
	}

	const Instance* BindTool::sourceInstance() const
	{
		const Definition* definition = block();
		return definition && m_source != 0 ? definition->instance(m_source) : nullptr;
	}

	bool BindTool::active() const
	{
		const Instance* source = sourceInstance();
		return !m_hub.session().context().simulating() && source
			&& bindRole(m_hub.session().context().project, *source) != BindRole::None;
	}

	bool BindTool::setSource(Id instance)
	{
		const Definition* definition = block();
		const Instance* found = definition && instance != 0 ? definition->instance(instance) : nullptr;
		if (!found || bindRole(m_hub.session().context().project, *found) == BindRole::None)
			return false;
		m_source = instance;
		if (m_hub.session().context().selection != std::vector<Id>{ instance })
			m_hub.session().setSelection({ instance });	// the renderer shows the source's links
		return true;
	}

	bool BindTool::isTarget(Id instance) const
	{
		const Instance* source = sourceInstance();
		const Instance* target = source ? block()->instance(instance) : nullptr;
		return target && canBind(m_hub.session().context().project, *source, *target);
	}

	void BindTool::activate(SheetView& view)
	{
		m_mouse.reset();
		const QPointF mouse = view.mapFromGlobal(QCursor::pos());
		if (view.rect().contains(mouse.toPoint()))
			m_mouse = view.toGrid(mouse);
		view.setFocus(Qt::OtherFocusReason);	// Esc reaches the view, not the ribbon
	}

	void BindTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		m_source = 0;
		m_sticky = false;
		m_mouse.reset();
	}

	void BindTool::leave()
	{
		m_hub.run(QStringLiteral("tool.select"));	// replaces this tool; nothing may follow
	}

	bool BindTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (m_hub.session().context().simulating())
			return false;
		if (event->button() == Qt::RightButton)
		{
			event->accept();	// leaves on release, so the release does not reach the next tool
			return true;
		}
		if (event->button() != Qt::LeftButton)
			return false;
		event->accept();
		if (!active())
		{
			leave();
			return true;
		}

		const Id hit = view.elementAt(event->position());
		if (hit == 0)
		{
			leave();
			return true;
		}
		if (!isTarget(hit))
			return true;

		const Instance* source = sourceInstance();
		const Instance* target = block()->instance(hit);
		const bool fromDriver = bindRole(m_hub.session().context().project, *source) == BindRole::Driver;
		const Instance* follower = fromDriver ? target : source;
		const Id device = fromDriver ? source->device() : target->device();
		bool bound = follower->device() == device;	// already on it: nothing to do
		if (!bound)
			bound = m_hub.run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(follower->id()) }, { "device", qulonglong(device) } }).ok;
		if (bound && !(fromDriver && (m_sticky || event->modifiers().testFlag(Qt::ShiftModifier))))
		{
			leave();
			return true;
		}
		view.toolStateChanged();
		view.update();
		return true;
	}

	bool BindTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (m_hub.session().context().simulating())
			return false;
		m_mouse = view.toGrid(event->position());
		view.update();
		event->accept();
		return true;
	}

	bool BindTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		if (m_hub.session().context().simulating())
			return false;
		event->accept();
		if (event->button() == Qt::RightButton)
		{
			leave();
			return true;
		}
		return event->button() == Qt::LeftButton;
	}

	bool BindTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		return !m_hub.session().context().simulating() && event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier;
	}

	bool BindTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (!shortcutOverride(view, event))
			return false;
		event->accept();
		leave();
		return true;
	}

	void BindTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		if (!active() || !view.project())
			return;
		const Definition* shown = view.project()->definition(view.block());
		const Sheet* sheet = shown ? shown->sheet(view.sheet()) : nullptr;
		if (!sheet)
			return;
		const Theme& theme = Theme::get(view.theme());
		const double pixel = 1 / view.pixelsPerGrid();
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);

		// Targets: the selection backdrop in the highlight colour with a dashed outline (web app backdrop(c, hl, true)).
		QColor fill = theme.hl;
		fill.setAlpha(kBackdropAlpha);
		QPen outline(theme.hl, kLinePixels * pixel);
		outline.setDashPattern({ 5 / kLinePixels, 4 / kLinePixels });
		painter.setPen(outline);
		painter.setBrush(fill);
		for (const Instance& instance : sheet->instances())
			if (isTarget(instance.id()))
				painter.drawRoundedRect(instanceBounds(*view.project(), instance).adjusted(-4 * pixel, -2 * pixel, 4 * pixel, 2 * pixel), 8 * pixel,
										8 * pixel);

		// The rubber band from the source to the mouse, with a dot at the mouse.
		const Instance* source = sourceInstance();
		if (m_mouse && source && sheet->id() == m_hub.session().context().sheet)
		{
			QPen band(theme.hl, kLinePixels * pixel);
			band.setDashPattern({ 6 / kLinePixels, 5 / kLinePixels });
			painter.setPen(band);
			painter.setBrush(Qt::NoBrush);
			painter.drawLine(QPointF(source->position), *m_mouse);
			painter.setPen(Qt::NoPen);
			painter.setBrush(theme.hl);
			painter.drawEllipse(*m_mouse, kDotPixels * pixel, kDotPixels * pixel);
		}
		painter.restore();
	}

	QCursor BindTool::cursor() const
	{
		return QCursor(Qt::CrossCursor);
	}

	QString BindTool::statusHint() const
	{
		const Instance* source = sourceInstance();
		if (source && bindRole(m_hub.session().context().project, *source) == BindRole::Driver)
		{
			const Device* device = block()->device(source->device());
			if (m_sticky)
				return QCoreApplication::translate("CircuitSimulator::BindTool", "Linking contacts to %1: click each contact; Esc, right-click or a click on empty space ends")
					.arg(device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(source->device()));
			return QCoreApplication::translate("CircuitSimulator::BindTool", "Binding %1: click a contact, Shift+click to bind several; Esc or right-click cancels")
				.arg(device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(source->device()));
		}
		return QCoreApplication::translate("CircuitSimulator::BindTool", "Binding a contact: click a coil; Esc or right-click cancels");
	}
}
