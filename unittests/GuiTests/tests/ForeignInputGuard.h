// @file ForeignInputGuard.h
// @brief GuiTests helper (T-098, I-020): keeps the real mouse, keyboard and window activation out of a test that drives
// its widgets with synthetic events; shows a test window and waits until the platform has exposed it; tool tips
// without the system's effect (I-036).
#pragma once

#include <QApplication>
#include <QEvent>
#include <QFocusEvent>
#include <QObject>
#include <QWidget>
#include <QWindow>
#include "UnitTest_Gui.h"

namespace ForeignInputGuardTestHelpers
{
	// While it lives, the application drops the input that does not come from the test:
	// - mouse, wheel and hover events from the window system (spontaneous): the real mouse over a test window moves the
	//   keyboard cursor, the session's cursor and hover marks;
	// - Enter and Leave (except one the test sends through sendCrossing): a window shown on top or the real mouse
	//   crossing the view moves the session's cursor to the middle of the view;
	// - focus changes because the window lost or got the activation (another program's window, a click elsewhere): a
	//   line edit that loses the focus commits what is typed so far;
	// - key and input-method events from the window system (I-020): a test window shown while the user types in another
	//   program can become the foreground window and get the keys (Esc discards a wire chain, letters run shortcuts).
	//   The spontaneous ShortcutOverride is taken too, so a real key runs no shortcut of the window either.
	// The synthetic events of the test (QApplication::sendEvent, UnitTest::Gui) are not spontaneous and pass. A test
	// key that goes through the platform's shortcut path on purpose (KeyRoutingTestHelpers::realKeyClick) passes
	// while a PassKeys lives.
	class ForeignInputGuard : public QObject
	{
	public:
		// While it lives, spontaneous key events pass (the test sends them itself).
		class PassKeys
		{
		public:
			PassKeys()
			{
				++s_passKeys;
			}
			~PassKeys()
			{
				--s_passKeys;
			}
			PassKeys(const PassKeys&) = delete;
			PassKeys& operator=(const PassKeys&) = delete;
		};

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

		// Sends an Enter or Leave of the test to `receiver`; the guard drops all others (I-029).
		static void sendCrossing(QObject& receiver, QEvent& event)
		{
			++s_passCrossing;
			QApplication::sendEvent(&receiver, &event);
			--s_passCrossing;
		}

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
				if (s_passCrossing == 0)
					return true;
				break;
			case QEvent::KeyPress:
			case QEvent::KeyRelease:
			case QEvent::ShortcutOverride:
			case QEvent::InputMethod:
				if (event->spontaneous() && s_passKeys == 0)
					return true;
				break;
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

	private:
		static inline int s_passKeys = 0;
		static inline int s_passCrossing = 0;
	};

	// Shows `window` and waits until the platform has exposed it (I-020): UnitTest::Gui::showAndWait returns once the
	// window is mapped, and on a loaded machine the first expose, resize and activation then arrive while the test
	// already clicks. False when it is not exposed in time.
	inline bool showExposed(QWidget& window, int timeoutMs = 15000)
	{
		if (!UnitTest::Gui::showAndWait(&window, timeoutMs))
			return false;
		return UnitTest::Gui::waitFor([&window]() {
			QApplication::processEvents();
			return window.windowHandle() && window.windowHandle()->isExposed();
		}, timeoutMs);
	}

	// While it lives, QToolTip shows a tip at once (I-036). Qt takes the tool tip effect from the Windows settings: with
	// "slide" on, QToolTip::showText rolls the tip in on a timer and its QTipLabel is hidden until the roll ends, so a
	// test that only processes events never sees it. The previous effect settings are restored.
	class InstantToolTips
	{
	public:
		InstantToolTips()
			: m_fade(QApplication::isEffectEnabled(Qt::UI_FadeTooltip))
			, m_animate(QApplication::isEffectEnabled(Qt::UI_AnimateTooltip))
		{
			QApplication::setEffectEnabled(Qt::UI_FadeTooltip, false);
			QApplication::setEffectEnabled(Qt::UI_AnimateTooltip, false);
		}
		~InstantToolTips()
		{
			QApplication::setEffectEnabled(Qt::UI_FadeTooltip, m_fade);
			QApplication::setEffectEnabled(Qt::UI_AnimateTooltip, m_animate);
		}
		InstantToolTips(const InstantToolTips&) = delete;
		InstantToolTips& operator=(const InstantToolTips&) = delete;

	private:
		bool m_fade;
		bool m_animate;
	};
}
