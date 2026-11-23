// @file SheetTool.cpp
// @brief The default tool: takes no input and draws nothing, so the view only pans and zooms.
#include "ui/SheetTool.h"
#include <QCoreApplication>

namespace CircuitSimulator
{
	void SheetTool::activate(SheetView& view)
	{
		CS_UNUSED(view);
	}

	void SheetTool::deactivate(SheetView& view)
	{
		CS_UNUSED(view);
	}

	bool SheetTool::mousePress(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		CS_UNUSED(event);
		return false;
	}

	bool SheetTool::mouseMove(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		CS_UNUSED(event);
		return false;
	}

	bool SheetTool::mouseRelease(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		CS_UNUSED(event);
		return false;
	}

	bool SheetTool::mouseDoubleClick(SheetView& view, QMouseEvent* event)
	{
		CS_UNUSED(view);
		CS_UNUSED(event);
		return false;
	}

	bool SheetTool::keyPress(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		CS_UNUSED(event);
		return false;
	}

	bool SheetTool::keyRelease(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		CS_UNUSED(event);
		return false;
	}

	bool SheetTool::shortcutOverride(SheetView& view, QKeyEvent* event)
	{
		CS_UNUSED(view);
		CS_UNUSED(event);
		return false;
	}

	bool SheetTool::wheel(SheetView& view, QWheelEvent* event)
	{
		CS_UNUSED(view);
		CS_UNUSED(event);
		return false;
	}

	void SheetTool::mouseLeave(SheetView& view)
	{
		CS_UNUSED(view);
	}

	void SheetTool::paintOverlay(const SheetView& view, QPainter& painter) const
	{
		CS_UNUSED(view);
		CS_UNUSED(painter);
	}

	const Definition* SheetTool::previewBlock() const
	{
		return nullptr;
	}

	QCursor SheetTool::cursor() const
	{
		return QCursor(Qt::ArrowCursor);
	}

	QString SheetTool::statusHint() const
	{
		return QCoreApplication::translate("CircuitSimulator::SheetTool", "Middle button: pan, wheel: zoom, F: fit");
	}

	QString SheetTool::toolTip(const SheetView& view, const QPointF& position) const
	{
		CS_UNUSED(view);
		CS_UNUSED(position);
		return QString();
	}
}
