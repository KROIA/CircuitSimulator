// @file KeyRouting.h
// @brief GuiTests helper shared by the tests that press keys: a key press routed as Qt's shortcut handling does.
#pragma once

#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QWidget>
#include "ForeignInputGuard.h"

namespace KeyRoutingTestHelpers
{
	// A key press as Qt routes it: the focus widget gets ShortcutOverride first; when it does not claim the key, an
	// enabled action of `window` with that shortcut is triggered (true) and the focus widget gets nothing. Otherwise
	// the focus widget gets the key press (false). UnitTest::Gui::keyClick sends the key to the widget only.
	inline bool pressKey(QWidget& window, QWidget& focus, const QKeySequence& sequence)
	{
		const QKeyCombination combination = sequence[0];
		QKeyEvent override(QEvent::ShortcutOverride, combination.key(), combination.keyboardModifiers());
		override.ignore();
		QApplication::sendEvent(&focus, &override);
		if (!override.isAccepted())
			for (QAction* action : window.actions())
				if (action->isEnabled() && action->shortcuts().contains(sequence))	// also a second key (T-094)
				{
					action->trigger();
					QApplication::processEvents();
					return true;
				}
		QKeyEvent press(QEvent::KeyPress, combination.key(), combination.keyboardModifiers());
		QApplication::sendEvent(&focus, &press);
		QApplication::processEvents();
		return false;
	}
}

// Qt Gui's entry for a key press as the platform delivers it (QtTest's keyClick uses the same function,
// qtestkeyboard.h): ShortcutOverride to the object, then the application's shortcut map.
Q_GUI_EXPORT bool qt_sendShortcutOverrideEvent(QObject* o, ulong timestamp, int k, Qt::KeyboardModifiers mods, const QString& text = QString(),
											   bool autorep = false, ushort count = 1);

namespace KeyRoutingTestHelpers
{
	// A real key click on `focus` in the test's own `window`, as QTest::keyClick sends it (I-013): the window becomes the
	// application's active window (inside Qt only, no system input), `focus` gets the focus, then the key goes through
	// Qt's shortcut map (ShortcutOverride, shortcut context, enabled state, ambiguity) and, when no shortcut takes it,
	// to the focus widget as a press. True when a shortcut took it.
	inline bool realKeyClick(QWidget& window, QWidget& focus, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QT_WARNING_PUSH
		QT_WARNING_DISABLE_DEPRECATED
		QApplication::setActiveWindow(&window);	// what the platform does when the window is activated
		QT_WARNING_POP
		focus.setFocus(Qt::OtherFocusReason);
		QApplication::processEvents();
		QWidget* target = QApplication::focusWidget() ? QApplication::focusWidget() : &focus;
		const ForeignInputGuardTestHelpers::ForeignInputGuard::PassKeys pass;	// the platform's path sends it as spontaneous
		const bool taken = qt_sendShortcutOverrideEvent(target, 0, key, modifiers);
		if (!taken)
		{
			QKeyEvent press(QEvent::KeyPress, key, modifiers);
			QApplication::sendEvent(target, &press);
		}
		QKeyEvent release(QEvent::KeyRelease, key, modifiers);
		QApplication::sendEvent(target, &release);
		QApplication::processEvents();
		return taken;
	}
}
