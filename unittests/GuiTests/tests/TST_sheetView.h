// @file TST_sheetView.h
// @brief Tests of the sheet view (T-032): zoom keeps the point under the cursor, the test hooks find K1 again at
// three zoom levels, middle-button pan, fit (F) and the cursor grid position; the idle prebuild of the next wheel
// zoom (I-039). No sleeps; synthetic input only.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QMouseEvent>
#include <QWheelEvent>
#include <cmath>

namespace SheetViewTestHelpers
{
	using namespace CircuitSimulator;

	// A session with the latch example open.
	inline bool openLatch(ProjectSession& session)
	{
		return session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok;
	}

	// Wheel notches at a viewport point (UnitTest::Gui::wheel always uses the centre).
	inline void wheelAt(QWidget& view, const QPointF& position, int notches)
	{
		QWheelEvent event(position, view.mapToGlobal(position), QPoint(), QPoint(0, notches * 120), Qt::NoButton,
						  Qt::NoModifier, Qt::NoScrollPhase, false);
		QApplication::sendEvent(&view, &event);
	}

	inline void mouse(QWidget& view, QEvent::Type type, const QPointF& position, Qt::MouseButton button, Qt::MouseButtons buttons)
	{
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, Qt::NoModifier);
		QApplication::sendEvent(&view, &event);
	}

	inline double distance(const QPointF& a, const QPointF& b)
	{
		return std::hypot(a.x() - b.x(), a.y() - b.y());
	}

	// The tag of the device of `element` in the view's block; empty when it is no instance bound to a device.
	inline QString tagOf(const SheetView& view, Id element)
	{
		const Definition* block = view.project()->definition(view.block());
		const Instance* instance = block ? block->instance(element) : nullptr;
		const Device* device = instance ? block->device(instance->device()) : nullptr;
		return device ? device->tag : QString();
	}
}

class TST_sheetView : public UnitTest::Test
{
	TEST_CLASS(TST_sheetView)
public:
	TST_sheetView()
		: Test("TST_sheetView")
	{
		ADD_TEST(TST_sheetView::zoomKeepsPointUnderCursor);
		ADD_TEST(TST_sheetView::viewportPositionHitsK1);
		ADD_TEST(TST_sheetView::panFitAndCursorPosition);
		ADD_TEST(TST_sheetView::prebuildsNextWheelZoom);
	}

private:
	TEST_FUNCTION(zoomKeepsPointUnderCursor)
	{
		TEST_START;
		using namespace SheetViewTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		TEST_ASSERT(openLatch(session));
		SheetView view(1);
		view.resize(800, 600);
		view.setSession(&session);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		TEST_ASSERT(UnitTest::Gui::find<SheetView>("sheetView.1") == &view);

		view.setZoom(1, QPointF());
		const QPointF anchor(213, 147);	// off centre, so a zoom about the centre would move it
		const QPointF fixed = view.toGrid(anchor);
		for (int notches : { 1, 2, -1, -3, 4 })
		{
			const double before = view.zoom();
			wheelAt(view, anchor, notches);
			TEST_ASSERT_M(std::abs(view.zoom() - before) > 1e-9, "the wheel zooms");
			TEST_ASSERT_M(distance(view.toGrid(anchor), fixed) < 1e-9, "the grid point under the cursor stays");
		}

		// Clamped to 20-300 %, the point still fixed.
		wheelAt(view, anchor, 30);
		TEST_COMPARE(view.zoom(), SheetView::kMaxZoom);
		TEST_ASSERT(distance(view.toGrid(anchor), fixed) < 1e-9);
		wheelAt(view, anchor, -60);
		TEST_COMPARE(view.zoom(), SheetView::kMinZoom);
		TEST_ASSERT(distance(view.toGrid(anchor), fixed) < 1e-9);

		// The driver's wheel (at the centre) zooms too.
		const QPointF centre = QRectF(view.rect()).center();
		const QPointF centreGrid = view.toGrid(centre);
		TEST_ASSERT(UnitTest::Gui::wheel(&view, 2));
		TEST_ASSERT(view.zoom() > SheetView::kMinZoom);
		TEST_ASSERT(distance(view.toGrid(centre), centreGrid) < 1);	// the driver's centre is an integer point
	}

