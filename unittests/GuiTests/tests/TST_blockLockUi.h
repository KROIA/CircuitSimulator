// @file TST_blockLockUi.h
// @brief Locked blocks in the UI (T-085) on the fixture unittests/fixtures/nestedSlice.csim (A1 and A2 of "Light",
// each with A3 of "Stage"): a double click on a locked instance shows the refusal instead of navigating, the Project
// panel shows the lock icon and does not open it, and the Block tab's Lock button toggles the lock of the shown block
// (the view stays; its history skips the locked place once left). Once left, the Project panel's context menu unlocks
// it (I-011). Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "TST_commandFrontEnd.h"
#include "TST_navigation.h"
#include "TST_projectNavigator.h"
#include "TST_selectTool.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QMenu>
#include <QStatusBar>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

namespace BlockLockUiTestHelpers
{
	using namespace CircuitSimulator;

	// The Project panel's item of the block definition `id`; null when there is none.
	inline QTreeWidgetItem* blockItem(ProjectNavigator& navigator, const QUuid& id)
	{
		QTreeWidget* tree = navigator.findChild<QTreeWidget*>(QStringLiteral("project.tree"));
		for (QTreeWidgetItemIterator it(tree); tree && *it; ++it)
			if ((*it)->data(0, ProjectNavigator::kKindRole).toInt() == int(ProjectNavigator::Kind::Block)
				&& (*it)->data(0, ProjectNavigator::kIdRole).toString() == id.toString(QUuid::WithoutBraces))
				return *it;
		return nullptr;
	}
}

class TST_blockLockUi : public UnitTest::Test
{
	TEST_CLASS(TST_blockLockUi)
public:
	TST_blockLockUi()
		: Test("TST_blockLockUi")
	{
		ADD_TEST(TST_blockLockUi::doubleClickShowsMessage);
		ADD_TEST(TST_blockLockUi::ribbonToggle);
		ADD_TEST(TST_blockLockUi::unlockFromProjectPanel);
		ADD_TEST(TST_blockLockUi::lockFromSheetMenu);
	}

private:
	// Light locked: a double click on A1 leaves the view at the root and puts the refusal in the status bar; the
	// Project panel shows the lock on Light (not on Stage) and its double click opens nothing.
	TEST_FUNCTION(doubleClickShowsMessage)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace BlockLockUiTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", ids.light.toString(QUuid::WithoutBraces) } }).ok);
		SheetView* view = &window.sheetView();
		window.statusBar()->clearMessage();

		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(session.context().block == ids.root);
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
		const QString message = window.statusBar()->currentMessage();
		TEST_ASSERT_M(message.contains(QStringLiteral("Light")), message.toStdString());

		ProjectNavigator* navigator = ProjectNavigatorTestHelpers::showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		QTreeWidgetItem* light = blockItem(*navigator, ids.light);
		QTreeWidgetItem* stage = blockItem(*navigator, ids.stage);
		TEST_ASSERT(light && !light->icon(0).isNull());
		TEST_ASSERT(stage && stage->icon(0).isNull());
		window.statusBar()->clearMessage();
		TEST_ASSERT(navigator->open(light) == false);
		TEST_ASSERT(at(window.sheetView(), ids.root, {}));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
		TEST_ASSERT(!window.statusBar()->currentMessage().isEmpty());

