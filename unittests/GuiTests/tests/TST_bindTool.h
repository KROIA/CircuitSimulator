// @file TST_bindTool.h
// @brief The bind tool (T-043): B on a coil, Shift+click binds several contacts; a contact binds to a coil; renaming
// the device renames every bound contact's label; Esc, right click and a click on empty space return to select; the
// orange status bar; tool.bind and edit.unbind follow the selection. Latch example, unthreaded; no sleeps; synthetic
// input inside ForeignInputGuard, the window exposed before the first event (I-020).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_selectTool.h"
#include "tests/TST_wireAndPlaceTools.h"
#include <QAction>
#include <QApplication>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <memory>

namespace BindToolTestHelpers
{
	using namespace CircuitSimulator;

	// Moves to the instance's centre and clicks it with `modifiers`.
	inline void clickInstance(SheetView& view, Id instance, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
							  Qt::MouseButton button = Qt::LeftButton)
	{
		const QPointF at = view.viewportPosition(instance).value_or(QPointF(-1, -1));
		SelectToolTestHelpers::mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton, modifiers);
		SelectToolTestHelpers::mouse(view, QEvent::MouseButtonPress, at, button, button, modifiers);
		SelectToolTestHelpers::mouse(view, QEvent::MouseButtonRelease, at, button, Qt::NoButton, modifiers);
		QApplication::processEvents();
	}

	inline BindTool* bindTool(MainWindow& window)
	{
		return dynamic_cast<BindTool*>(&window.sheetView().tool());
	}

	inline Id deviceOf(MainWindow& window, Id instance)
	{
		const Definition* block = SelectToolTestHelpers::root(window);
		const Instance* found = block ? block->instance(instance) : nullptr;
		return found ? found->device() : Id(0);
	}

	// Selects `instance` and arms the bind tool through its action (key B).
	inline BindTool* arm(MainWindow& window, Id instance)
	{
		window.session().setSelection({ instance });
		QAction* bind = window.actionHub().action(QStringLiteral("tool.bind"));
		if (!bind || !bind->isEnabled() || !UnitTest::Gui::triggerAction(bind))
			return nullptr;
		return bindTool(window);
	}

	struct Latch
	{
		Id k1 = 0;
		Id t1 = 0;
		Id lamp = 0;
		Id contacts[3] = {};	// K1's: (12, 12), (18, 8), (24, 8)
		Id timerContact = 0;	// T1's: (30, 8)
	};

	inline Latch latchIds(MainWindow& window)
	{
		using WireAndPlaceTestHelpers::instanceAt;
		Latch latch;
		latch.k1 = instanceAt(window, { 8, 17 });
		latch.t1 = instanceAt(window, { 24, 15 });
		latch.lamp = instanceAt(window, { 30, 15 });
		latch.contacts[0] = instanceAt(window, { 12, 12 });
		latch.contacts[1] = instanceAt(window, { 18, 8 });
		latch.contacts[2] = instanceAt(window, { 24, 8 });
		latch.timerContact = instanceAt(window, { 30, 8 });
		return latch;
	}

	// K1's three contacts unbound (one edit.unbind), then bound again with B and Shift+click. True when all of it
	// went as expected.
	inline bool rebindK1Contacts(MainWindow& window, const Latch& latch)
	{
		ActionHub& hub = window.actionHub();
		QVariantList contacts;
		for (Id contact : latch.contacts)
			contacts.append(qulonglong(contact));
		if (!hub.run(QStringLiteral("edit.unbind"), { { "elements", contacts } }).ok)
			return false;
		const Id device = deviceOf(window, latch.k1);
		BindTool* tool = arm(window, latch.k1);
		if (!tool)
			return false;
		for (Id contact : latch.contacts)
		{
			if (deviceOf(window, contact) != 0 || !tool->isTarget(contact))
				return false;
			clickInstance(window.sheetView(), contact, Qt::ShiftModifier);
			if (deviceOf(window, contact) != device || bindTool(window) != tool)
				return false;
		}
		return true;
	}
}

