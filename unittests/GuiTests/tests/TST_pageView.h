// @file TST_pageView.h
// @brief Tests of the page in the sheet view (T-104): view.fitPage is disabled on a `none` sheet, and on an A3 sheet it
// zooms below 20 % if needed so the whole paper is in the view, centred; the view draws the desk around the paper.
// No sleeps; synthetic input only.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <cmath>

class TST_pageView : public UnitTest::Test
{
	TEST_CLASS(TST_pageView)
public:
	TST_pageView()
		: Test("TST_pageView")
	{
		ADD_TEST(TST_pageView::fitPage);
	}

private:
	TEST_FUNCTION(fitPage)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		session.setThreaded(false);
		SheetView view(9);
		view.resize(600, 400);
		view.setSession(&session);
		addSheetViewCommands(session.registry(), [&view]() { return &view; });
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const Id sheet = session.context().sheet;

		// `none`: nothing to fit (a new sheet has the default A3 landscape, D-046).
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(sheet) }, { "format", "none" } }).ok);
		TEST_ASSERT(!session.isEnabled(QStringLiteral("view.fitPage")));
		TEST_ASSERT(!session.run(QStringLiteral("view.fitPage")).ok);

		// A3 landscape: 168 x 118.8 grid; the paper fits the 600 x 400 view at well below 20 %.
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(sheet) }, { "format", "A3-landscape" } }).ok);
		TEST_ASSERT(session.isEnabled(QStringLiteral("view.fitPage")));
		TEST_ASSERT(session.run(QStringLiteral("view.fitPage")).ok);
		const QRectF paper(0, 0, 168, 118.8);
		const QPointF topLeft = view.toViewport(paper.topLeft());
		const QPointF bottomRight = view.toViewport(paper.bottomRight());
		TEST_ASSERT(view.zoom() < SheetView::kMinZoom);
		TEST_ASSERT(topLeft.x() >= 0 && topLeft.y() >= 0 && bottomRight.x() <= view.width() && bottomRight.y() <= view.height());
		// Centred, and one side nearly fills the view.
		const QPointF centre = view.toViewport(paper.center());
		TEST_ASSERT(std::abs(centre.x() - view.width() / 2.0) < 1 && std::abs(centre.y() - view.height() / 2.0) < 1);
		TEST_ASSERT(bottomRight.x() - topLeft.x() > 0.9 * view.width() || bottomRight.y() - topLeft.y() > 0.9 * view.height());

		// The view draws the desk left of the paper (the view's theme is the app's, dark or light); no keyboard cursor
		// in the grab (I-025).
		view.setFocusPolicy(Qt::NoFocus);
		view.clearFocus();
		const QImage image = view.grab().toImage();
		const qreal ratio = image.devicePixelRatio();
		const QColor desk = image.pixelColor(int(topLeft.x() / 2 * ratio), int(view.height() * 0.6 * ratio));
		TEST_ASSERT(topLeft.x() > 4);
		TEST_ASSERT(desk == Theme::get(Theme::Kind::Dark).desk || desk == Theme::get(Theme::Kind::Light).desk);
	}
};

TEST_INSTANTIATE(TST_pageView);
