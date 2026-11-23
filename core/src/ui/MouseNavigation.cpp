// @file MouseNavigation.cpp
// @brief MouseNavigation: bound mouse buttons run the navigation commands.
#include "ui/MouseNavigation.h"
#include "ui/ActionHub.h"
#include "ui/AppSettingsStore.h"
#include <QCoreApplication>
#include <QDockWidget>
#include <QMouseEvent>
#include <QWidget>

namespace CircuitSimulator
{
	MouseNavigation::MouseNavigation(QWidget& window, ActionHub& hub)
		: QObject(&hub)	// gone with the hub
		, m_window(window)
		, m_hub(hub)
	{
		QCoreApplication::instance()->installEventFilter(this);
	}

	MouseNavigation::~MouseNavigation()
	{
		if (QCoreApplication* application = QCoreApplication::instance())
			application->removeEventFilter(this);
	}

	bool MouseNavigation::inWindow(const QWidget* widget) const
	{
		for (; widget; widget = widget->parentWidget())
		{
			if (widget == &m_window)
				return true;
			if (widget->isWindow() && !qobject_cast<const QDockWidget*>(widget))
				return false;	// a dialog, a menu or another window
		}
		return false;
	}

	bool MouseNavigation::eventFilter(QObject* watched, QEvent* event)
	{
		const QEvent::Type type = event->type();
		if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonDblClick && type != QEvent::MouseButtonRelease)
			return false;
		const QMouseEvent* mouse = static_cast<const QMouseEvent*>(event);
		if (mouse->button() == Qt::NoButton || !watched->isWidgetType() || !inWindow(static_cast<QWidget*>(watched)))
			return false;
		const QString id = AppSettingsStore::instance().commandForMouseButton(mouse->button());
		if (id.isEmpty())
			return false;
		event->accept();	// taken: no widget or tool sees it
		if (type != QEvent::MouseButtonRelease && m_hub.isEnabled(id))
			m_hub.run(id);
		return true;
	}
}
