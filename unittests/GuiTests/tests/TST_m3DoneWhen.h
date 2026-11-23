// @file TST_m3DoneWhen.h
// @brief The M3 done-when scenario through the GUI (T-090; roadmap M3: "a nested example with two differently
// parameterized instances runs with per-instance views"): File > Open Example opens the nested example, Simulation >
// Start runs it, View > Split twice gives the root and the two instances A1 and A2 of "Delayed light" side by side,
// a click on S1 in the root view drives the input, and each view shows its own instance's live state: A1's lamp lit
// (frame, hover text and the lamp colour on screen), A2's dark, until S2 lights it 5 s later. Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/TST_m3Helpers.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QDockWidget>

class TST_m3DoneWhen : public UnitTest::Test
{
	TEST_CLASS(TST_m3DoneWhen)
public:
	TST_m3DoneWhen()
		: Test("TST_m3DoneWhen")
	{
		ADD_TEST(TST_m3DoneWhen::nestedRunsWithPerInstanceViews);
	}

private:
	TEST_FUNCTION(nestedRunsWithPerInstanceViews)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using NavigationTestHelpers::at;
		using NestedSliceUiTestHelpers::doubleClickOn;
		using NestedSliceUiTestHelpers::viewFlag;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		// 1. Open the example through the GUI.
		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		TEST_ASSERT(window.sheetViews().size() == 1);
		SheetView* rootView = &window.sheetView();
		TEST_ASSERT(at(*rootView, ids.root, {}));

		// 2. Start the simulation (Simulation > Start).
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(session.context().simulating());
		QApplication::processEvents();
		TEST_ASSERT(rootView->frame() != nullptr);

		// 3. View > Split twice: three views side by side; the second goes into A1, the third into A2 (double click,
		// the operate tool pushes in).
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.view"), QStringLiteral("view.split")));
		SheetView* a1View = &window.sheetView();
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.view"), QStringLiteral("view.split")));
		SheetView* a2View = &window.sheetView();
		TEST_COMPARE(window.sheetViews().size(), std::size_t(3));
		TEST_ASSERT(a1View != rootView && a2View != rootView && a1View != a2View);
		if (a1View == rootView || a2View == rootView || a1View == a2View)
			return;
		TEST_ASSERT(focusAndFit(window, *a1View));
		TEST_ASSERT(doubleClickOn(*a1View, QStringLiteral("A1")));
		TEST_ASSERT(at(*a1View, ids.light, { ids.a1 }));
		TEST_ASSERT(focusAndFit(window, *a2View));
		TEST_ASSERT(doubleClickOn(*a2View, QStringLiteral("A2")));
		TEST_ASSERT(at(*a2View, ids.light, { ids.a2 }));
		TEST_ASSERT(at(*rootView, ids.root, {}));

		// Side by side: all three visible, left to right, at the same height.
		for (SheetView* view : { rootView, a1View, a2View })
			TEST_ASSERT(view->isVisible() && view->width() > 100 && view->height() > 100);
		const int rootX = rootView->mapTo(&window, QPoint(0, 0)).x();
		const QPoint a1At = a1View->mapTo(&window, QPoint(0, 0));
		const QPoint a2At = a2View->mapTo(&window, QPoint(0, 0));
		TEST_ASSERT_M(rootX + rootView->width() <= a1At.x() && a1At.x() + a1View->width() <= a2At.x(), "root | A1 | A2");
		TEST_COMPARE(a1At.y(), a2At.y());
		// The tab titles name the instance.
		TEST_ASSERT_M(NavigationTestHelpers::tabTitle(*a1View).startsWith(QStringLiteral("A1")), NavigationTestHelpers::tabTitle(*a1View).toStdString());
		TEST_ASSERT_M(NavigationTestHelpers::tabTitle(*a2View).startsWith(QStringLiteral("A2")), NavigationTestHelpers::tabTitle(*a2View).toStdString());