	TEST_FUNCTION(viewportPositionHitsK1)
	{
		TEST_START;
		using namespace SheetViewTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		TEST_ASSERT(openLatch(session));
		SheetView view(2);
		view.resize(800, 600);
		view.setSession(&session);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		TEST_ASSERT(UnitTest::Gui::find<SheetView>("sheetView.2") == &view);

		const QPointF centre = QRectF(view.rect()).center();
		for (double zoom : { 0.25, 1.0, 2.5 })
		{
			view.setZoom(zoom, centre);
			std::optional<QPointF> position = view.viewportPosition(QStringLiteral("K1"));
			TEST_ASSERT(position.has_value());
			view.setOrigin(view.origin() + (*position - centre) / view.pixelsPerGrid());	// bring K1 into view
			position = view.viewportPosition(QStringLiteral("K1"));
			TEST_ASSERT(position.has_value());
			TEST_ASSERT_M(QRectF(view.rect()).contains(*position), "K1 is in view");
			TEST_COMPARE(tagOf(view, view.elementAt(*position)), QStringLiteral("K1"));
			TEST_COMPARE(tagOf(view, view.elementAt(position->toPoint())), QStringLiteral("K1"));	// as a click would
		}

		// Other spellings, and names that are not on the sheet.
		const std::optional<QPointF> lower = view.viewportPosition(QStringLiteral("-k1"));
		TEST_ASSERT(lower.has_value());
		const CircuitSimulator::Id k1 = view.elementAt(*lower);
		TEST_COMPARE(tagOf(view, k1), QStringLiteral("K1"));
		const std::optional<QPointF> byNumber = view.viewportPosition(QStringLiteral("#%1").arg(k1));
		TEST_ASSERT(byNumber.has_value() && view.elementAt(*byNumber) == k1);
		const std::optional<QPointF> byId = view.viewportPosition(k1);
		TEST_ASSERT(byId.has_value() && view.elementAt(*byId) == k1);
		TEST_ASSERT(!view.viewportPosition(QStringLiteral("X99")).has_value());
		TEST_ASSERT(!view.viewportPosition(QStringLiteral("K1.noSuchPin")).has_value());
	}

