// @file TST_tabReuse.h
// @brief Block navigation reuses open tabs (T-145) on the fixture unittests/fixtures/nestedSlice.csim (A1 and A2 of
// "Light", each with A3 of "Stage"). In edit mode a breadcrumb click (the place the block is used) and a Project panel
// where-used row raise the tab that shows the target already, else the view moves itself; a double click or PageDown
// on a block instance raises the tab of its block, else enters it in place; view.openInNewTab (the sheet view's
// context menu "Open in New Tab") opens a new tab or raises the existing one. While simulating each view moves itself
// and Open in New Tab is disabled. Synthetic events on the test's own window only; unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "KeyRouting.h"
#include "TST_navigation.h"
#include "TST_projectNavigator.h"
#include "TST_selectTool.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QMenu>
#include <memory>

namespace TabReuseTestHelpers
{
	using namespace CircuitSimulator;

	// The first sheet of `block`.
	inline Id firstSheet(const MainWindow& window, const QUuid& block)
	{
		const Definition* definition = const_cast<MainWindow&>(window).session().context().project.definition(block);
		return definition && !definition->sheets().empty() ? definition->sheets().front().id() : 0;
	}

	// Runs view.openInNewTab on `instance` of the current view's sheet; the view it shows (the current one), null when
	// the command failed.
	inline SheetView* openInNewTab(MainWindow& window, Id instance)
	{
		if (!window.actionHub().run(QStringLiteral("view.openInNewTab"), { { "instance", qulonglong(instance) } }).ok)
			return nullptr;
		QApplication::processEvents();
		return &window.sheetView();
	}

	// The action "Open in New Tab" in the sheet view's context menu at `instance` (select tool); null when absent.
	inline QAction* menuOpenInNewTab(MainWindow& window, Id instance, std::unique_ptr<QMenu>& menu)
	{
		SelectTool* select = SelectToolTestHelpers::selectTool(window);
		const std::optional<QPointF> at = window.sheetView().viewportPosition(instance);
		if (!select || !at)
			return nullptr;
		menu.reset(select->contextMenu(window.sheetView(), *at));
		if (!menu)
			return nullptr;
		for (QAction* action : menu->actions())
			if (action->objectName() == QLatin1String("view.openInNewTab"))
				return action;
		return nullptr;
	}
}

