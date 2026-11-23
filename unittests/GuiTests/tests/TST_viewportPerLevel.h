// @file TST_viewportPerLevel.h
// @brief The viewport per level (T-139) on the fixture unittests/fixtures/nestedSlice.csim (A1 and A2 of "Light"):
// a level left keeps its zoom and centre, and PageUp, a breadcrumb click, Back and Forward show it again (also after
// a resize); a level visited for the first time is fitted as before; a split view keeps its own levels. Synthetic
// events on the test's own window only; unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "KeyRouting.h"
#include "TST_navigation.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <cmath>

namespace ViewportPerLevelTestHelpers
{
	using namespace CircuitSimulator;

	struct Viewport
	{
		QPointF centre;
		double zoom = 1;
	};

	// The grid point in the middle of `view` and its zoom.
	inline Viewport viewportOf(const SheetView& view)
	{
		return { view.origin() + QPointF(view.width(), view.height()) / (2 * view.pixelsPerGrid()), view.zoom() };
	}

	// `view` shows `expected`: the same zoom and the centre within a pixel.
	inline bool shows(const SheetView& view, const Viewport& expected)
	{
		const Viewport now = viewportOf(view);
		const QPointF offset = (now.centre - expected.centre) * view.pixelsPerGrid();
		return std::abs(now.zoom - expected.zoom) < 1e-9 && std::abs(offset.x()) <= 1 && std::abs(offset.y()) <= 1;
	}

	// `view` is fitted: fitting it again changes neither zoom nor origin.
	inline bool fitted(SheetView& view)
	{
		const Viewport before = viewportOf(view);
		view.fit();
		return shows(view, before);
	}

	// Sets a distinctive viewport: `zoom` around the middle, then a pan by `pan` grid units.
	inline Viewport setViewport(SheetView& view, double zoom, const QPointF& pan)
	{
		view.setZoom(zoom, QPointF(view.width(), view.height()) / 2);
		view.setOrigin(view.origin() + pan);
		return viewportOf(view);
	}
}

class TST_viewportPerLevel : public UnitTest::Test
{
	TEST_CLASS(TST_viewportPerLevel)
public:
	TST_viewportPerLevel()
		: Test("TST_viewportPerLevel")
	{
		ADD_TEST(TST_viewportPerLevel::restoredOnEveryWayOut);
		ADD_TEST(TST_viewportPerLevel::splitViewKeepsItsOwn);
	}

private:
	// Root and A1 each keep their viewport through PageUp, PageDown, a breadcrumb click, Back and Forward; a first
	// visit fits; a resize keeps the remembered centre in the middle.
	TEST_FUNCTION(restoredOnEveryWayOut)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace ViewportPerLevelTestHelpers;
		using KeyRoutingTestHelpers::realKeyClick;
		using KeyRoutingTestHelpers::pressKey;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		ProjectSession& session = window.session();
		SheetView* view = &window.sheetView();
		TEST_ASSERT(at(*view, ids.root, {}));

		// A distinctive viewport at the root, then A1 for the first time: fitted.
		const Viewport root1 = setViewport(*view, 2.3, QPointF(7, -4));
		session.setSelection({ ids.a1 });
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(fitted(*view));
		TEST_ASSERT_M(std::abs(view->zoom() - 2.3) > 0.01, "the fit differs from the root's zoom");
		const Viewport a1First = setViewport(*view, 0.45, QPointF(-3, 5));

