// @file TST_fuseRcdUi.h
// @brief RCD and fuse in the window (T-171): placed into the latch example, an RCD (1+N) fed from a mains 1~ switches
// on with a click on its symbol; a fault (a pushbutton and a lamp from L' to PE) trips it with the cause residual, and
// after a switch-on the test button (sim.input) trips it again. A 2 A fuse with a lamp on L+ / M blows on a short (the
// pushbutton), shows the blown mark, stays open after the short is gone, and a click on it replaces it. Unthreaded;
// no sleeps; synthetic input inside ForeignInputGuard, the window exposed first; no dialogs.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_busUi.h"
#include "tests/TST_latchSlice.h"
#include "tests/TST_newPartsUi.h"
#include "tests/TST_protectionUi.h"
#include "tests/TST_selectTool.h"
#include <QApplication>

namespace FuseRcdUiTestHelpers
{
	using namespace CircuitSimulator;

	const QString kRcd2 = QStringLiteral("a5d3fe28-e2a8-535e-95bd-b7339b6a9f12");
	const QString kFuse1 = QStringLiteral("8797b441-9a40-5077-9b8d-d2a32991c146");
	const QString kLamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");
	const QString kGrid1 = QStringLiteral("6dc0010d-51ae-5bce-aec9-c01012c95513");

	inline bool input(ProjectSession& session, const QString& target, bool value)
	{
		return session.run(QStringLiteral("sim.input"), { { "target", target }, { "kind", "set" }, { "value", value } }).ok;
	}
}

