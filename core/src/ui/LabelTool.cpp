// @file LabelTool.cpp
// @brief LabelTool: net labels, page references and potentials placed with a click and named in place.
#include "ui/LabelTool.h"
#include "ui/SheetView.h"
#include "ui/WireTool.h"
#include <QCoreApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kRingPixels = 4;
		constexpr double kRingPenPixels = 1.5;
	}

	LabelTool::LabelTool(ActionHub& hub, Label::Kind kind)
		: m_hub(hub)
		, m_kind(kind)
	{}

	QString LabelTool::kindName(Label::Kind kind)
	{
		switch (kind)
		{
		case Label::Kind::PageReference:
			return QStringLiteral("pageReference");
		case Label::Kind::Potential:
			return QStringLiteral("potential");
		default:
			return QStringLiteral("net");
		}
	}

	void LabelTool::setName(const QString& name)
	{
		m_name = name.trimmed();
		updateGhost();
	}

	QStringList LabelTool::nameSuggestions(const Project& project)
	{
		QStringList names = { QStringLiteral("PE"), QStringLiteral("N"), QStringLiteral("L1"), QStringLiteral("L2"), QStringLiteral("L3") };
		std::set<QString> others;
		for (const auto& [id, definition] : project.definitions())
		{
			CS_UNUSED(id);
			for (const Sheet& sheet : definition.sheets())
				for (const Label& label : sheet.labels())
					if (!label.name.isEmpty() && !names.contains(label.name))
						others.insert(label.name);
		}
		for (const QString& name : others)
			names.append(name);
		return names;
	}

	bool LabelTool::active() const
	{
		const CommandContext& context = m_hub.session().context();
		return !context.simulating() && !context.project.root.isNull();
	}

	void LabelTool::activate(SheetView& view)
	{
		m_rotation = 0;
		m_mouse.reset();
		updateGhost();
		view.setFocus(Qt::OtherFocusReason);	// R and Esc reach the view, not the ribbon
	}

	void LabelTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		m_mouse.reset();
		m_ghost.clear();
	}

	void LabelTool::updateGhost()
	{
		if (!m_mouse)
		{
			m_ghost.clear();
			return;
		}
		Label label;
		label.kind = m_kind;
		label.name = m_name.isEmpty() ? m_lastName : m_name;
		label.position = *m_mouse;
		label.rotation = m_rotation;
		m_ghost.setLabel(label);
	}

	void LabelTool::place(const QPoint& point, const QString& name)
	{
		const CommandResult result = m_hub.run(QStringLiteral("edit.placeLabel"), { { "name", name },
																				   { "kind", kindName(m_kind) },
																				   { "x", point.x() },
																				   { "y", point.y() },
																				   { "rotation", m_rotation } });
		if (!result.ok)
			return;
		m_lastName = name.trimmed();
		m_hub.session().setSelection({ Id(result.data.toULongLong()) });
		updateGhost();
	}

	bool LabelTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		if (!active())
			return false;
		if (event->button() == Qt::RightButton)
		{
			event->accept();	// leaves on release, so the release does not reach the select tool
			return true;
		}
		if (event->button() != Qt::LeftButton)
			return false;
		event->accept();
		const QPoint point = WireTool::snap(view, event->position());
		m_mouse = point;
		if (!m_name.isEmpty())
			place(point, m_name);
		else
		{
			const QStringList suggestions = nameSuggestions(m_hub.session().context().project);
			view.editText(QPointF(point), m_lastName, suggestions, [this, point](const QString& name) { place(point, name); });
		}
		view.update();
		return true;
	}

	bool LabelTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (!active())
			return false;
		const QPoint point = WireTool::snap(view, event->position());
		if (point != m_mouse)
		{
			m_mouse = point;
			updateGhost();
			view.update();
		}
		event->accept();
		return true;
	}

	bool LabelTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		if (!active())
			return false;
		event->accept();
		if (event->button() == Qt::RightButton)
		{
			m_hub.run(QStringLiteral("tool.select"));	// replaces this tool; nothing may follow
			return true;
		}
		return event->button() == Qt::LeftButton;
	}

	bool LabelTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		if (!active() || event->modifiers() != Qt::NoModifier)
			return false;
		return event->key() == Qt::Key_R || event->key() == Qt::Key_Escape;
	}

	bool LabelTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		if (!shortcutOverride(view, event))
			return false;
		event->accept();
		if (event->key() == Qt::Key_Escape)
		{
			m_hub.run(QStringLiteral("tool.select"));
			return true;
		}
		m_rotation = (m_rotation + 90) % 360;
		updateGhost();
		view.toolStateChanged();
		view.update();
		return true;
	}

	void LabelTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		if (!active() || !m_mouse)
			return;
		m_ghost.paint(view, painter);
		const double pixel = 1 / view.pixelsPerGrid();
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setBrush(Qt::NoBrush);
		painter.setPen(QPen(Theme::get(view.theme()).sel, kRingPenPixels * pixel));
		painter.drawEllipse(QPointF(*m_mouse), kRingPixels * pixel, kRingPixels * pixel);
		painter.restore();
	}

	QCursor LabelTool::cursor() const
	{
		return QCursor(Qt::CrossCursor);
	}

	QString LabelTool::statusHint() const
	{
		QString what;
		switch (m_kind)
		{
		case Label::Kind::PageReference:
			what = QCoreApplication::translate("CircuitSimulator::LabelTool", "Page reference");
			break;
		case Label::Kind::Potential:
			what = QCoreApplication::translate("CircuitSimulator::LabelTool", "Potential");
			break;
		default:
			what = QCoreApplication::translate("CircuitSimulator::LabelTool", "Net label");
			break;
		}
		if (!m_name.isEmpty())
			return QCoreApplication::translate("CircuitSimulator::LabelTool", "%1 %2 (turned %3 degrees): click a wire or pin to place it, R to rotate; Esc or right-click returns to Select")
				.arg(what, m_name)
				.arg(m_rotation);
		return QCoreApplication::translate("CircuitSimulator::LabelTool", "%1 (turned %2 degrees): click a wire or pin, type the name, Enter places it; R to rotate; Esc or right-click returns to Select")
			.arg(what)
			.arg(m_rotation);
	}
}