		// PageUp: the root's viewport again.
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageUp));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT_M(shows(*view, root1), QStringLiteral("root after PageUp: zoom %1, centre %2,%3; expected %4, %5,%6").arg(view->zoom()).arg(viewportOf(*view).centre.x()).arg(viewportOf(*view).centre.y()).arg(root1.zoom).arg(root1.centre.x()).arg(root1.centre.y()).toStdString());
		// PageDown back into the level last left: A1's viewport again.
		TEST_ASSERT(session.context().selection.empty());
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(shows(*view, a1First));

		// A resize while inside A1: the root's remembered centre is in the middle of the resized view.
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageUp));
		const Viewport root2 = setViewport(*view, 1.6, QPointF(2, 3));
		session.setSelection({ ids.a1 });
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		const QSize before = view->size();
		window.resize(window.width() - 120, window.height() - 80);
		QApplication::processEvents();
		TEST_ASSERT_M(view->size() != before, "the view was resized");
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageUp));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(shows(*view, root2));

		// A breadcrumb click on the root.
		const Viewport root3 = setViewport(*view, 0.8, QPointF(-6, 1));
		session.setSelection({ ids.a1 });
		TEST_ASSERT(realKeyClick(window, *view, Qt::Key_PageDown));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		const Viewport a1Second = setViewport(*view, 2.7, QPointF(1, 1));
		QToolButton* rootCrumb = crumb(*view, 0);
		TEST_ASSERT(rootCrumb != nullptr && rootCrumb->isVisible());
		if (!rootCrumb)
			return;
		TEST_ASSERT(UnitTest::Gui::click(rootCrumb));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(shows(*view, root3));

		// Back (Alt+Left) to A1, then Forward (Alt+Right) to the root, Back and Forward again: each its own viewport.
		const Viewport root4 = setViewport(*view, 1.25, QPointF(4, 4));
		view->setFocus();
		TEST_ASSERT(pressKey(window, *view, QKeySequence(Qt::ALT | Qt::Key_Left)));
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(shows(*view, a1Second));
		TEST_ASSERT(pressKey(window, *view, QKeySequence(Qt::ALT | Qt::Key_Right)));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(shows(*view, root4));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.back")).ok);
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		const Viewport a1Third = setViewport(*view, 0.6, QPointF(-2, -2));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.forward")).ok);
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(shows(*view, root4));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.back")).ok);
		TEST_ASSERT(at(*view, ids.light, { ids.a1 }));
		TEST_ASSERT(shows(*view, a1Third));

		// A2 and A2/A3 are first visits: fitted.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.up")).ok);
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(view->openInstance(ids.a2));
		TEST_ASSERT(at(*view, ids.light, { ids.a2 }));
		TEST_ASSERT(fitted(*view));
		TEST_ASSERT(view->openInstance(ids.a3));
		TEST_ASSERT(at(*view, ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_ASSERT(fitted(*view));
		// Two levels up at once (breadcrumb): the root's viewport.
		TEST_ASSERT(UnitTest::Gui::click(crumb(*view, 0)));
		TEST_ASSERT(at(*view, ids.root, {}));
		TEST_ASSERT(shows(*view, root4));
	}

	// view.split: the new view starts without remembered levels (its first visits are fitted), and neither view's
	// viewports show in the other.
	TEST_FUNCTION(splitViewKeepsItsOwn)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NavigationTestHelpers;
		using namespace ViewportPerLevelTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Fixture ids;
		TEST_ASSERT(openFixture(window, ids));
		SheetView* left = &window.sheetView();
		// The left view remembers A1 at 2.5 and the root at 0.7.
		TEST_ASSERT(left->openInstance(ids.a1));
		const Viewport leftA1 = setViewport(*left, 2.5, QPointF(3, 3));
		TEST_ASSERT(left->openParent());
		setViewport(*left, 0.7, QPointF(-5, 2));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.split")).ok);
		QApplication::processEvents();
		TEST_ASSERT(window.sheetViews().size() == 2);
		SheetView* right = &window.sheetView();
		TEST_ASSERT(right != left);
		if (right == left)
			return;
		TEST_ASSERT(at(*right, ids.root, {}));
		const Viewport leftRoot = viewportOf(*left);	// after the split narrowed the left view
		// The right view's first visit of A1 is fitted, not the left view's A1.
		TEST_ASSERT(right->openInstance(ids.a1));
		TEST_ASSERT(at(*right, ids.light, { ids.a1 }));
		TEST_ASSERT(fitted(*right));
		TEST_ASSERT(std::abs(right->zoom() - leftA1.zoom) > 0.01);
		const Viewport rightA1 = setViewport(*right, 1.9, QPointF(-1, 2));
		TEST_ASSERT(right->openParent());
		const Viewport rightRoot = setViewport(*right, 2.2, QPointF(1, -1));
		TEST_ASSERT(right->openInstance(ids.a1));
		TEST_ASSERT(shows(*right, rightA1));

		// The left view still has its own.
		TEST_ASSERT(left->openInstance(ids.a1));
		TEST_ASSERT(shows(*left, leftA1));
		TEST_ASSERT(left->openParent());
		TEST_ASSERT(shows(*left, leftRoot));
		TEST_ASSERT(right->openParent());
		TEST_ASSERT(shows(*right, rightRoot));
	}
};

TEST_INSTANTIATE(TST_viewportPerLevel);
