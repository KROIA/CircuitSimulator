// @file TST_pushbuttonContactsUi.h
// @brief Pushbutton contacts in the window (T-162, D-058): the Properties row "Contacts" of S1 (latch) changes its pin
// count through a contact list (T-221, edit.setContactTypes, one undo step, 1 to 8) and has no row for the coil; + and
// - on the sheet add and remove a contact of the selected S1 (one step each); the Properties count and the per-contact
// NO/NC rows change the list; the context menu of a pushbutton offers
// "Link Contacts..." (the bind tool stays armed for several clicks) and, once a contact is linked, "Unlink Contacts"
// (one step); the bind tool (B) on a pushbutton binds an aux contact. Latch example, unthreaded; no sleeps; synthetic
// input inside ForeignInputGuard, the window exposed first; every menu is deleted before the test ends.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include "tests/TST_bindTool.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QMenu>
#include <QSpinBox>
#include <memory>

namespace PushbuttonContactsUiTestHelpers
{
	using namespace CircuitSimulator;

	const QString kAuxNc = QStringLiteral("f318a0dd-2d56-5007-ae2b-c5bc2a3a8a3c");
	const QUuid kPushbuttonNc = QUuid::fromString(QStringLiteral("2a000b75-15d1-56ee-8396-ded8e8cd261c"));
	const QUuid kPushbuttonNc2 = QUuid::fromString(QStringLiteral("61a28831-09cb-5aa9-8379-0c3233c71749"));

	inline const Instance* instanceOf(MainWindow& window, Id id)
	{
		const Definition* block = SelectToolTestHelpers::root(window);
		return block ? block->instance(id) : nullptr;
	}

	inline std::size_t pinCount(MainWindow& window, Id id)
	{
		const Instance* instance = instanceOf(window, id);
		const Definition* part = instance ? window.session().context().project.definitionOf(*instance) : nullptr;
		return part ? part->pins().size() : 0;
	}

	// The contact list stored at the instance (T-221; empty: the part's own).
	inline std::vector<bool> contactsAt(MainWindow& window, Id id)
	{
		const Instance* instance = instanceOf(window, id);
		return instance ? instance->contacts : std::vector<bool>{ true, true, true, true, true, true, true, true, true };
	}

	// Contact `k` (1-based) type box of the selected switch in the Properties panel, nullptr when none.
	inline QComboBox* contactTypeRow(int k)
	{
		return UnitTest::Gui::find<QComboBox>(QStringLiteral("properties.contactType.%1").arg(k));
	}

	// Selects `instance` and lets the Properties panel rebuild; its Contacts spin box, nullptr when none.
	inline QSpinBox* contactsRow(MainWindow& window, Id instance)
	{
		window.session().setSelection({ instance });
		QApplication::processEvents();
		QApplication::processEvents();
		return UnitTest::Gui::find<QSpinBox>("properties.contacts");
	}

	// An aux NC contact placed unbound at (14, 17), off the latch's wires; 0 when refused.
	inline Id placeAuxContact(MainWindow& window)
	{
		const CommandResult placed = window.actionHub().run(QStringLiteral("edit.place"), { { "definition", kAuxNc }, { "x", 14 }, { "y", 17 } });
		return placed.ok ? Id(placed.data.toULongLong()) : 0;
	}
}

