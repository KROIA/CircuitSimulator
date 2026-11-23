// @file TST_protectionUi.h
// @brief The MCB in the window (T-165): placed into the latch example between L+ and a pushbutton to M, it starts
// open; a click on its symbol switches it on and another off; with Pause When "any protection trip" set, a short (the
// pushbutton) trips it magnetically, the run pauses at that step naming F1, the source stays on, and the symbol shows
// the trip flag. Unthreaded; no sleeps; synthetic input inside ForeignInputGuard, the window exposed first; no dialogs.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_busUi.h"
#include "tests/TST_latchSlice.h"
#include "tests/TST_newPartsUi.h"
#include "tests/TST_selectTool.h"
#include "tests/TST_timeControlUi.h"
#include <QApplication>
#include <QLabel>

namespace ProtectionUiTestHelpers
{
	using namespace CircuitSimulator;

	const QString kMcb1 = QStringLiteral("c8fda0c8-6020-5ebb-a50d-eaa6a50d9d80");
	const QString kPushbuttonNo = QStringLiteral("bcdeff93-a58a-5773-b4ca-d4e99aea198d");

	// One press and release on the sheet view at `position`, a step of simulated time after each.
	inline bool clickAt(ProjectSession& session, SheetView& view, const QPointF& position)
	{
		LatchSliceTestHelpers::press(view, position);
		const bool down = LatchSliceTestHelpers::advance(session, 0.01);
		LatchSliceTestHelpers::release(view, position);
		return LatchSliceTestHelpers::advance(session, 0.01) && down;
	}
}

class TST_protectionUi : public UnitTest::Test
{
	TEST_CLASS(TST_protectionUi)
public:
	TST_protectionUi()
		: Test("TST_protectionUi")
	{
		ADD_TEST(TST_protectionUi::mcbSwitchesAndTrips);
	}

private:
	TEST_FUNCTION(mcbSwitchesAndTrips)
	{
		TEST_START;
		using namespace ProtectionUiTestHelpers;
		using LatchSliceTestHelpers::flag;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		ProjectSession& session = window.session();

		// F1 at (36,8) fed from the end of L+ (30,4); a pushbutton at (36,14) from its pin 2 to the end of M (30,20).
		const CommandResult mcb = session.run(QStringLiteral("edit.place"), { { "definition", kMcb1 }, { "x", 36 }, { "y", 8 } });
		const CommandResult button = session.run(QStringLiteral("edit.place"), { { "definition", kPushbuttonNo }, { "x", 36 }, { "y", 14 } });
		TEST_ASSERT(mcb.ok && button.ok);
		using BusUiTestHelpers::points;
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(30, 4), QPoint(36, 4), QPoint(36, 6) }) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(36, 10), QPoint(36, 12) }) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", points({ QPoint(36, 16), QPoint(36, 20), QPoint(30, 20) }) } }).ok);
		const Id f1 = Id(mcb.data.toULongLong());
		const QString tag = NewPartsUiTestHelpers::tagOf(window, f1);
		const QString buttonTag = NewPartsUiTestHelpers::tagOf(window, Id(button.data.toULongLong()));
		TEST_COMPARE(tag, QString("F1"));

		QMenu* menu = window.simulationControls().pauseWhenMenu();
		QAction* trip = TimeControlUiTestHelpers::menuAction(menu, QStringLiteral("sim.pauseWhen.protectionTrip"));
		TEST_ASSERT(trip && !trip->isChecked());
		if (trip)
			trip->trigger();

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		SheetView& view = window.sheetView();
		const std::optional<QPointF> at = view.viewportPosition(f1);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.05));
		TEST_ASSERT(!flag(session, QStringLiteral("F1.closed")));	// rest position: open

		// A click switches it on, another off, a third on again.
		for (const bool closed : { true, false, true })
		{
			TEST_ASSERT(clickAt(session, view, *at));
			TEST_ASSERT_M(flag(session, QStringLiteral("F1.closed")) == closed, closed ? "on" : "off");
		}
		TEST_ASSERT(!flag(session, QStringLiteral("F1.tripped")));
		const QColor before = NewPartsUiTestHelpers::pixelAt(view, QPointF(36 - 1.37, 8 - 1.1));	// the trip flag, hidden

		// The short trips it; the run pauses at that step.
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", buttonTag + ".switchManual" }, { "kind", "set" }, { "value", true } }).ok);
		const CommandResult paused = session.run(QStringLiteral("sim.advance"), { { "seconds", 1.0 } });
		QApplication::processEvents();
		TEST_ASSERT(paused.ok && paused.data.toDouble() < 0.2);
		TEST_ASSERT(flag(session, QStringLiteral("F1.tripped")));
		TEST_ASSERT(!flag(session, QStringLiteral("F1.closed")));
		TEST_ASSERT(!flag(session, QStringLiteral("G1.tripped")));
		QLabel* mode = UnitTest::Gui::find<QLabel>("statusBar.mode");
		TEST_ASSERT_M(mode && mode->text().contains(tag), mode ? mode->text().toStdString() : "no mode field");
		const QColor after = NewPartsUiTestHelpers::pixelAt(view, QPointF(36 - 1.37, 8 - 1.1));
		TEST_ASSERT_M(after != before && after.red() > after.blue() + 40, after.name().toStdString() + " vs " + before.name().toStdString());

		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", buttonTag + ".switchManual" }, { "kind", "set" }, { "value", false } }).ok);
		if (trip)
			trip->trigger();
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_protectionUi);
