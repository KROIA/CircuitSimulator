// @file TST_latchSlice.h
// @brief The vertical slice (T-033): open the latch example in the main window, start through the ribbon button,
// hold S2 with the operate tool, K1 latches, H1 lights after the timer, S1 drops everything, stop. Unthreaded:
// sim.advance drives the time; frames arrive by processing events. No sleeps; positions from the test hooks.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QTabWidget>
#include <QToolButton>

namespace LatchSliceTestHelpers
{
	using namespace CircuitSimulator;

	inline void mouse(QWidget& view, QEvent::Type type, const QPointF& position, Qt::MouseButton button, Qt::MouseButtons buttons)
	{
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, Qt::NoModifier);
		QApplication::sendEvent(&view, &event);
	}

	inline void press(SheetView& view, const QPointF& position)
	{
		mouse(view, QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton);
	}

	inline void release(SheetView& view, const QPointF& position)
	{
		mouse(view, QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton);
	}

	// The boolean value of `signal` in the latest frame; false when there is none.
	inline bool flag(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok && result.data.toBool();
	}

	inline bool advance(ProjectSession& session, double seconds)
	{
		const bool ok = session.run(QStringLiteral("sim.advance"), { { "seconds", seconds } }).ok;
		QCoreApplication::processEvents();	// delivers the queued frame to the view
		return ok;
	}

	// Makes the ribbon tab with object name `tab` current, through its tab bar.
	inline bool selectRibbonTab(const QString& tab)
	{
		QWidget* page = UnitTest::Gui::find<QWidget>(tab);
		QWidget* parent = page ? page->parentWidget() : nullptr;
		while (parent && !qobject_cast<QTabWidget*>(parent))
			parent = parent->parentWidget();
		QTabWidget* tabs = qobject_cast<QTabWidget*>(parent);
		return tabs && UnitTest::Gui::selectTab(tabs, tabs->tabText(tabs->indexOf(page)));
	}
}

