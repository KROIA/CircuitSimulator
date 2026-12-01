// @file TST_keyboard.h
// @brief Keyboard-only operation (T-056): the sheet view's keyboard cursor (arrows, Enter as a click through the
// tool), Ctrl+arrows move the selection, F6 and Tab move between the panes with a focus frame, and a lamp circuit
// drawn, wired and simulated with keys only. Keys are routed as in the app (KeyRouting.h); no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QToolBar>
#include <cmath>
#include <cstdlib>

namespace KeyboardTestHelpers
{
	using namespace CircuitSimulator;
	using KeyRoutingTestHelpers::pressKey;

	inline QPoint nearest(const QPointF& grid)
	{
		return QPoint(int(std::lround(grid.x())), int(std::lround(grid.y())));
	}

	// The key to the window's focus widget (the view when nothing has the focus yet).
	inline bool key(MainWindow& window, const QKeySequence& sequence)
	{
		QWidget* focus = window.focusWidget() ? window.focusWidget() : &window.sheetView();
		return pressKey(window, *focus, sequence);
	}

	// Enter down and up on the view: a click at the keyboard cursor.
	inline void enter(MainWindow& window, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		SheetView& view = window.sheetView();
		pressKey(window, view, QKeySequence(QKeyCombination(modifiers, Qt::Key_Return)));
		QKeyEvent up(QEvent::KeyRelease, Qt::Key_Return, modifiers);
		QApplication::sendEvent(&view, &up);
		QApplication::processEvents();
	}

	// Moves the keyboard cursor with the arrow keys (Shift+arrow while 5 or more steps are left).
	inline void moveCursorTo(MainWindow& window, const QPoint& target)
	{
		SheetView& view = window.sheetView();
		for (int guard = 0; guard < 500 && view.cursorGrid() != target; ++guard)
		{
			const QPoint delta = target - view.cursorGrid();
			const bool horizontal = delta.x() != 0;
			const int distance = std::abs(horizontal ? delta.x() : delta.y());
			const Qt::Key arrow = horizontal ? (delta.x() > 0 ? Qt::Key_Right : Qt::Key_Left) : (delta.y() > 0 ? Qt::Key_Down : Qt::Key_Up);
			pressKey(window, view, QKeySequence(QKeyCombination(distance >= SheetView::kCursorBigStep ? Qt::ShiftModifier : Qt::NoModifier, arrow)));
		}
	}

	inline bool claims(SheetView& view, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QKeyEvent event(QEvent::ShortcutOverride, key, modifiers);
		event.ignore();
		QApplication::sendEvent(&view, &event);
		return event.isAccepted();
	}

	inline const Instance* instanceAt(MainWindow& window, const QPoint& position)
	{
		const CommandContext& context = window.session().context();
		const Definition* block = context.project.definition(context.project.root);
		if (block)
			for (const Sheet& sheet : block->sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.position == position)
						return &instance;
		return nullptr;
	}

	inline QDockWidget* dock(MainWindow& window, const char* name)
	{
		return window.findChild<QDockWidget*>(QStringLiteral("dock.") + QString::fromLatin1(name));
	}

	inline bool flag(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok && result.data.toBool();
	}

	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.openProject(QStringLiteral(":/examples/latch.csim"));
	}
}

