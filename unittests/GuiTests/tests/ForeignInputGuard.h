// @file ForeignInputGuard.h
// @brief GuiTests helper (T-098): keeps the real mouse and window activation out of a test that drives its widgets
// with synthetic events.
#pragma once

#include <QApplication>
#include <QEvent>
#include <QFocusEvent>
#include <QObject>

namespace ForeignInputGuardTestHelpers
{
	// While it lives, the application drops the input that does not come from the test:
	// - mouse, wheel and hover events from the window system (spontaneous): the real mouse over a test window moves the
	//   keyboard cursor, the session's cursor and hover marks;
	// - Enter and Leave (the test sends none): a window shown on top or the real mouse crossing the view moves the
	//   session's cursor to the middle of the view;
	// - focus changes because the window lost or got the activation (another program's window, a click elsewhere): a
	//   line edit that loses the focus commits what is typed so far.
	// The synthetic events of the test (QApplication::sendEvent, UnitTest::Gui) are not spontaneous and pass.
	class ForeignInputGuard : public QObject
	{
	public:
		ForeignInputGuard()
		{
			qApp->installEventFilter(this);
		}
		~ForeignInputGuard() override
		{
			qApp->removeEventFilter(this);
		}
		ForeignInputGuard(const ForeignInputGuard&) = delete;
		ForeignInputGuard& operator=(const ForeignInputGuard&) = delete;

		bool eventFilter(QObject* watched, QEvent* event) override
		{
			switch (event->type())
			{
			case QEvent::MouseMove:
			case QEvent::MouseButtonPress:
			case QEvent::MouseButtonRelease:
			case QEvent::MouseButtonDblClick:
			case QEvent::Wheel:
			case QEvent::HoverEnter:
			case QEvent::HoverMove:
			case QEvent::HoverLeave:
			case QEvent::ContextMenu:
				if (event->spontaneous())
					return true;
				break;
			case QEvent::Enter:
			case QEvent::Leave:
				return true;
			case QEvent::FocusIn:
			case QEvent::FocusOut:
				if (static_cast<QFocusEvent*>(event)->reason() == Qt::ActiveWindowFocusReason)
					return true;
				break;
			default:
				break;
			}
			return QObject::eventFilter(watched, event);
		}
	};
}