		// Unlocked, the same double click pushes in, and the icon goes.
		TEST_ASSERT(session.run(QStringLiteral("block.unlock"), { { "definition", ids.light.toString(QUuid::WithoutBraces) } }).ok);
		TEST_ASSERT(doubleClickOn(*view, QStringLiteral("A1")));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		ProjectNavigatorTestHelpers::settle(*navigator);
		TEST_ASSERT(blockItem(*navigator, ids.light) && blockItem(*navigator, ids.light)->icon(0).isNull());
	}

	// Inside Light the Lock button is enabled and checkable: it locks (checked, the view stays), and again unlocks.
	// Locked and left, the view's history skips it.
	TEST_FUNCTION(ribbonToggle)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView& view = window.sheetView();
		TEST_ASSERT(view.openInstance(ids.a1));
		QAction* lock = window.actionHub().action(QStringLiteral("block.lock"));
		TEST_ASSERT(lock && lock->isCheckable() && lock->isEnabled() && !lock->isChecked());
		TEST_ASSERT(CommandFrontEndTestHelpers::buttonEnabled("block.lock"));
		if (!lock)
			return;

		TEST_ASSERT(UnitTest::Gui::triggerAction(lock));
		TEST_ASSERT(project.definition(ids.light)->locked);
		TEST_ASSERT(lock->isChecked());
		TEST_ASSERT(at(view, ids.light, { ids.a1 }));
		TEST_ASSERT(UnitTest::Gui::triggerAction(lock));
		TEST_ASSERT(!project.definition(ids.light)->locked);
		TEST_ASSERT(!lock->isChecked());

		TEST_ASSERT(UnitTest::Gui::triggerAction(lock));
		TEST_ASSERT(view.openParent());
		TEST_ASSERT(at(view, ids.root, {}));
		view.back();	// skips Light; the place before it is the root again
		TEST_ASSERT(at(view, ids.root, {}));
		TEST_ASSERT(session.context().block == ids.root);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);	// the lock
		TEST_ASSERT(!project.definition(ids.light)->locked);
	}

	// I-011: Light locked while shown (the Lock button) and left cannot be opened; the Project panel's context menu
	// offers Unlock (not Lock) on Light and on its where-used row, and Unlock there makes it open again. Each is one
	// undo step; undo locks it again and the menu follows. The root's entry is disabled.
	TEST_FUNCTION(unlockFromProjectPanel)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace BlockLockUiTestHelpers;
		using ProjectNavigatorTestHelpers::menuAction;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView& view = window.sheetView();
		ProjectNavigator* navigator = ProjectNavigatorTestHelpers::showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		const int steps = session.undoStack().count();

		// Lock while shown, then leave: opening is refused.
		TEST_ASSERT(view.openInstance(ids.a1));
		QAction* lock = window.actionHub().action(QStringLiteral("block.lock"));
		TEST_ASSERT(lock != nullptr);
		if (!lock)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(lock));
		TEST_ASSERT(project.definition(ids.light)->locked);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(view.openParent());
		TEST_ASSERT(at(view, ids.root, {}));
		TEST_ASSERT(view.openInstance(ids.a1));	// refused: the view stays
		TEST_ASSERT(at(view, ids.root, {}));
		ProjectNavigatorTestHelpers::settle(*navigator);
		TEST_ASSERT(navigator->open(blockItem(*navigator, ids.light)) == false);

		// The menu of the locked block and of its where-used row: Unlock, enabled; no Lock. The root's is disabled.
		std::unique_ptr<QMenu> menu(navigator->contextMenu(blockItem(*navigator, ids.root)));
		TEST_ASSERT(menuAction(*menu, QStringLiteral("lock")) && !menuAction(*menu, QStringLiteral("lock"))->isEnabled());
		menu.reset(navigator->contextMenu(ProjectNavigatorTestHelpers::child(blockItem(*navigator, ids.light), QStringLiteral("A1"))));
		TEST_ASSERT(menuAction(*menu, QStringLiteral("unlock")) && menuAction(*menu, QStringLiteral("unlock"))->isEnabled());
		menu.reset(navigator->contextMenu(blockItem(*navigator, ids.light)));
		QAction* unlock = menuAction(*menu, QStringLiteral("unlock"));
		TEST_ASSERT(menuAction(*menu, QStringLiteral("lock")) == nullptr);
		TEST_ASSERT(unlock && unlock->isEnabled());
		if (!unlock)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(unlock));
		TEST_ASSERT(!project.definition(ids.light)->locked);
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		TEST_ASSERT(view.openInstance(ids.a1));
		TEST_ASSERT(at(view, ids.light, { ids.a1 }));
		TEST_ASSERT(view.openParent());

		// Undo locks it again and the menu offers Unlock once more; after redo it offers Lock, which locks again.
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(project.definition(ids.light)->locked);
		ProjectNavigatorTestHelpers::settle(*navigator);
		menu.reset(navigator->contextMenu(blockItem(*navigator, ids.light)));
		TEST_ASSERT(menuAction(*menu, QStringLiteral("unlock")) != nullptr);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(!project.definition(ids.light)->locked);
		ProjectNavigatorTestHelpers::settle(*navigator);
		menu.reset(navigator->contextMenu(blockItem(*navigator, ids.light)));
		QAction* lockEntry = menuAction(*menu, QStringLiteral("lock"));
		TEST_ASSERT(lockEntry && lockEntry->isEnabled() && menuAction(*menu, QStringLiteral("unlock")) == nullptr);
		if (!lockEntry)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(lockEntry));
		TEST_ASSERT(project.definition(ids.light)->locked);
		TEST_COMPARE(session.undoStack().count(), steps + 3);
	}

	// T-096: the sheet's context menu on the block instance A1 offers Lock (sheet.menu.lock, right after Dissolve
	// Block), which locks Light in one step; then it offers Unlock (sheet.menu.unlock), which unlocks it. A part's menu
	// has neither.
	TEST_FUNCTION(lockFromSheetMenu)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using SelectToolTestHelpers::menuItems;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView& view = window.sheetView();
		SelectTool* select = SelectToolTestHelpers::selectTool(window);
		const std::optional<QPointF> a1 = view.viewportPosition(QStringLiteral("A1"));
		TEST_ASSERT(select != nullptr && a1.has_value());
		if (!select || !a1)
			return;
		const int steps = session.undoStack().count();

		std::unique_ptr<QMenu> menu(select->contextMenu(view, *a1));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ ids.a1 });
		const QStringList items = menuItems(*menu);
		TEST_ASSERT_M(items.indexOf("sheet.menu.lock") == items.indexOf("block.dissolve") + 1, items.join(' ').toStdString());
		TEST_ASSERT(!items.contains("sheet.menu.unlock"));
		QAction* lock = menu->findChild<QAction*>(QStringLiteral("sheet.menu.lock"));
		TEST_ASSERT(lock && lock->isEnabled());
		if (!lock)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(lock));
		TEST_ASSERT(project.definition(ids.light)->locked && !project.definition(ids.stage)->locked);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(at(view, ids.root, {}));

		menu.reset(select->contextMenu(view, *a1));
		TEST_ASSERT(!menuItems(*menu).contains("sheet.menu.lock"));
		QAction* unlock = menu->findChild<QAction*>(QStringLiteral("sheet.menu.unlock"));
		TEST_ASSERT(unlock && unlock->isEnabled());
		if (!unlock)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(unlock));
		TEST_ASSERT(!project.definition(ids.light)->locked);
		TEST_COMPARE(session.undoStack().count(), steps + 2);

		// A part (the switch S1 of the root): no Lock entry.
		if (const std::optional<QPointF> s1 = view.viewportPosition(QStringLiteral("S1")))
		{
			menu.reset(select->contextMenu(view, *s1));
			TEST_ASSERT(!menuItems(*menu).contains("sheet.menu.lock") && !menuItems(*menu).contains("sheet.menu.unlock"));
		}
	}
};

TEST_INSTANTIATE(TST_blockLockUi);