class TST_tabReuse : public UnitTest::Test
{
	TEST_CLASS(TST_tabReuse)
public:
	TST_tabReuse()
		: Test("TST_tabReuse")
	{
		ADD_TEST(TST_tabReuse::breadcrumbRaisesOpenTab);
		ADD_TEST(TST_tabReuse::whereUsedRaisesOpenTab);
		ADD_TEST(TST_tabReuse::doubleClickRaisesBlockTab);
		ADD_TEST(TST_tabReuse::openInNewTabFromMenu);
		ADD_TEST(TST_tabReuse::simulationStaysInView);
		ADD_TEST(TST_tabReuse::newTabCentresContent);
	}

private:
	// Edit mode: in the tab of Light at A1 a click on the breadcrumb's root raises the root's tab; the Light tab stays.
	// Without a tab of the root the click moves the view itself.
	TEST_FUNCTION(breadcrumbRaisesOpenTab)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		SheetView* rootView = &window.sheetView();
		SheetView* lightView = window.showLocation(ids.light, TabReuseTestHelpers::firstSheet(window, ids.light), { ids.a1 });
		TEST_ASSERT(lightView != nullptr && lightView != rootView);
		if (!lightView || lightView == rootView)
			return;
		QApplication::processEvents();
		TEST_ASSERT(&window.sheetView() == lightView);
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));

		TEST_ASSERT(UnitTest::Gui::click(crumb(*lightView, 0)));
		TEST_ASSERT(&window.sheetView() == rootView);
		TEST_ASSERT(at(*rootView, ids.root, {}));
		TEST_ASSERT(at(*lightView, ids.light, { ids.a1 }));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
		TEST_ASSERT(window.session().context().block == ids.root);

		// Without the root's tab: the Light tab goes to the root itself.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.closeTab")).ok);	// the root's tab, the current one
		QApplication::processEvents();
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
		TEST_ASSERT(&window.sheetView() == lightView);
		TEST_ASSERT(UnitTest::Gui::click(crumb(*lightView, 0)));
		TEST_ASSERT(at(*lightView, ids.root, {}));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
	}

	// Edit mode: a where-used row of Stage, from the root's tab, raises the tab that shows Stage already (moved to the
	// row's path), no third tab.
	TEST_FUNCTION(whereUsedRaisesOpenTab)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace ProjectNavigatorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		SheetView* rootView = &window.sheetView();
		SheetView* stageView = window.showLocation(ids.stage, TabReuseTestHelpers::firstSheet(window, ids.stage), { ids.a1, ids.a3 });
		TEST_ASSERT(stageView != nullptr && stageView != rootView);
		window.activateView(*rootView);
		ProjectNavigator* navigator = showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator || !stageView)
			return;
		QTreeWidgetItem* stage = child(navigator->section(ProjectNavigator::Section::Blocks), shown(window.session().context().project, QStringLiteral("Stage")));
		TEST_ASSERT(stage != nullptr && stage->childCount() == 2);
		if (!stage || stage->childCount() != 2)
			return;
		TEST_ASSERT(doubleClickItem(navigator->tree(), stage->child(1)));	// A2/A3
		TEST_ASSERT(&window.sheetView() == stageView);
		TEST_ASSERT(at(*stageView, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(at(*rootView, ids.root, {}));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
	}

	// Edit mode: with Light open in a tab of its own, a double click on A2 in the root's tab raises that tab (it keeps
	// its instance) and PageDown on the selected A1 does the same; without it the double click enters A1 in place.
	TEST_FUNCTION(doubleClickRaisesBlockTab)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		using KeyRoutingTestHelpers::realKeyClick;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* rootView = &window.sheetView();
		SheetView* lightView = TabReuseTestHelpers::openInNewTab(window, ids.a1);
		TEST_ASSERT(lightView != nullptr && lightView != rootView);
		if (!lightView || lightView == rootView)
			return;
		TEST_ASSERT(at(*lightView, ids.light, { ids.a1 }));

		window.activateView(*rootView);
		QApplication::processEvents();
		TEST_ASSERT(doubleClickOn(*rootView, QStringLiteral("A2")));
		TEST_ASSERT(&window.sheetView() == lightView);
		TEST_ASSERT(at(*lightView, ids.light, { ids.a1 }));
		TEST_ASSERT(at(*rootView, ids.root, {}));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));

		// PageDown on the selected A1: the same tab.
		window.activateView(*rootView);
		QApplication::processEvents();
		session.setSelection({ ids.a1 });
		TEST_ASSERT(realKeyClick(window, *rootView, Qt::Key_PageDown));
		TEST_ASSERT(&window.sheetView() == lightView);
		TEST_ASSERT(at(*rootView, ids.root, {}));

		// Without Light's tab: the double click enters A1 in the root's view.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.closeTab")).ok);	// Light's tab, the current one
		QApplication::processEvents();
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
		TEST_ASSERT(&window.sheetView() == rootView);
		TEST_ASSERT(doubleClickOn(*rootView, QStringLiteral("A1")));
		TEST_ASSERT(at(*rootView, ids.light, { ids.a1 }));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
	}

	// Edit mode: the context menu of A1 offers "Open in New Tab" first; it opens Light at A1 in a new tab, the root's
	// tab stays at the root. Again from the root's tab (on A2): the Light tab comes forward, no third tab. On a part
	// (S1) the entry is not offered; the command refuses a part.
	TEST_FUNCTION(openInNewTabFromMenu)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		SheetView* rootView = &window.sheetView();
		rootView->fit();
		QApplication::processEvents();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);

		std::unique_ptr<QMenu> menu;
		QAction* open = TabReuseTestHelpers::menuOpenInNewTab(window, ids.a1, menu);
		TEST_ASSERT(open != nullptr);
		if (!open)
			return;
		TEST_ASSERT(menu->actions().front() == open);
		TEST_ASSERT(open->isEnabled());
		TEST_COMPARE(open->text(), QCoreApplication::translate("Commands", "Open in New Tab"));
		TEST_ASSERT(UnitTest::Gui::triggerAction(open));
		menu.reset();
		QApplication::processEvents();
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
		SheetView* lightView = &window.sheetView();
		TEST_ASSERT(lightView != rootView);
		TEST_ASSERT(at(*lightView, ids.light, { ids.a1 }));
		TEST_ASSERT(at(*rootView, ids.root, {}));
		TEST_ASSERT_M(tabTitle(*lightView).contains(QStringLiteral("A1")), tabTitle(*lightView).toStdString());

		// From the root's tab again, on A2: the Light tab comes forward.
		window.activateView(*rootView);
		QApplication::processEvents();
		open = TabReuseTestHelpers::menuOpenInNewTab(window, ids.a2, menu);
		TEST_ASSERT(open != nullptr && open->isEnabled());
		if (!open)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(open));
		menu.reset();
		QApplication::processEvents();
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
		TEST_ASSERT(&window.sheetView() == lightView);
		TEST_ASSERT(at(*rootView, ids.root, {}));

		// A part: no entry, and the command refuses it.
		window.activateView(*rootView);
		QApplication::processEvents();
		const Id s1 = NestedSliceUiTestHelpers::taggedId(*window.session().context().project.definition(ids.root), QStringLiteral("S1"));
		TEST_ASSERT(s1 != 0);
		TEST_ASSERT(TabReuseTestHelpers::menuOpenInNewTab(window, s1, menu) == nullptr);
		menu.reset();
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("view.openInNewTab"), { { "instance", qulonglong(s1) } }).ok);
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));
	}

	// Simulation mode: with Light open in a tab of its own, a double click on A1 and PageDown on A2 enter the block in
	// the root's view itself, a breadcrumb click in the Light tab moves that tab to the root (though the root shows in
	// another tab), and Open in New Tab is disabled.
	TEST_FUNCTION(simulationStaysInView)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;
		using KeyRoutingTestHelpers::realKeyClick;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* rootView = &window.sheetView();
		SheetView* lightView = TabReuseTestHelpers::openInNewTab(window, ids.a2);
		TEST_ASSERT(lightView != nullptr && lightView != rootView);
		if (!lightView || lightView == rootView)
			return;
		window.activateView(*rootView);
		QApplication::processEvents();

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.openInNewTab")));
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("view.openInNewTab"), { { "instance", qulonglong(ids.a1) } }).ok);
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));

		// A double click enters A1 in the root's view, with A1's live frame.
		TEST_ASSERT(doubleClickOn(*rootView, QStringLiteral("A1")));
		TEST_ASSERT(&window.sheetView() == rootView);
		TEST_ASSERT(at(*rootView, ids.light, { ids.a1 }));
		TEST_ASSERT(rootView->frame() != nullptr && rootView->framePath() == InstancePath{ ids.a1 });
		TEST_ASSERT(at(*lightView, ids.light, { ids.a2 }));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));

		// PageDown on A2 from the root: in place as well.
		TEST_ASSERT(UnitTest::Gui::click(crumb(*rootView, 0)));
		TEST_ASSERT(at(*rootView, ids.root, {}));
		session.setSelection({ ids.a2 });
		TEST_ASSERT(realKeyClick(window, *rootView, Qt::Key_PageDown));
		TEST_ASSERT(&window.sheetView() == rootView);
		TEST_ASSERT(at(*rootView, ids.light, { ids.a2 }));
		TEST_ASSERT(UnitTest::Gui::click(crumb(*rootView, 0)));
		TEST_ASSERT(at(*rootView, ids.root, {}));

		// The breadcrumb in the Light tab: that tab goes to the root, the root's tab is not raised.
		window.activateView(*lightView);
		QApplication::processEvents();
		TEST_ASSERT(UnitTest::Gui::click(crumb(*lightView, 0)));
		TEST_ASSERT(&window.sheetView() == lightView);
		TEST_ASSERT(at(*lightView, ids.root, {}));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));

		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
		TEST_ASSERT(session.isEnabled(QStringLiteral("view.openInNewTab")));	// edit mode again
	}

	// I-035: Open in New Tab on A1 shows Light's content centred in the new tab, at its real size (not fitted to the
	// tab's size before it was laid out). A view the user moved stays as it is when the tab comes forward again.
	TEST_FUNCTION(newTabCentresContent)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		SheetView* rootView = &window.sheetView();
		rootView->fit();
		QApplication::processEvents();
		SheetView* lightView = TabReuseTestHelpers::openInNewTab(window, ids.a1);
		TEST_ASSERT(lightView != nullptr && lightView != rootView);
		if (!lightView || lightView == rootView)
			return;
		QApplication::processEvents();
		TEST_ASSERT(at(*lightView, ids.light, { ids.a1 }));
		TEST_ASSERT(lightView->width() > 200 && lightView->height() > 150);
		const Project& project = window.session().context().project;
		const QRectF content = contentBounds(project, *project.definition(ids.light), lightView->sheet());
		TEST_ASSERT(!content.isNull());
		const auto shown = [](const SheetView& view) { return QRectF(view.toGrid(QPointF(0, 0)), view.toGrid(QPointF(view.width(), view.height()))); };
		const QRectF visible = shown(*lightView);
		TEST_ASSERT_M(visible.contains(content), QStringLiteral("content %1,%2 %3x%4 in view %5,%6 %7x%8")
														  .arg(content.x()).arg(content.y()).arg(content.width()).arg(content.height())
														  .arg(visible.x()).arg(visible.y()).arg(visible.width()).arg(visible.height())
														  .toStdString());
		const QPointF off = visible.center() - content.center();
		TEST_ASSERT_M(std::abs(off.x()) < 1 && std::abs(off.y()) < 1, QStringLiteral("off centre by %1, %2").arg(off.x()).arg(off.y()).toStdString());
		// The content fills the view in one direction (a fit, not just a centring at some zoom).
		TEST_ASSERT(content.width() / visible.width() > 0.5 || content.height() / visible.height() > 0.5);

		// The user moves the view; back in the root's tab and Open in New Tab again: the tab comes forward unchanged.
		lightView->setOrigin(lightView->origin() + QPointF(7, 3));
		const QPointF moved = lightView->origin();
		const double zoom = lightView->zoom();
		window.activateView(*rootView);
		QApplication::processEvents();
		TEST_ASSERT(TabReuseTestHelpers::openInNewTab(window, ids.a1) == lightView);
		QApplication::processEvents();
		TEST_COMPARE(lightView->origin(), moved);
		TEST_COMPARE(lightView->zoom(), zoom);
	}
};

TEST_INSTANTIATE(TST_tabReuse);