class TST_pushbuttonContactsUi : public UnitTest::Test
{
	TEST_CLASS(TST_pushbuttonContactsUi)
public:
	TST_pushbuttonContactsUi()
		: Test("TST_pushbuttonContactsUi")
	{
		ADD_TEST(TST_pushbuttonContactsUi::contactsRowChangesPins);
		ADD_TEST(TST_pushbuttonContactsUi::plusMinusKeys);
		ADD_TEST(TST_pushbuttonContactsUi::propertiesContactTypes);
		ADD_TEST(TST_pushbuttonContactsUi::contextMenuLinksAndUnlinks);
		ADD_TEST(TST_pushbuttonContactsUi::bindToolOnPushbutton);
	}

private:
	TEST_FUNCTION(contactsRowChangesPins)
	{
		TEST_START;
		using namespace PushbuttonContactsUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const BindToolTestHelpers::Latch latch = BindToolTestHelpers::latchIds(window);
		const Id s1 = WireAndPlaceTestHelpers::instanceAt(window, { 8, 7 });
		TEST_ASSERT(s1 != 0);
		TEST_COMPARE(pinCount(window, s1), std::size_t(2));

		// The coil has no Contacts row; S1 (pushbutton NC) has one, 1 to 8 (T-221), at 1, and one type row (NC).
		TEST_ASSERT(contactsRow(window, latch.k1) == nullptr);
		QSpinBox* row = contactsRow(window, s1);
		TEST_ASSERT(row != nullptr);
		if (!row)
			return;
		TEST_COMPARE(row->minimum(), 1);
		TEST_COMPARE(row->maximum(), 8);
		TEST_COMPARE(row->value(), 1);
		TEST_ASSERT(contactTypeRow(1) && contactTypeRow(1)->currentData().toBool() == false);
		TEST_ASSERT(contactTypeRow(2) == nullptr);

		// 2: S1 keeps its part and gets a contact list of two NC contacts (4 pins), one undo step; the row shows 2
		// after the rebuild.
		const int steps = window.session().undoStack().count();
		row->setValue(2);
		QApplication::processEvents();
		TEST_COMPARE(pinCount(window, s1), std::size_t(4));
		TEST_ASSERT(instanceOf(window, s1) && instanceOf(window, s1)->definition == kPushbuttonNc);
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, false }));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_COMPARE(window.session().undoStack().text(window.session().undoStack().count() - 1), QString("edit.setContactTypes"));
		row = contactsRow(window, s1);
		TEST_ASSERT(row && row->value() == 2);

		// Undo: one contact again.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(pinCount(window, s1), std::size_t(2));
		TEST_ASSERT(instanceOf(window, s1) && instanceOf(window, s1)->definition == kPushbuttonNc);
		TEST_ASSERT(contactsAt(window, s1).empty());
		window.session().setSelection({});
		QApplication::processEvents();
	}

	// T-221: S1 selected, + + - on the sheet: three contacts and back to two, each one undo step; undo gives three.
	// With nothing selected + changes nothing.
	TEST_FUNCTION(plusMinusKeys)
	{
		TEST_START;
		using namespace PushbuttonContactsUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Id s1 = WireAndPlaceTestHelpers::instanceAt(window, { 8, 7 });
		TEST_ASSERT(s1 != 0);
		const int steps = window.session().undoStack().count();
		QAction* add = window.actionHub().action(QStringLiteral("edit.addContact"));
		QAction* remove = window.actionHub().action(QStringLiteral("edit.removeContact"));
		TEST_ASSERT(add && remove);
		if (!add || !remove)
			return;
		TEST_ASSERT(add->shortcuts().contains(QKeySequence(Qt::Key_Plus)) && remove->shortcuts().contains(QKeySequence(Qt::Key_Minus)));

		window.session().setSelection({});
		QApplication::processEvents();
		TEST_ASSERT(!add->isEnabled());
		KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_Plus);
		TEST_COMPARE(window.session().undoStack().count(), steps);

		window.session().setSelection({ s1 });
		QApplication::processEvents();
		TEST_ASSERT(add->isEnabled() && remove->isEnabled());
		TEST_ASSERT(KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_Plus));
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, false }));
		TEST_ASSERT(KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_Plus));
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, false, false }));
		TEST_COMPARE(pinCount(window, s1), std::size_t(6));
		TEST_ASSERT(KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_Minus));
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, false }));
		TEST_COMPARE(window.session().undoStack().count(), steps + 3);
		TEST_COMPARE(window.session().undoStack().text(steps), QString("edit.addContact"));
		TEST_COMPARE(window.session().undoStack().text(steps + 2), QString("edit.removeContact"));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ s1 });

		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, false, false }));
		TEST_COMPARE(pinCount(window, s1), std::size_t(6));
		window.session().setSelection({});
		QApplication::processEvents();
	}

	// T-221: the Properties count adds and removes contacts (copying the last type) and a type row changes one
	// contact; each change is one undo step and the rows follow.
	TEST_FUNCTION(propertiesContactTypes)
	{
		TEST_START;
		using namespace PushbuttonContactsUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Id s1 = WireAndPlaceTestHelpers::instanceAt(window, { 8, 7 });
		TEST_ASSERT(s1 != 0);
		const int steps = window.session().undoStack().count();
		QSpinBox* row = contactsRow(window, s1);
		TEST_ASSERT(row != nullptr);
		if (!row)
			return;
		row->setValue(3);
		QApplication::processEvents();
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, false, false }));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);

		// Contact 2 becomes NO.
		row = contactsRow(window, s1);
		QComboBox* second = contactTypeRow(2);
		TEST_ASSERT(row && row->value() == 3 && second && contactTypeRow(3) && !contactTypeRow(4));
		if (!second)
			return;
		second->setCurrentIndex(second->findData(true));	// set directly: the Properties dock is not shown in this test
		QApplication::processEvents();
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, true, false }));
		TEST_COMPARE(window.session().undoStack().count(), steps + 2);

		// Down to 2: the third contact goes; up to 3 again: the new one copies contact 2 (NO).
		row = contactsRow(window, s1);
		TEST_ASSERT(row != nullptr);
		if (!row)
			return;
		row->setValue(2);
		QApplication::processEvents();
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, true }));
		row = contactsRow(window, s1);
		TEST_ASSERT(row != nullptr && contactTypeRow(2) && contactTypeRow(2)->currentData().toBool() && !contactTypeRow(3));
		if (!row)
			return;
		row->setValue(3);
		QApplication::processEvents();
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, true, true }));
		TEST_COMPARE(window.session().undoStack().count(), steps + 4);

		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(contactsAt(window, s1) == (std::vector<bool>{ false, true }));
		window.session().setSelection({});
		QApplication::processEvents();
	}

	TEST_FUNCTION(contextMenuLinksAndUnlinks)
	{
		TEST_START;
		using namespace PushbuttonContactsUiTestHelpers;
		using BindToolTestHelpers::bindTool;
		using BindToolTestHelpers::deviceOf;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Id s2 = WireAndPlaceTestHelpers::instanceAt(window, { 8, 12 });
		const Id aux = placeAuxContact(window);
		TEST_ASSERT(s2 != 0 && aux != 0);
		TEST_COMPARE(deviceOf(window, aux), Id(0));
		ActionHub& hub = window.actionHub();
		QAction* link = hub.action(QStringLiteral("tool.linkContacts"));
		QAction* unlink = hub.action(QStringLiteral("edit.unlinkContacts"));
		TEST_ASSERT(link && unlink);
		if (!link || !unlink)
			return;

		// The menu of S2: Link Contacts, no Unlink Contacts (nothing linked yet).
		SelectTool* select = SelectToolTestHelpers::selectTool(window);
		TEST_ASSERT(select != nullptr);
		if (!select)
			return;
		const QPointF at = window.sheetView().viewportPosition(s2).value_or(QPointF());
		std::unique_ptr<QMenu> menu(select->contextMenu(window.sheetView(), at));
		TEST_ASSERT(menu != nullptr);
		if (!menu)
			return;
		QStringList items = SelectToolTestHelpers::menuItems(*menu);
		TEST_ASSERT_M(items.contains(QStringLiteral("tool.linkContacts")) && !items.contains(QStringLiteral("edit.unlinkContacts")), items.join(' ').toStdString());
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ s2 });
		menu.reset();

		// Link Contacts arms the bind tool on S2; a plain click links the contact and the tool stays armed.
		TEST_ASSERT(UnitTest::Gui::triggerAction(link));
		BindTool* tool = bindTool(window);
		TEST_ASSERT(tool != nullptr && tool->source() == s2 && tool->sticky());
		if (!tool)
			return;
		TEST_ASSERT(tool->isTarget(aux));
		QLabel* hint = UnitTest::Gui::find<QLabel>("statusBar.hint");
		TEST_ASSERT(hint && hint->text().contains(QStringLiteral("S2")));
		const int steps = window.session().undoStack().count();
		BindToolTestHelpers::clickInstance(window.sheetView(), aux);
		TEST_COMPARE(deviceOf(window, aux), deviceOf(window, s2));
		TEST_ASSERT(bindTool(window) == tool);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_ASSERT(UnitTest::Gui::keyClick(&window.sheetView(), Qt::Key_Escape));
		TEST_ASSERT(SelectToolTestHelpers::selectTool(window) != nullptr);

		// Now the menu has Unlink Contacts; it unlinks in one step, undo links again.
		select = SelectToolTestHelpers::selectTool(window);
		TEST_ASSERT(select != nullptr);
		if (!select)
			return;
		menu.reset(select->contextMenu(window.sheetView(), window.sheetView().viewportPosition(s2).value_or(QPointF())));
		TEST_ASSERT(menu != nullptr);
		if (!menu)
			return;
		items = SelectToolTestHelpers::menuItems(*menu);
		TEST_ASSERT_M(items.contains(QStringLiteral("edit.unlinkContacts")), items.join(' ').toStdString());
		menu.reset();
		TEST_ASSERT(unlink->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(unlink));
		TEST_COMPARE(deviceOf(window, aux), Id(0));
		TEST_ASSERT(deviceOf(window, s2) != 0);
		TEST_COMPARE(window.session().undoStack().count(), steps + 2);
		TEST_ASSERT(!unlink->isEnabled());
		TEST_ASSERT(hub.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(deviceOf(window, aux), deviceOf(window, s2));
	}

	// B on S2 arms the bind tool with the pushbutton; a click on the aux contact binds it and returns to select.
	TEST_FUNCTION(bindToolOnPushbutton)
	{
		TEST_START;
		using namespace PushbuttonContactsUiTestHelpers;
		using BindToolTestHelpers::bindTool;
		using BindToolTestHelpers::deviceOf;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		const Id s2 = WireAndPlaceTestHelpers::instanceAt(window, { 8, 12 });
		const Id aux = placeAuxContact(window);
		TEST_ASSERT(s2 != 0 && aux != 0);
		BindTool* tool = BindToolTestHelpers::arm(window, s2);
		TEST_ASSERT(tool != nullptr && !tool->sticky());
		if (!tool)
			return;
		TEST_ASSERT(tool->isTarget(aux));
		BindToolTestHelpers::clickInstance(window.sheetView(), aux);
		TEST_COMPARE(deviceOf(window, aux), deviceOf(window, s2));
		TEST_ASSERT(SelectToolTestHelpers::selectTool(window) != nullptr);
		TEST_ASSERT(!window.status().bindMode());
	}
};

TEST_INSTANTIATE(TST_pushbuttonContactsUi);