class TST_bindTool : public UnitTest::Test
{
	TEST_CLASS(TST_bindTool)
public:
	TST_bindTool()
		: Test("TST_bindTool")
	{
		ADD_TEST(TST_bindTool::multiBindWithShift);
		ADD_TEST(TST_bindTool::contactBindsToCoil);
		ADD_TEST(TST_bindTool::renameUpdatesBoundContacts);
		ADD_TEST(TST_bindTool::escAndRightClickReturnToSelect);
		ADD_TEST(TST_bindTool::enabledByBindability);
	}

private:
	TEST_FUNCTION(multiBindWithShift)
	{
		TEST_START;
		using namespace BindToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// I-020: the real mouse, keys and activation stay out

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Latch latch = latchIds(window);
		TEST_ASSERT(latch.k1 != 0 && latch.contacts[0] != 0 && latch.contacts[2] != 0);
		QLabel* hint = UnitTest::Gui::find<QLabel>("statusBar.hint");
		TEST_ASSERT(hint != nullptr);
		if (!hint)
			return;

		// Armed on K1: the targets are the contacts, not the coils or the lamp; the bar is orange with the bind hint.
		BindTool* tool = arm(window, latch.k1);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		TEST_COMPARE(tool->source(), latch.k1);
		TEST_ASSERT(window.status().bindMode());
		TEST_COMPARE(window.status().property("bindMode").toBool(), true);
		TEST_COMPARE(hint->text(), tool->statusHint());
		TEST_ASSERT(hint->text().contains(QStringLiteral("K1")));
		TEST_ASSERT(tool->isTarget(latch.timerContact));
		TEST_ASSERT(!tool->isTarget(latch.t1));
		TEST_ASSERT(!tool->isTarget(latch.lamp));
		TEST_ASSERT(!tool->isTarget(latch.k1));
		TEST_ASSERT(window.focusWidget() == &window.sheetView());	// Esc goes to the view
		TEST_ASSERT(UnitTest::Gui::keyClick(&window.sheetView(), Qt::Key_Escape));
		TEST_ASSERT(!window.status().bindMode());

		// Unbound, then bound with Shift+click one after the other: one step each, the tool stays armed.
		const int before = window.session().undoStack().count();
		TEST_ASSERT(rebindK1Contacts(window, latch));
		TEST_COMPARE(window.session().undoStack().count(), before + 4);
		TEST_COMPARE(window.session().undoStack().text(before + 1), QString("edit.bindDevice"));
		TEST_ASSERT(bindTool(window) != nullptr);
		// Shift+click on a contact already bound changes nothing.
		clickInstance(window.sheetView(), latch.contacts[0], Qt::ShiftModifier);
		TEST_COMPARE(window.session().undoStack().count(), before + 4);
		// A click without Shift binds and returns to select; the coil stays selected.
		clickInstance(window.sheetView(), latch.timerContact);
		TEST_COMPARE(deviceOf(window, latch.timerContact), deviceOf(window, latch.k1));
		TEST_ASSERT(SelectToolTestHelpers::selectTool(window) != nullptr);
		TEST_ASSERT(!window.status().bindMode());
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ latch.k1 });
		// Undo takes back one bind.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(deviceOf(window, latch.timerContact), deviceOf(window, latch.t1));
	}

	TEST_FUNCTION(contactBindsToCoil)
	{
		TEST_START;
		using namespace BindToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// I-020: the real mouse, keys and activation stay out

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Latch latch = latchIds(window);

		// B on T1's contact, a click on K1: the contact follows K1 and the tool returns to select.
		BindTool* tool = arm(window, latch.timerContact);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		TEST_ASSERT(window.status().bindMode());
		TEST_ASSERT(tool->isTarget(latch.k1));
		TEST_ASSERT(tool->isTarget(latch.t1));
		TEST_ASSERT(!tool->isTarget(latch.contacts[0]));
		clickInstance(window.sheetView(), latch.contacts[0]);	// no target: nothing happens
		TEST_ASSERT(bindTool(window) == tool);
		TEST_COMPARE(window.session().undoStack().count(), 0);
		clickInstance(window.sheetView(), latch.k1, Qt::ShiftModifier);	// Shift does not keep a contact's binding open
		TEST_COMPARE(deviceOf(window, latch.timerContact), deviceOf(window, latch.k1));
		TEST_ASSERT(SelectToolTestHelpers::selectTool(window) != nullptr);
		TEST_COMPARE(window.session().undoStack().count(), 1);
	}

	TEST_FUNCTION(renameUpdatesBoundContacts)
	{
		TEST_START;
		using namespace BindToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// I-020: the real mouse, keys and activation stay out

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Latch latch = latchIds(window);
		TEST_ASSERT(rebindK1Contacts(window, latch));
		TEST_ASSERT(UnitTest::Gui::keyClick(&window.sheetView(), Qt::Key_Escape));

		// One rename of the device: the coil and every contact bound by the tool show the new tag (as the designation
		// with the prefix sign, T-111).
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.setTag"), { { "device", "K1" }, { "tag", "K9" } }).ok);
		const CommandContext& context = window.session().context();
		const Definition* block = context.project.definition(context.block);
		TEST_ASSERT(block != nullptr);
		if (!block)
			return;
		for (Id id : { latch.k1, latch.contacts[0], latch.contacts[1], latch.contacts[2] })
			TEST_COMPARE(instanceText(context.project, *block, *block->instance(id), QStringLiteral("{tag}")), QString("-K9"));
		TEST_COMPARE(instanceText(context.project, *block, *block->instance(latch.timerContact), QStringLiteral("{tag}")), QString("-T1"));
		// The notation follows: K9 names the coil.
		TEST_ASSERT(window.sheetView().viewportPosition(QStringLiteral("K9")).has_value());
	}

	TEST_FUNCTION(escAndRightClickReturnToSelect)
	{
		TEST_START;
		using namespace BindToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// I-020: the real mouse, keys and activation stay out

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Latch latch = latchIds(window);
		SheetView& view = window.sheetView();

		// Esc: the view claims it from the window's shortcuts.
		TEST_ASSERT(arm(window, latch.k1) != nullptr);
		TEST_ASSERT(WireAndPlaceTestHelpers::viewClaims(view, Qt::Key_Escape));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(SelectToolTestHelpers::selectTool(window) != nullptr);
		TEST_ASSERT(!window.status().bindMode());

		// Right click, anywhere.
		TEST_ASSERT(arm(window, latch.k1) != nullptr);
		WireAndPlaceTestHelpers::clickGrid(view, QPointF(5, 16), Qt::RightButton);
		TEST_ASSERT(SelectToolTestHelpers::selectTool(window) != nullptr);

		// A click on empty space.
		TEST_ASSERT(arm(window, latch.k1) != nullptr);
		WireAndPlaceTestHelpers::clickGrid(view, QPointF(5, 16));
		TEST_ASSERT(SelectToolTestHelpers::selectTool(window) != nullptr);
		TEST_COMPARE(window.session().undoStack().count(), 0);
	}

	TEST_FUNCTION(enabledByBindability)
	{
		TEST_START;
		using namespace BindToolTestHelpers;
		using SelectToolTestHelpers::menuItems;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Latch latch = latchIds(window);
		ActionHub& hub = window.actionHub();
		QAction* bind = hub.action(QStringLiteral("tool.bind"));
		QAction* unbind = hub.action(QStringLiteral("edit.unbind"));
		TEST_ASSERT(bind != nullptr && unbind != nullptr);
		if (!bind || !unbind)
			return;

		// A lamp is not bindable; two parts are not one.
		window.session().setSelection({ latch.lamp });
		TEST_ASSERT(!bind->isEnabled() && !unbind->isEnabled());
		window.session().setSelection({ latch.k1, latch.contacts[0] });
		TEST_ASSERT(!bind->isEnabled() && unbind->isEnabled());
		TEST_ASSERT(!hub.run(QStringLiteral("tool.bind")).ok);
		TEST_ASSERT(SelectToolTestHelpers::selectTool(window) != nullptr);

		// The context menu of a contact: Bind and Unbind, both enabled; Unbind unbinds it (one step).
		SelectTool* select = SelectToolTestHelpers::selectTool(window);
		TEST_ASSERT(select != nullptr);
		if (!select)
			return;
		const QPointF at = window.sheetView().viewportPosition(latch.contacts[1]).value_or(QPointF());
		std::unique_ptr<QMenu> menu(select->contextMenu(window.sheetView(), at));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ latch.contacts[1] });
		TEST_ASSERT(menuItems(*menu).mid(0, 2) == (QStringList{ "tool.bind", "edit.unbind" }));
		TEST_ASSERT(bind->isEnabled() && unbind->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(unbind));
		TEST_COMPARE(deviceOf(window, latch.contacts[1]), Id(0));
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_ASSERT(!unbind->isEnabled());
		TEST_ASSERT(bind->isEnabled());	// an unbound contact can be bound
		// Bind from the menu arms the tool with it; the coil binds it back.
		TEST_ASSERT(UnitTest::Gui::triggerAction(bind));
		TEST_ASSERT(bindTool(window) != nullptr && bindTool(window)->source() == latch.contacts[1]);
		clickInstance(window.sheetView(), latch.k1);
		TEST_COMPARE(deviceOf(window, latch.contacts[1]), deviceOf(window, latch.k1));
		// By id, without a selection.
		window.session().setSelection({});
		TEST_ASSERT(hub.run(QStringLiteral("tool.bind"), { { "instance", qulonglong(latch.k1) } }).ok);
		TEST_ASSERT(bindTool(window) != nullptr);
		TEST_ASSERT(UnitTest::Gui::keyClick(&window.sheetView(), Qt::Key_Escape));
	}
};

TEST_INSTANTIATE(TST_bindTool);
