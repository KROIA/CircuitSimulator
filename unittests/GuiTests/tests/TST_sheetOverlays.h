// @file TST_sheetOverlays.h
// @brief Tests of the sheet view's simulation overlays (T-049): the legend shows only while simulating and while
// switched on; view.toggleLegend and view.toggleFlow switch them, in the main window through checkable actions (C is
// the flow action's shortcut) and ribbon buttons. No sleeps; synthetic input only.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QAbstractButton>
#include <QApplication>
#include <QFile>

namespace SheetOverlaysTestHelpers
{
	using namespace CircuitSimulator;

	// Pixels of `colour` inside the legend's rectangle of the view's image (device pixels). The view takes no focus,
	// so no keyboard cursor is drawn (I-025).
	inline int legendPixels(SheetView& view, const QColor& colour)
	{
		view.setFocusPolicy(Qt::NoFocus);
		view.clearFocus();
		const QImage image = view.grab().toImage();
		const qreal ratio = image.devicePixelRatio();
		const QRectF box = legendRect(QRectF(view.rect()));
		const QRect inner = QRectF(box.topLeft() * ratio, box.bottomRight() * ratio).toRect().adjusted(3, 3, -3, -3).intersected(image.rect());
		int count = 0;
		for (int y = inner.top(); y <= inner.bottom(); ++y)
			for (int x = inner.left(); x <= inner.right(); ++x)
				if (image.pixelColor(x, y) == colour)
					++count;
		return count;
	}
}

class TST_sheetOverlays : public UnitTest::Test
{
	TEST_CLASS(TST_sheetOverlays)
public:
	TST_sheetOverlays()
		: Test("TST_sheetOverlays")
	{
		ADD_TEST(TST_sheetOverlays::legendOnlyWhileSimulating);
		ADD_TEST(TST_sheetOverlays::flowToggle);
		ADD_TEST(TST_sheetOverlays::windowActions);
	}

private:
	TEST_FUNCTION(legendOnlyWhileSimulating)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SheetOverlaysTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		session.setThreaded(false);
		SheetView view(7);
		view.resize(900, 600);
		view.setSession(&session);
		addSheetViewCommands(session.registry(), [&view]() { return &view; });
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		const QColor panel = Theme::get(Theme::Kind::Dark).panel;

		// Edit mode: switched on, but not shown.
		TEST_ASSERT(view.legendEnabled() && !view.legendVisible());
		TEST_COMPARE(legendPixels(view, panel), 0);

		// Simulating: shown.
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QCoreApplication::processEvents();
		TEST_ASSERT(view.frame() != nullptr);
		TEST_ASSERT(view.legendVisible());
		TEST_ASSERT(legendPixels(view, panel) > 200);

		// Switched off through the command, then on again with an explicit argument.
		CommandResult result = session.run(QStringLiteral("view.toggleLegend"));
		TEST_ASSERT(result.ok && !result.data.toBool());
		TEST_ASSERT(!view.legendEnabled() && !view.legendVisible());
		TEST_COMPARE(legendPixels(view, panel), 0);
		result = session.run(QStringLiteral("view.toggleLegend"), { { "on", true } });
		TEST_ASSERT(result.ok && result.data.toBool());
		TEST_ASSERT(view.legendVisible());

		// Stopped: gone, though still switched on.
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QCoreApplication::processEvents();
		TEST_ASSERT(view.frame() == nullptr);
		TEST_ASSERT(view.legendEnabled() && !view.legendVisible());
		TEST_COMPARE(legendPixels(view, panel), 0);
	}

	TEST_FUNCTION(flowToggle)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SheetOverlaysTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		SheetView view(8);
		view.setSession(&session);
		TEST_ASSERT(view.flowVisible());	// on by default, as the web app

		// The view itself does not take C: the window's view.toggleFlow action owns that key.
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_C));
		TEST_ASSERT(view.flowVisible());

		// The command, with its default shortcut C; refused without a focused view.
		SheetView* focused = nullptr;
		addSheetViewCommands(session.registry(), [&focused]() { return focused; });
		const CommandInfo* info = session.registry().info(QStringLiteral("view.toggleFlow"));
		TEST_ASSERT(info && info->defaultShortcut == QKeySequence(Qt::Key_C));
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.toggleFlow")));
		TEST_ASSERT(!session.run(QStringLiteral("view.toggleFlow")).ok);
		focused = &view;
		CommandResult result = session.run(QStringLiteral("view.toggleFlow"));
		TEST_ASSERT(result.ok && !result.data.toBool() && !view.flowVisible());
		result = session.run(QStringLiteral("view.toggleFlow"), { { "on", true } });
		TEST_ASSERT(result.ok && result.data.toBool() && view.flowVisible());
	}

	TEST_FUNCTION(windowActions)
	{
		TEST_START;
		using namespace CircuitSimulator;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		SheetView& view = window.sheetView();
		QAction* flow = window.actionHub().action(QStringLiteral("view.toggleFlow"));
		QAction* legend = window.actionHub().action(QStringLiteral("view.toggleLegend"));
		TEST_ASSERT(flow && legend);
		TEST_ASSERT(flow->isCheckable() && legend->isCheckable());
		TEST_COMPARE(flow->shortcut(), QKeySequence(Qt::Key_C));
		TEST_ASSERT(window.actions().contains(flow));	// a window shortcut, also while the View tab is hidden
		TEST_ASSERT(flow->isEnabled() && flow->isChecked() && legend->isChecked());

		// Key C (the action) flips the flow dots once; the checked state follows.
		TEST_ASSERT(UnitTest::Gui::triggerAction(flow));
		TEST_ASSERT(!view.flowVisible() && !flow->isChecked());
		TEST_ASSERT(UnitTest::Gui::triggerAction(flow));
		TEST_ASSERT(view.flowVisible() && flow->isChecked());
		TEST_ASSERT(UnitTest::Gui::triggerAction(legend));
		TEST_ASSERT(!view.legendEnabled() && !legend->isChecked());
		// Through the session the action follows too.
		TEST_ASSERT(window.session().run(QStringLiteral("view.toggleLegend"), { { "on", true } }).ok);
		TEST_ASSERT(view.legendEnabled() && legend->isChecked());

		// Ribbon buttons in the View tab and the Simulation tab, with their own icons.
		for (const char* name : { "ribbon.view.toggleFlow", "ribbon.view.toggleLegend", "ribbon.simulation.view.toggleFlow",
								  "ribbon.simulation.view.toggleLegend" })
			TEST_ASSERT_M(window.findChild<QAbstractButton*>(QString::fromLatin1(name)) != nullptr, std::string(name) + " exists");
		for (const char* icon : { ":/icons/commands/view.toggleFlow.svg", ":/icons/commands/view.toggleLegend.svg" })
			TEST_ASSERT_M(QFile::exists(QString::fromLatin1(icon)), std::string(icon) + " exists");
		TEST_COMPARE(window.session().registry().info(QStringLiteral("view.toggleFlow"))->icon, QStringLiteral(":/icons/commands/view.toggleFlow.svg"));
	}
};

TEST_INSTANTIATE(TST_sheetOverlays);