class TST_keyboard : public UnitTest::Test
{
	TEST_CLASS(TST_keyboard)
public:
	TST_keyboard()
		: Test("TST_keyboard")
	{
		ADD_TEST(TST_keyboard::cursorFollowsMouseAndArrows);
		ADD_TEST(TST_keyboard::enterSelectsAtCursor);
		ADD_TEST(TST_keyboard::ctrlArrowsMoveSelection);
		ADD_TEST(TST_keyboard::f6AndTabCyclePanes);
		ADD_TEST(TST_keyboard::reservedKeys);
		ADD_TEST(TST_keyboard::lampCircuitWithKeysOnly);
		ADD_TEST(TST_keyboard::cursorHiddenWhileSimulating);
	}

private:
	TEST_FUNCTION(cursorFollowsMouseAndArrows)
	{
		TEST_START;
		using namespace KeyboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// T-098: the real mouse and activation stay out

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		view.setFocus();

		// The mouse moves the keyboard cursor (and the session's cursor, where paste goes).
		const QPointF at = view.toViewport(QPointF(10.2, 9.8));
		QMouseEvent move(QEvent::MouseMove, at, view.mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(&view, &move);
		TEST_COMPARE(view.cursorGrid(), QPoint(10, 10));
		TEST_COMPARE(window.session().context().cursor, QPoint(10, 10));

		// Arrows move it by one grid step, Shift+arrow by five; the view claims them from the window.
		TEST_ASSERT(claims(view, Qt::Key_Left));
		TEST_ASSERT(claims(view, Qt::Key_Down, Qt::ShiftModifier));
		TEST_ASSERT(claims(view, Qt::Key_Return));
		TEST_ASSERT(!claims(view, Qt::Key_Left, Qt::ControlModifier));	// Ctrl+arrows are edit.nudge*
		TEST_ASSERT(!pressKey(window, view, QKeySequence(Qt::Key_Right)));
		TEST_COMPARE(view.cursorGrid(), QPoint(11, 10));
		TEST_ASSERT(!pressKey(window, view, QKeySequence(Qt::SHIFT | Qt::Key_Down)));
		TEST_COMPARE(view.cursorGrid(), QPoint(11, 15));
		TEST_ASSERT(!pressKey(window, view, QKeySequence(Qt::Key_Up)));
		TEST_ASSERT(!pressKey(window, view, QKeySequence(Qt::Key_Left)));
		TEST_COMPARE(view.cursorGrid(), QPoint(10, 14));
		TEST_COMPARE(window.session().context().cursor, QPoint(10, 14));

		// Far away: the view pans to keep the cursor inside.
		view.setCursorGrid(QPoint(200, 14));
		const QPointF shown = view.toViewport(QPointF(200, 14));
		TEST_ASSERT(view.rect().contains(shown.toPoint()));
	}

	TEST_FUNCTION(enterSelectsAtCursor)
	{
		TEST_START;
		using namespace KeyboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		view.setFocus();
		const CommandContext& context = window.session().context();

		const std::optional<QPointF> s1 = view.viewportPosition(QStringLiteral("S1"));
		const std::optional<QPointF> k1 = view.viewportPosition(QStringLiteral("K1"));
		TEST_ASSERT(s1 && k1);
		if (!s1 || !k1)
			return;
		const Id s1Id = view.elementAt(*s1);
		const Id k1Id = view.elementAt(*k1);
		TEST_ASSERT(s1Id != 0 && k1Id != 0 && s1Id != k1Id);

		// Enter: a click at the cursor through the select tool.
		moveCursorTo(window, nearest(view.toGrid(*s1)));
		TEST_ASSERT(view.elementAt(view.toViewport(QPointF(view.cursorGrid()))) == s1Id);
		enter(window);
		TEST_ASSERT(context.selection == std::vector<Id>{ s1Id });
		// Ctrl+Enter adds, as Ctrl+click.
		moveCursorTo(window, nearest(view.toGrid(*k1)));
		enter(window, Qt::ControlModifier);
		TEST_COMPARE(context.selection.size(), std::size_t(2));
		// Enter on empty space clears the selection; Esc keeps its meaning.
		enter(window);
		TEST_ASSERT(context.selection == std::vector<Id>{ k1Id });	// a plain click on a selected part keeps just it
		moveCursorTo(window, QPoint(-20, -20));
		enter(window);
		TEST_ASSERT(context.selection.empty());
		window.session().setSelection({ s1Id });
		TEST_ASSERT(!pressKey(window, view, QKeySequence(Qt::Key_Escape)));
		TEST_ASSERT(context.selection.empty());
	}

	TEST_FUNCTION(ctrlArrowsMoveSelection)
	{
		TEST_START;
		using namespace KeyboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		view.setFocus();
		const Instance* coil = instanceAt(window, { 8, 17 });
		TEST_ASSERT(coil != nullptr);
		if (!coil)
			return;
		const Id id = coil->id();
		QAction* right = window.actionHub().action(QStringLiteral("edit.nudgeRight"));
		TEST_ASSERT(right && right->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_Right));
		TEST_ASSERT(!right->isEnabled());	// nothing selected
		window.session().setSelection({ id });
		TEST_ASSERT(right->isEnabled());

		const int steps = window.session().undoStack().count();
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_Right)));	// the window's action
		TEST_ASSERT(instanceAt(window, { 9, 17 }) && instanceAt(window, { 9, 17 })->id() == id);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_Up)));
		TEST_ASSERT(instanceAt(window, { 9, 16 }) && instanceAt(window, { 9, 16 })->id() == id);
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_Left)));
		TEST_ASSERT(pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_Down)));
		TEST_ASSERT(instanceAt(window, { 8, 17 }) && instanceAt(window, { 8, 17 })->id() == id);
		TEST_COMPARE(window.session().undoStack().count(), steps + 4);	// one undo step each
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(instanceAt(window, { 8, 16 }) && instanceAt(window, { 8, 16 })->id() == id);
	}

	TEST_FUNCTION(f6AndTabCyclePanes)
	{
		TEST_START;
		using namespace KeyboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		for (const char* panel : { "library", "properties", "messages" })
			TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.") + QString::fromLatin1(panel), { { "visible", true } }).ok);
		QApplication::processEvents();
		SheetView& view = window.sheetView();
		const Instance* coil = instanceAt(window, { 8, 17 });
		TEST_ASSERT(coil != nullptr);
		if (!coil)
			return;
		window.session().setSelection({ coil->id() });	// the Properties panel has fields
		QApplication::processEvents();
		view.setFocus();

		QWidget* ribbon = window.findChild<QToolBar*>(QStringLiteral("ribbon"));
		QWidget* library = dock(window, "library");
		QWidget* properties = dock(window, "properties");
		QWidget* messages = dock(window, "messages");
		TEST_ASSERT(ribbon && library && properties && messages);
		QWidget* frame = window.findChild<QWidget*>(QStringLiteral("focusFrame"));
		TEST_ASSERT(frame != nullptr);
		if (!frame)
			return;

		// F6 forwards, with the frame on the pane that has the focus.
		const QList<QWidget*> forward = { properties, messages, ribbon, library, &view };
		for (QWidget* pane : forward)
		{
			TEST_ASSERT(key(window, QKeySequence(Qt::Key_F6)));
			TEST_ASSERT(window.focusedPane() == pane);
			TEST_ASSERT(pane == window.focusWidget() || pane->isAncestorOf(window.focusWidget()));
			TEST_ASSERT(frame->isVisible());
			TEST_COMPARE(frame->geometry(), QRect(pane->mapTo(&window, QPoint(0, 0)), pane->size()));
		}
		// Shift+F6 backwards.
		TEST_ASSERT(key(window, QKeySequence(Qt::SHIFT | Qt::Key_F6)));
		TEST_ASSERT(window.focusedPane() == library);
		TEST_ASSERT(key(window, QKeySequence(Qt::SHIFT | Qt::Key_F6)));
		TEST_ASSERT(window.focusedPane() == ribbon);
		// A hidden panel is skipped.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", false } }).ok);
		QApplication::processEvents();
		view.setFocus();
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_F6)));
		TEST_ASSERT(window.focusedPane() == messages);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		QApplication::processEvents();

		// Tab from the sheet goes to the Properties panel, Shift+Tab to the component browser.
		view.setFocus();
		QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
		QApplication::sendEvent(&view, &tab);
		TEST_ASSERT(window.focusedPane() == properties);
		view.setFocus();
		QKeyEvent backtab(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
		QApplication::sendEvent(&view, &backtab);
		TEST_ASSERT(window.focusedPane() == library);
	}

	TEST_FUNCTION(reservedKeys)
	{
		TEST_START;
		using namespace KeyboardTestHelpers;

		MainWindow window;
		AppSettingsStore& settings = AppSettingsStore::instance();
		// No command or part of the window has a navigation key.
		for (QAction* action : window.actions())
			for (const QKeySequence& sequence : action->shortcuts())	// a navigation command's second key too (T-094)
				TEST_ASSERT_M(!AppSettingsStore::isReservedShortcut(sequence), action->objectName().toStdString());
		TEST_ASSERT(AppSettingsStore::isReservedShortcut(QKeySequence(Qt::Key_Left)));
		TEST_ASSERT(AppSettingsStore::isReservedShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Up)));
		TEST_ASSERT(AppSettingsStore::isReservedShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return)));
		TEST_ASSERT(!AppSettingsStore::isReservedShortcut(QKeySequence(Qt::CTRL | Qt::Key_Left)));
		TEST_ASSERT(!AppSettingsStore::isReservedShortcut(QKeySequence(Qt::Key_F6)));
		// The settings refuse them.
		const QKeySequence fit = settings.shortcut(QStringLiteral("view.fit"));
		QString clash;
		TEST_ASSERT(!settings.setShortcut(QStringLiteral("view.fit"), QKeySequence(Qt::Key_Down), &clash));
		TEST_ASSERT(!clash.isEmpty());
		TEST_COMPARE(settings.shortcut(QStringLiteral("view.fit")), fit);
		// The new commands are in the shortcut table.
		TEST_COMPARE(settings.shortcut(QStringLiteral("view.nextPanel")), QKeySequence(Qt::Key_F6));
		TEST_COMPARE(settings.shortcut(QStringLiteral("edit.nudgeLeft")), QKeySequence(Qt::CTRL | Qt::Key_Left));
	}

	TEST_FUNCTION(lampCircuitWithKeysOnly)
	{
		TEST_START;
		using namespace KeyboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ProjectSession& session = window.session();
		session.setThreaded(false);	// sim.advance drives the time
		SheetView& view = window.sheetView();
		view.setFocus();

		// A new project (Ctrl+N); the keyboard cursor starts in the middle of the view.
		TEST_ASSERT(key(window, QKeySequence(Qt::CTRL | Qt::Key_N)));
		const CommandContext& context = session.context();
		TEST_ASSERT(!context.project.root.isNull());
		const QPoint supply = view.cursorGrid();
		const QPoint lamp = supply + QPoint(6, 0);

		// The DC supply (key 1) and the lamp (key L), each placed with Enter; Esc leaves the place tool.
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_1)));
		TEST_ASSERT(dynamic_cast<PlaceTool*>(&view.tool()) != nullptr);
		enter(window);
		TEST_ASSERT(instanceAt(window, supply) != nullptr);
		TEST_ASSERT(!key(window, QKeySequence(Qt::Key_Escape)));
		TEST_ASSERT(dynamic_cast<SelectTool*>(&view.tool()) != nullptr);
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_L)));
		moveCursorTo(window, lamp);
		enter(window);
		const Instance* placedLamp = instanceAt(window, lamp);
		TEST_ASSERT(placedLamp != nullptr);
		TEST_ASSERT(!key(window, QKeySequence(Qt::Key_Escape)));
		if (!placedLamp)
			return;
		const Definition* block = context.project.definition(context.project.root);
		const Device* device = block ? block->device(placedLamp->device()) : nullptr;
		TEST_ASSERT(device != nullptr && !device->tag.isEmpty());
		if (!device)
			return;
		const QString lampTag = device->tag;

		// Two wires with the wire tool (W): Enter at the start, Enter at the end, a pin, completes the wire (T-093).
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_W)));
		WireTool* wire = dynamic_cast<WireTool*>(&view.tool());
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		const int before = session.undoStack().count();
		moveCursorTo(window, supply + QPoint(0, -2));
		enter(window);
		TEST_ASSERT(wire->start() == supply + QPoint(0, -2));
		moveCursorTo(window, lamp + QPoint(0, -2));
		enter(window);
		TEST_ASSERT(!wire->start().has_value());
		moveCursorTo(window, supply + QPoint(0, 2));
		enter(window);
		moveCursorTo(window, lamp + QPoint(0, 2));
		enter(window);
		TEST_ASSERT(!wire->start().has_value());
		TEST_COMPARE(session.undoStack().count(), before + 2);
		TEST_ASSERT(!key(window, QKeySequence(Qt::Key_Escape)));	// back to select
		TEST_ASSERT(dynamic_cast<SelectTool*>(&view.tool()) != nullptr);

		// Space starts the simulation; the lamp lights.
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(context.simulating());
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		QApplication::processEvents();
		TEST_ASSERT_M(flag(session, lampTag + QStringLiteral(".on")), lampTag.toStdString() + ".on");
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));	// and stops it
		TEST_ASSERT(!context.simulating());
	}

	// T-214: while simulating, the keyboard cursor is not drawn until an arrow key; a mouse move hides it again, and
	// Enter still operates the part at the cursor (S2 of the latch pulls K1 in).
	TEST_FUNCTION(cursorHiddenWhileSimulating)
	{
		TEST_START;
		using namespace KeyboardTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		view.setFocus();
		TEST_ASSERT(ForeignInputGuardTestHelpers::waitForFocus(&view));
		TEST_ASSERT_M(view.keyboardCursorShown(), "shown in edit mode");

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.05 } }).ok);
		QApplication::processEvents();
		TEST_ASSERT(view.frame() != nullptr);
		TEST_ASSERT_M(!view.keyboardCursorShown(), "hidden once the simulation runs");

		// An arrow shows it (and moves it), the mouse hides it.
		const QPoint before = view.cursorGrid();
		TEST_ASSERT(!pressKey(window, view, QKeySequence(Qt::Key_Right)));
		TEST_COMPARE(view.cursorGrid(), before + QPoint(1, 0));
		TEST_ASSERT_M(view.keyboardCursorShown(), "an arrow shows it");
		const QPointF at = view.toViewport(QPointF(view.cursorGrid()) + QPointF(3.2, 2.1));
		QMouseEvent move(QEvent::MouseMove, at, view.mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(&view, &move);
		TEST_ASSERT_M(!view.keyboardCursorShown(), "the mouse hides it");
		QMouseEvent again(QEvent::MouseMove, at, view.mapToGlobal(at), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
		QApplication::sendEvent(&view, &again);
		TEST_ASSERT(!view.keyboardCursorShown());

		// Keyboard operation: the arrows to S2, Enter held pulls K1 in.
		const std::optional<QPointF> s2 = view.viewportPosition(QStringLiteral("S2"));
		TEST_ASSERT(s2.has_value());
		if (!s2)
			return;
		moveCursorTo(window, nearest(view.toGrid(*s2)));
		TEST_ASSERT(view.keyboardCursorShown());
		TEST_ASSERT(!flag(session, QStringLiteral("K1.on")));
		pressKey(window, view, QKeySequence(Qt::Key_Return));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		QKeyEvent up(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
		QApplication::sendEvent(&view, &up);
		QApplication::processEvents();
		TEST_ASSERT_M(flag(session, QStringLiteral("K1.on")), "Enter at S2 starts K1");
		TEST_ASSERT(view.keyboardCursorShown());

		// After the simulation the cursor shows again with the focus.
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
		TEST_ASSERT(view.frame() == nullptr);
		TEST_ASSERT(view.keyboardCursorShown());
	}
};

TEST_INSTANTIATE(TST_keyboard);
