// @file OperateTool.cpp
// @brief OperateTool: mouse-bound actions of the part under the cursor to sim.input; pan on empty space.
#include "ui/OperateTool.h"
#include "ui/SheetView.h"
#include <QCoreApplication>
#include <QMouseEvent>

namespace CircuitSimulator
{
	OperateTool::OperateTool(ProjectSession& session)
		: m_session(session)
	{}

	void OperateTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
		releaseHeld();
		m_panning = false;
	}

	bool OperateTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		const CommandContext& context = m_session.context();
		if (event->button() != Qt::LeftButton || !context.simulating() || view.block() != context.project.root)
			return false;
		releaseHeld();	// a second button while one is held

		const Definition* block = context.project.definition(view.block());
		const Instance* instance = block ? block->instance(view.elementAt(event->position())) : nullptr;
		const Definition* part = instance ? context.project.definition(instance->definition) : nullptr;
		bool operated = false;
		if (part)
		{
			for (const ActionDecl& action : part->actions)
			{
				const auto custom = instance->actions.find(action.key);
				const ActionBinding& binding = custom != instance->actions.end() ? custom->second : action.defaultBinding;
				for (const ActionSource& source : binding)
				{
					if (source.kind != ActionSource::Kind::Mouse)
						continue;
					const QString target = QStringLiteral("#%1.%2").arg(instance->id()).arg(action.key);
					if (source.mode == ActionSource::Mode::Hold)
					{
						if (m_session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true } }).ok)
							m_held.append(target);
					}
					else
						m_session.run(QStringLiteral("sim.input"), { { "target", target }, { "kind", QStringLiteral("toggle") } });
					operated = true;
					break;	// one mouse source per action is enough
				}
			}
		}
		if (!operated)
		{
			m_panning = true;
			m_panFrom = event->position();
		}
		event->accept();
		return true;
	}

	bool OperateTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		if (!m_panning)
			return false;
		view.setOrigin(view.origin() - (event->position() - m_panFrom) / view.pixelsPerGrid());
		m_panFrom = event->position();
		event->accept();
		return true;
	}

	bool OperateTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		if (event->button() != Qt::LeftButton || (m_held.isEmpty() && !m_panning))
			return false;
		releaseHeld();
		m_panning = false;
		event->accept();
		return true;
	}

	void OperateTool::releaseHeld()
	{
		if (m_session.context().simulating())
			for (const QString& target : m_held)
				m_session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", false } });
		m_held.clear();
	}

	QCursor OperateTool::cursor() const
	{
		return QCursor(Qt::PointingHandCursor);
	}

	QString OperateTool::statusHint() const
	{
		return QCoreApplication::translate("CircuitSimulator::OperateTool", "Click a part to operate it; drag empty space to pan");
	}
}