class TST_fuseRcdUi : public UnitTest::Test
{
	TEST_CLASS(TST_fuseRcdUi)
public:
	TST_fuseRcdUi()
		: Test("TST_fuseRcdUi")
	{
		ADD_TEST(TST_fuseRcdUi::rcdTripsAndFuseIsReplaced);
	}

private:
	TEST_FUNCTION(rcdTripsAndFuseIsReplaced)
	{
		TEST_START;
		using namespace FuseRcdUiTestHelpers;
		using LatchSliceTestHelpers::advance;
		using LatchSliceTestHelpers::flag;
		using ProtectionUiTestHelpers::clickAt;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		ProjectSession& session = window.session();

		// Mains 1~ at (30,32) (L 32,30; N 32,32; PE 32,34) feeding the RCD at (38,32); the fault S at (38,38) and lamp at
		// (38,44) from 2 (L') to PE. The fuse at (46,8) from the end of L+ (30,4), its lamp at (46,14) to the end of M
		// (30,20); a pushbutton at (50,14) across that lamp.
		const auto place = [&](const QString& definition, int x, int y) {
			const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", definition }, { "x", x }, { "y", y } });
			return placed.ok ? Id(placed.data.toULongLong()) : Id(0);
		};
		const Id rcd = place(kRcd2, 38, 32);
		const Id fault = place(ProtectionUiTestHelpers::kPushbuttonNo, 38, 38);
		const Id faultLamp = place(kLamp, 38, 44);
		const Id fuse = place(kFuse1, 46, 8);
		const Id lamp = place(kLamp, 46, 14);
		const Id shortButton = place(ProtectionUiTestHelpers::kPushbuttonNo, 50, 14);
		const Id mains = place(kGrid1, 30, 32);
		TEST_ASSERT(rcd && fault && faultLamp && fuse && lamp && shortButton && mains);
		using BusUiTestHelpers::points;
		for (const QVariantList& wire : { points({ QPoint(32, 30), QPoint(38, 30) }),
										  points({ QPoint(32, 32), QPoint(34, 32), QPoint(34, 26), QPoint(40, 26), QPoint(40, 30) }),
										  points({ QPoint(38, 34), QPoint(38, 36) }), points({ QPoint(38, 40), QPoint(38, 42) }),
										  points({ QPoint(38, 46), QPoint(38, 48), QPoint(32, 48), QPoint(32, 34) }),
										  points({ QPoint(30, 4), QPoint(46, 4), QPoint(46, 6) }), points({ QPoint(46, 10), QPoint(46, 12) }),
										  points({ QPoint(46, 16), QPoint(46, 24), QPoint(30, 24), QPoint(30, 20) }),
										  points({ QPoint(46, 10), QPoint(50, 10), QPoint(50, 12) }), points({ QPoint(50, 16), QPoint(50, 18), QPoint(46, 18) }) })
			TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", wire } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", qulonglong(fuse) }, { "key", "ratedCurrent" }, { "value", 2 } }).ok);
		const QString rcdTag = NewPartsUiTestHelpers::tagOf(window, rcd);
		const QString fuseTag = NewPartsUiTestHelpers::tagOf(window, fuse);
		const QString faultTag = NewPartsUiTestHelpers::tagOf(window, fault);
		const QString shortTag = NewPartsUiTestHelpers::tagOf(window, shortButton);
		const QString lampTag = NewPartsUiTestHelpers::tagOf(window, lamp);
		TEST_COMPARE(rcdTag, QString("F1"));
		TEST_COMPARE(fuseTag, QString("F2"));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.fit")).ok);	// the fuse is right of the latch
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		SheetView& view = window.sheetView();
		const std::optional<QPointF> rcdAt = view.viewportPosition(rcd);
		const std::optional<QPointF> fuseAt = view.viewportPosition(fuse);
		TEST_ASSERT(rcdAt.has_value() && fuseAt.has_value());
		if (!rcdAt || !fuseAt)
			return;
		TEST_ASSERT(advance(session, 0.05));
		TEST_ASSERT(!flag(session, rcdTag + ".closed"));	// rest position: open
		TEST_ASSERT(flag(session, fuseTag + ".closed"));	// a fuse starts inserted
		TEST_ASSERT(flag(session, lampTag + ".on"));

		// RCD: a click switches it on; the fault trips it (residual); after a switch-on the test button trips it.
		TEST_ASSERT(clickAt(session, view, *rcdAt));
		TEST_ASSERT(flag(session, rcdTag + ".closed"));
		TEST_ASSERT(input(session, faultTag + ".switchManual", true));
		TEST_ASSERT(advance(session, 0.05));
		TEST_ASSERT(flag(session, rcdTag + ".tripped"));
		TEST_ASSERT(!flag(session, rcdTag + ".closed"));
		TEST_COMPARE(session.run(QStringLiteral("query.signal"), { { "signal", rcdTag + ".cause" } }).data.toString(), QString("residual"));
		TEST_ASSERT(!flag(session, NewPartsUiTestHelpers::tagOf(window, mains) + ".tripped"));
		TEST_ASSERT(input(session, faultTag + ".switchManual", false));
		TEST_ASSERT(clickAt(session, view, *rcdAt));
		TEST_ASSERT(flag(session, rcdTag + ".closed"));
		TEST_ASSERT(!flag(session, rcdTag + ".tripped"));
		TEST_ASSERT(input(session, rcdTag + ".test", true));
		TEST_ASSERT(advance(session, 0.05));
		TEST_ASSERT(flag(session, rcdTag + ".tripped"));
		TEST_ASSERT(input(session, rcdTag + ".test", false));

		// Fuse: the short blows it before the source breaker; the blown mark shows; a click replaces it.
		QApplication::processEvents();
		const QColor intact = NewPartsUiTestHelpers::pixelAt(view, QPointF(46.2, 8.5));
		TEST_ASSERT(input(session, shortTag + ".switchManual", true));
		TEST_ASSERT(advance(session, 0.05));
		TEST_ASSERT(input(session, shortTag + ".switchManual", false));
		TEST_ASSERT(advance(session, 0.05));
		QApplication::processEvents();
		TEST_ASSERT(flag(session, fuseTag + ".tripped"));
		TEST_ASSERT(!flag(session, QStringLiteral("G1.tripped")));
		TEST_ASSERT(!flag(session, lampTag + ".on"));	// stays open after the short
		const QColor blown = NewPartsUiTestHelpers::pixelAt(view, QPointF(46.2, 8.5));
		TEST_ASSERT_M(blown != intact && blown.red() > blown.blue() + 40, blown.name().toStdString() + " vs " + intact.name().toStdString());
		TEST_ASSERT(clickAt(session, view, *fuseAt));
		TEST_ASSERT(!flag(session, fuseTag + ".tripped"));
		TEST_ASSERT(flag(session, fuseTag + ".closed"));
		TEST_ASSERT(flag(session, lampTag + ".on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_fuseRcdUi);