class TST_latchSlice : public UnitTest::Test
{
	TEST_CLASS(TST_latchSlice)
public:
	TST_latchSlice()
		: Test("TST_latchSlice")
	{
		ADD_TEST(TST_latchSlice::ribbonAndTitle);
		ADD_TEST(TST_latchSlice::operateLatch);
		ADD_TEST(TST_latchSlice::operateToolIdleInEditMode);
	}

private:
	TEST_FUNCTION(ribbonAndTitle)
	{
		TEST_START;
		using namespace LatchSliceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		for (const char* name : { "ribbon.file.open", "ribbon.file.example.latch", "ribbon.file.example.stardelta", "ribbon.file.example.nested", "ribbon.sim.start", "ribbon.sim.stop", "ribbon.sim.pause" })
			TEST_ASSERT_M(UnitTest::Gui::find<QToolButton>(name) != nullptr, std::string("ribbon button ") + name);
		QToolButton* start = UnitTest::Gui::find<QToolButton>("ribbon.sim.start");
		TEST_ASSERT(!start->isEnabled());	// nothing open yet
		QLabel* mode = UnitTest::Gui::find<QLabel>("statusBar.mode");
		TEST_ASSERT(mode && !mode->text().isEmpty());

		// The example button opens the example; the title shows the project's name.
		TEST_ASSERT(selectRibbonTab("ribbon.tab.file"));
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QToolButton>("ribbon.file.example.stardelta")));
		const Definition* root = window.session().context().project.definition(window.session().context().project.root);
		TEST_ASSERT(root);
		const QString title = window.windowTitle();
		TEST_ASSERT_M(title.contains(localized(root->name, "en")) || title.contains(localized(root->name, "de")), "the title names the project");
		TEST_ASSERT(start->isEnabled());

		// A file that does not exist is refused (a message box) and the project stays.
		UnitTest::Gui::onNextMessageBox(QStringLiteral("OK"));
		TEST_ASSERT(!window.openProject(QStringLiteral("no/such/file.csim")));
		TEST_COMPARE(window.windowTitle(), title);
	}

	TEST_FUNCTION(operateLatch)
	{
		TEST_START;
		using namespace LatchSliceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		SheetView* view = UnitTest::Gui::find<SheetView>("sheetView.1");
		TEST_ASSERT(view == &window.sheetView());
		QLabel* mode = UnitTest::Gui::find<QLabel>("statusBar.mode");
		const QString editText = mode->text();

		// Start through the ribbon button: simulation mode, the start frame reaches the view.
		TEST_ASSERT(selectRibbonTab("ribbon.tab.simulation"));
		QToolButton* start = UnitTest::Gui::find<QToolButton>("ribbon.sim.start");
		QToolButton* stop = UnitTest::Gui::find<QToolButton>("ribbon.sim.stop");
		TEST_ASSERT(start && stop && start->isEnabled() && !stop->isEnabled());
		TEST_ASSERT(UnitTest::Gui::click(start));
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(mode->text() != editText);
		TEST_ASSERT(!start->isEnabled() && stop->isEnabled());
		QCoreApplication::processEvents();
		TEST_ASSERT_M(view->frame() != nullptr, "the view got the start frame");
		TEST_COMPARE_F(view->frame()->time, 0.0, 1e-12);

		const std::optional<QPointF> s1 = view->viewportPosition(QStringLiteral("S1"));
		const std::optional<QPointF> s2 = view->viewportPosition(QStringLiteral("S2"));
		TEST_ASSERT(s1 && s2);

		// Hold S2: K1 pulls in and the motor runs.
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, "K1.on"));
		press(*view, *s2);
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(flag(session, "K1.on"));
		TEST_ASSERT(flag(session, "M1.on"));
		TEST_ASSERT(view->frame() && view->frame() == session.context().runner->frame());
		TEST_COMPARE_F(view->frame()->time, 0.2, 1e-6);

		// Release: K1 holds itself; H1 lights after the timer (3 s).
		release(*view, *s2);
		TEST_ASSERT(advance(session, 1.0));
		TEST_ASSERT(flag(session, "K1.on"));
		TEST_ASSERT(!flag(session, "H1.on"));
		TEST_ASSERT(advance(session, 2.5));
		TEST_ASSERT(flag(session, "K1.on"));
		TEST_ASSERT(flag(session, "H1.on"));
		TEST_COMPARE_F(view->frame()->time, 3.7, 1e-6);

		// S1 (stop button) drops everything.
		press(*view, *s1);
		TEST_ASSERT(advance(session, 0.1));
		release(*view, *s1);
		TEST_ASSERT(advance(session, 0.2));
		TEST_ASSERT(!flag(session, "K1.on"));
		TEST_ASSERT(!flag(session, "M1.on"));
		TEST_ASSERT(!flag(session, "H1.on"));

		// The recording holds exactly the four hook clicks.
		TEST_COMPARE(session.context().runner->stimulusLog().size(), size_t(4));

		// Stop through the stop button: edit mode, the view drops the frame.
		TEST_ASSERT(UnitTest::Gui::click(stop));
		TEST_ASSERT(!session.context().simulating());
		TEST_COMPARE(mode->text(), editText);
		TEST_ASSERT(start->isEnabled() && !stop->isEnabled());
		TEST_ASSERT(view->frame() == nullptr);
	}

	TEST_FUNCTION(operateToolIdleInEditMode)
	{
		TEST_START;
		using namespace LatchSliceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		SheetView view(9);
		view.resize(800, 600);
		view.setSession(&session);
		OperateTool tool(session);
		view.setTool(&tool);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		const std::optional<QPointF> s2 = view.viewportPosition(QStringLiteral("S2"));
		TEST_ASSERT(s2.has_value());

		// Edit mode: the press is not taken (the view ignores it) and nothing changes.
		QMouseEvent event(QEvent::MouseButtonPress, *s2, view.mapToGlobal(*s2), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
		TEST_ASSERT(!tool.mousePress(view, &event));
		TEST_ASSERT(!session.context().simulating());
		TEST_COMPARE(session.undoStack().count(), 0);

		// Toggle mode: one toggle per press, nothing on release.
		TEST_ASSERT(session.run(QStringLiteral("edit.setActionBinding"),
								{ { "instance", "S2" }, { "key", "switchManual" },
								  { "binding", QVariantList{ QVariantMap{ { "kind", "mouse" }, { "mode", "toggle" } } } } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		press(view, *s2);
		release(view, *s2);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(flag(session, "K1.on"));
		const std::vector<Stimulus> log = session.context().runner->stimulusLog();
		TEST_COMPARE(log.size(), size_t(1));
		TEST_ASSERT(!log.empty() && log.front().kind == Stimulus::Kind::ToggleInput);
		view.setTool(nullptr);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_latchSlice);
