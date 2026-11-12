// @file OperateTool.h
// @brief The operate tool v0 (05-editor-architecture, section 6): in simulation mode a left click on a part works
// its mouse-bound actions through sim.input, as in the web app's mousedown while running.
#pragma once

#include "commands/ProjectSession.h"
#include "ui/SheetTool.h"
#include <QPointF>
#include <QStringList>

namespace CircuitSimulator
{
	// Press on a part: every action whose binding (the instance's, else the definition's default) has a mouse
	// source is sent as sim.input, target `#<instance>.<action>`. Hold: set true on press and false on release
	// (wherever the mouse is then). Toggle: one toggle per press. A press on empty space pans the sheet.
	// In edit mode, and on a block other than the project's root (v0), it takes nothing.
	class CIRCUIT_SIMULATOR_API OperateTool : public SheetTool
	{
	public:
		explicit OperateTool(ProjectSession& session);

		void deactivate(SheetView& view) override;	// releases held actions
		bool mousePress(SheetView& view, QMouseEvent* event) override;
		bool mouseMove(SheetView& view, QMouseEvent* event) override;
		bool mouseRelease(SheetView& view, QMouseEvent* event) override;
		QCursor cursor() const override;
		QString statusHint() const override;

	private:
		void releaseHeld();

		ProjectSession& m_session;
		QStringList m_held;	// hold targets set true by the current press
		bool m_panning = false;
		QPointF m_panFrom;
	};
}
