// @file KeyRouting.h
// @brief GuiTests helper shared by the tests that press keys: a key press routed as Qt's shortcut handling does.
#pragma once

#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QWidget>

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