	TEST_FUNCTION(panFitAndCursorPosition)
	{
		TEST_START;
		using namespace SheetViewTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		TEST_ASSERT(openLatch(session));
		SheetView view(3);
		view.resize(800, 600);
		view.setSession(&session);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		const double fitZoom = view.zoom();
		const QPointF fitOrigin = view.origin();

		// Middle button: the sheet follows the mouse.
		view.setZoom(1, QPointF());
		const QPointF origin = view.origin();
		mouse(view, QEvent::MouseButtonPress, QPointF(100, 100), Qt::MiddleButton, Qt::MiddleButton);
		mouse(view, QEvent::MouseMove, QPointF(130, 110), Qt::NoButton, Qt::MiddleButton);
		mouse(view, QEvent::MouseMove, QPointF(150, 120), Qt::NoButton, Qt::MiddleButton);
		mouse(view, QEvent::MouseButtonRelease, QPointF(150, 120), Qt::MiddleButton, Qt::NoButton);
		TEST_ASSERT(distance(view.origin(), origin - QPointF(50, 20) / view.pixelsPerGrid()) < 1e-9);

		// F fits again.
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_F));
		TEST_COMPARE(view.zoom(), fitZoom);
		TEST_ASSERT(distance(view.origin(), fitOrigin) < 1e-9);

		// The cursor grid position follows the mouse.
		QPoint reported(-1000, -1000);
		QObject::connect(&view, &SheetView::cursorGridPositionChanged, [&reported](const QPoint& grid) { reported = grid; });
		const std::optional<QPointF> k1 = view.viewportPosition(QStringLiteral("K1"));
		TEST_ASSERT(k1.has_value());
		TEST_ASSERT(UnitTest::Gui::hover(&view, k1->toPoint()));
		const QPointF grid = view.toGrid(k1->toPoint());
		TEST_COMPARE(reported, QPoint(int(std::lround(grid.x())), int(std::lround(grid.y()))));

		// The default tool's hint is translated text, not empty.
		TEST_ASSERT(!view.tool().statusHint().isEmpty());
	}

	// I-039: kPrebuildIdleMs after a wheel zoom the view prepares the next notch in and out (two images at most); the
	// next wheel notch at the same point takes the prepared image, and the view looks exactly as when it draws its own.
	// A mouse press (any input) before the idle time stops it; a mouse move restarts it about the new point.
	TEST_FUNCTION(prebuildsNextWheelZoom)
	{
		TEST_START;
		using namespace SheetViewTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		TEST_ASSERT(openLatch(session));
		SheetView view(4);
		view.resize(800, 600);
		view.setSession(&session);
		view.setFocusPolicy(Qt::NoFocus);	// no keyboard cursor: the grabs below depend on nothing but the zoom
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		view.setZoom(1, QPointF());
		QApplication::processEvents();
		const QPointF anchor(313, 247);

		// Input before the idle time: nothing prepared.
		wheelAt(view, anchor, 1);
		mouse(view, QEvent::MouseButtonPress, QPointF(5, 5), Qt::MiddleButton, Qt::MiddleButton);	// no menu: middle (pan)
		mouse(view, QEvent::MouseButtonRelease, QPointF(5, 5), Qt::MiddleButton, Qt::NoButton);
		UnitTest::Gui::waitFor([]() { return false; }, 3 * SheetView::kPrebuildIdleMs);
		TEST_COMPARE(view.preparedImages(), 0);
		TEST_ASSERT(!view.prebuilding());

		// Idle after a wheel zoom: both neighbours prepared, in slices.
		wheelAt(view, anchor, 1);
		TEST_ASSERT(UnitTest::Gui::waitFor([&view]() { return view.preparedImages() == 2 && !view.prebuilding(); }, 5000));
		const int adopted = view.adoptedImages();
		wheelAt(view, anchor, 1);
		const QImage taken = view.grab().toImage();
		TEST_COMPARE(view.adoptedImages(), adopted + 1);
		TEST_ASSERT(view.preparedImages() == 0);	// the other one is of no use at the new zoom
		view.hide();	// drops the image: the next paint draws its own
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		const QImage drawn = view.grab().toImage();
		TEST_ASSERT(taken == drawn);
		TEST_COMPARE(view.adoptedImages(), adopted + 1);

		// Out again, through prebuildNow (the same steps at once), and once more with the mouse moved after the wheel.
		wheelAt(view, anchor, -1);
		view.prebuildNow();
		TEST_COMPARE(view.preparedImages(), 2);
		wheelAt(view, anchor, -1);
		const QImage takenOut = view.grab().toImage();
		TEST_COMPARE(view.adoptedImages(), adopted + 2);
		view.hide();
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		TEST_ASSERT(view.grab().toImage() == takenOut);
		const QPointF moved(401, 199);
		wheelAt(view, anchor, 1);
		mouse(view, QEvent::MouseMove, moved, Qt::NoButton, Qt::NoButton);
		TEST_ASSERT(UnitTest::Gui::waitFor([&view]() { return view.preparedImages() == 2 && !view.prebuilding(); }, 5000));
		wheelAt(view, moved, 1);
		view.grab();
		TEST_COMPARE(view.adoptedImages(), adopted + 3);
	}
};

TEST_INSTANTIATE(TST_sheetView);