		// Before the input both lamps are dark.
		TEST_ASSERT(viewFlag(*a1View, ids.h1, QStringLiteral("on")) == std::optional<bool>(false));
		TEST_ASSERT(viewFlag(*a2View, ids.h1, QStringLiteral("on")) == std::optional<bool>(false));

		// 4. Drive an input: a click on S1 in the root view; 2.5 s later A1's timer (2 s) has lit its lamp, A2's
		// (5 s, and not even started) has not.
		TEST_ASSERT(focusAndFit(window, *rootView));
		const std::optional<QPointF> s1 = rootView->viewportPosition(QStringLiteral("S1"));
		TEST_ASSERT(s1.has_value());
		if (!s1)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(rootView, s1->toPoint()));
		TEST_ASSERT(ParityTestHelpers::advance(session, 2.5));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.1));	// a second frame: the lit fill fades in on simulation time (T-163)
		TEST_ASSERT(ParityTestHelpers::flag(session, QStringLiteral("A1/H1.on")));
		TEST_ASSERT(!ParityTestHelpers::flag(session, QStringLiteral("A2/H1.on")));

		// 5. Each view shows its own instance: the frame at its path, the lamp's live value, the hover text and the
		// lit lamp colour on screen.
		TEST_ASSERT(a1View->frame() != nullptr && a1View->framePath() == InstancePath{ ids.a1 });
		TEST_ASSERT(a2View->frame() != nullptr && a2View->framePath() == InstancePath{ ids.a2 });
		TEST_ASSERT(a1View->frame() == a2View->frame());	// one frame, two paths into it
		TEST_ASSERT(viewFlag(*a1View, ids.h1, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT(viewFlag(*a2View, ids.h1, QStringLiteral("on")) == std::optional<bool>(false));
		const QString a1Hover = hoverText(*a1View, ids.h1);
		const QString a2Hover = hoverText(*a2View, ids.h1);
		TEST_ASSERT_M(a1Hover.contains(QStringLiteral("on: true")), a1Hover.toStdString());
		TEST_ASSERT_M(a2Hover.contains(QStringLiteral("on: false")), a2Hover.toStdString());
		const Definition* light = project.definition(ids.light);
		TEST_ASSERT(light != nullptr);
		if (!light)
			return;
		const QRectF lampBox = instanceBounds(project, *light->instance(ids.h1));
		constexpr int kLit = 100;	// the lit fill is the lamp colour at 90 % over the theme's fill, not the theme's lamp colour (T-163)
		const int a1Lit = colourInBox(*a1View, lampBox, ParityTestHelpers::themeOf(*a1View).lamp, kLit);
		const int a2Lit = colourInBox(*a2View, lampBox, ParityTestHelpers::themeOf(*a2View).lamp, kLit);
		TEST_ASSERT_M(a1Lit > 20 && a2Lit == 0, QStringLiteral("lamp pixels A1 %1, A2 %2").arg(a1Lit).arg(a2Lit).toStdString());

		// S2 starts A2's timer: 5 s later its view lights too, A1's stays lit.
		const std::optional<QPointF> s2 = rootView->viewportPosition(QStringLiteral("S2"));
		TEST_ASSERT(s2.has_value());
		if (!s2)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(rootView, s2->toPoint()));
		TEST_ASSERT(ParityTestHelpers::advance(session, 4.9));
		TEST_ASSERT(viewFlag(*a2View, ids.h1, QStringLiteral("on")) == std::optional<bool>(false));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.2));
		TEST_ASSERT(viewFlag(*a2View, ids.h1, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT(viewFlag(*a1View, ids.h1, QStringLiteral("on")) == std::optional<bool>(true));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.1));	// a second frame (T-163)
		TEST_ASSERT(colourInBox(*a2View, lampBox, ParityTestHelpers::themeOf(*a2View).lamp, kLit) > 20);

		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));
		TEST_ASSERT(!session.context().simulating());
		TEST_ASSERT(a1View->frame() == nullptr && a2View->frame() == nullptr);
	}
};

TEST_INSTANTIATE(TST_m3DoneWhen);
