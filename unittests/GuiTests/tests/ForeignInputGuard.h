// @file ForeignInputGuard.h
// @brief GuiTests helper (T-098, I-020): keeps the real mouse, keyboard and window activation out of a test that drives
// its widgets with synthetic events; shows a test window and waits until the platform has exposed it; tool tips
// without the system's effect (I-036).
#pragma once

#include <QAbstractSpinBox>
#include <QApplication>
#include <QDialog>
#include <QEvent>
#include <QPointer>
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

	// I-056: makes the window of `widget` the active window and waits until the platform reports it. Under load (Debug)
	// the activation of a freshly shown window arrives late; until then no widget of it has the focus (hasFocus() is
	// false, setFocus() only remembers the focus child) and a focus-out commits nothing. False when not active in time.
	inline bool activateAndWait(QWidget& widget, int timeoutMs = 3000)
	{
		QPointer<QWidget> window(widget.window());
		if (QApplication::activeWindow() == window)
			return true;
		window->raise();
		window->activateWindow();
		return UnitTest::Gui::waitFor([&window]() {
			QApplication::processEvents();
			return window && QApplication::activeWindow() == window;
		}, timeoutMs);
	}

	// I-056: waits until `widget` has the keyboard focus, activating its window first (a one-shot hasFocus() check races
	// the activation). Gives no focus itself: what the test asserts (the app moved the focus there) stays asserted.
	inline bool waitForFocus(QWidget* widget, int timeoutMs = 5000)
	{
		QPointer<QWidget> target(widget);
		if (!target)
			return false;
		activateAndWait(*target);
		return UnitTest::Gui::waitFor([&target]() {
			QApplication::processEvents();
			return target && target->hasFocus();
		}, timeoutMs);
	}

	// I-056: types `value` into the spin box and commits it deterministically, so its editingFinished handler runs exactly
	// once. UnitTest::Gui::setSpinValue commits by focus-out, which needs the active window (activated first); when the
	// focus-out committed nothing (the activation was refused or lost) Return commits instead, as a user's Enter does.
	// Return is not used inside a QDialog (it would press the default button): there the call fails. True when the
	// spin box committed and shows `value`.
	template <class Spin, class Value>
	inline bool commitSpinValue(Spin* spin, Value value)
	{
		if (!spin)
			return false;
		activateAndWait(*spin);
		int finished = 0;
		const QMetaObject::Connection counter = QObject::connect(spin, &QAbstractSpinBox::editingFinished, [&finished]() { ++finished; });
		QPointer<Spin> alive(spin);
		UnitTest::Gui::setSpinValue(spin, value);
		bool inDialog = false;
		for (QWidget* parent = alive ? alive->parentWidget() : nullptr; parent && !inDialog; parent = parent->parentWidget())
			inDialog = qobject_cast<QDialog*>(parent) != nullptr;
		if (alive && finished == 0 && !inDialog)
			UnitTest::Gui::keyClick(alive, Qt::Key_Return);
		if (!alive)
			return finished > 0;
		QObject::disconnect(counter);
		return finished > 0 && qAbs(double(alive->value()) - double(value)) < 1e-9;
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
