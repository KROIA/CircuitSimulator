// @file TST_bringIntoView.h
// @brief A Check Circuit message brings its element into view (T-135, SheetView::bringIntoView): an element off-screen
// or only partly visible ends up fully inside the view with its margin (zoom kept when it fits, else zoomed out just
// enough, never in); a fully visible one leaves zoom and origin unchanged; one on another sheet opens that sheet
// (a new tab, or the tab that shows it scrolled away) and is inside the view. Unbound NO contacts give the ERC rows
// (erc.requiredActionWithoutSource). New project, unthreaded; synthetic input in a ForeignInputGuard, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "TST_messagesPanel.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QTableWidget>
#include <algorithm>
#include <cmath>
#include <string>

namespace BringIntoViewTestHelpers
{
	using namespace CircuitSimulator;

	constexpr double kTolerance = 1e-6;	// grid units

	// The grid area `view` shows.
	inline QRectF visibleArea(const SheetView& view)
	{
		return QRectF(view.origin(), QSizeF(view.width(), view.height()) / view.pixelsPerGrid());
	}

	inline bool inside(const SheetView& view, const QRectF& area)
	{
		return visibleArea(view).adjusted(-kTolerance, -kTolerance, kTolerance, kTolerance).contains(area);
	}

	inline QRectF framed(const QRectF& area)
	{
		return area.adjusted(-SheetView::kFrameMargin, -SheetView::kFrameMargin, SheetView::kFrameMargin, SheetView::kFrameMargin);
	}

	inline std::string describe(const SheetView& view, const QRectF& area)
	{
		const QRectF shown = visibleArea(view);
		return "zoom " + std::to_string(view.zoom()) + ", view " + std::to_string(shown.left()) + "," + std::to_string(shown.top()) + " " +
			   std::to_string(shown.width()) + "x" + std::to_string(shown.height()) + ", area " + std::to_string(area.left()) + "," +
			   std::to_string(area.top()) + " " + std::to_string(area.width()) + "x" + std::to_string(area.height());
	}

	// Places an unbound NO contact at (x, y) on `sheet`; 0 when refused.
	inline Id placeContact(ProjectSession& session, int x, int y, Id sheet)
	{
		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", "Aux contact NO" }, { "x", x }, { "y", y }, { "sheet", qulonglong(sheet) } });
		return placed.ok ? Id(placed.data.toULongLong()) : 0;
	}

	// A new project with two sheets: `nearby` and `distant` on sheet 1, `other` on sheet 2; Check Circuit has run.
	struct Fixture
	{
		Id sheet1 = 0;
		Id sheet2 = 0;
		Id nearby = 0;
		Id distant = 0;
		Id other = 0;
	};

	inline bool setUp(MainWindow& window, Fixture& f)
	{
		ProjectSession& session = window.session();
		session.setThreaded(false);
		if (!session.run(QStringLiteral("file.new")).ok)
			return false;
		f.sheet1 = session.context().sheet;
		const CommandResult added = session.run(QStringLiteral("sheet.add"));
		f.sheet2 = added.ok ? Id(added.data.toULongLong()) : 0;
		for (const Id sheet : { f.sheet1, f.sheet2 })	// no frame: far contacts and free panning (T-136)
			if (!session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(sheet) }, { "format", "none" } }).ok)
				return false;
		f.nearby = placeContact(session, 20, 20, f.sheet1);
		f.distant = placeContact(session, 400, 300, f.sheet1);
		f.other = placeContact(session, 200, 150, f.sheet2);
		if (window.sheetView().sheet() != f.sheet1)
			window.showLocation(session.context().project.root, f.sheet1);
		return f.sheet2 && f.nearby && f.distant && f.other && window.sheetView().sheet() == f.sheet1
			&& UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("erc.run")));
	}

	// Double-clicks the ERC row of the unbound contact `element` (as the user activates a message).
	inline bool jumpTo(Id element)
	{
		const int row = MessagesPanelTestHelpers::rowOf(QStringLiteral("erc.requiredActionWithoutSource"), element);
		if (row < 0)
			return false;
		const bool clicked = UnitTest::Gui::doubleClickCell(MessagesPanelTestHelpers::table(), row, 1);
		QApplication::processEvents();
		return clicked;
	}

	// Zoom `zoom` with the grid point `topLeft` at the view's top-left corner.
	inline void showAt(SheetView& view, double zoom, const QPointF& topLeft)
	{
		view.setZoom(zoom, QPointF());
		view.setOrigin(topLeft);
		QApplication::processEvents();
	}
}

class TST_bringIntoView : public UnitTest::Test
{
	TEST_CLASS(TST_bringIntoView)
public:
	TST_bringIntoView()
		: Test("TST_bringIntoView")
	{
		ADD_TEST(TST_bringIntoView::offScreenComesIntoView);
		ADD_TEST(TST_bringIntoView::visibleStaysPut);
		ADD_TEST(TST_bringIntoView::partlyVisibleComesIntoView);
		ADD_TEST(TST_bringIntoView::otherSheetOpens);
	}

private:
	// Off-screen: at 100 % the contact and its margin fit, so only the view pans (zoom kept); at 300 % zoomed out
	// exactly as far as the margin needs (or kept when it fits), never in.
	TEST_FUNCTION(offScreenComesIntoView)
	{
		TEST_START;
		using namespace BringIntoViewTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		Fixture f;
		TEST_ASSERT(setUp(window, f));
		SheetView& view = window.sheetView();
		const QRectF area = view.elementArea({ f.distant });
		TEST_ASSERT(!area.isNull());

		showAt(view, 1, QPointF(-5, -5));
		TEST_ASSERT(!visibleArea(view).intersects(area));
		TEST_ASSERT(jumpTo(f.distant));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ f.distant });
		TEST_COMPARE(view.attention(), f.distant);
		TEST_ASSERT_M(std::abs(view.zoom() - 1) < 1e-9, describe(view, area));
		TEST_ASSERT_M(inside(view, framed(area)), describe(view, area));

		// Zoomed in far: zoom out only as far as the area with its margin needs.
		showAt(view, SheetView::kMaxZoom, QPointF(-5, -5));
		TEST_ASSERT(jumpTo(f.distant));
		const QRectF margin = framed(area);
		const double fits = std::min(view.width() / margin.width(), view.height() / margin.height()) / SheetView::kPixelsPerGrid;
		const double expected = std::min(SheetView::kMaxZoom, fits);
		TEST_ASSERT_M(std::abs(view.zoom() - expected) < 1e-9, describe(view, area) + ", expected zoom " + std::to_string(expected));
		TEST_ASSERT_M(view.zoom() <= SheetView::kMaxZoom, describe(view, area));
		TEST_ASSERT_M(inside(view, margin), describe(view, area));
	}

	// Fully visible: neither zoom nor origin moves.
	TEST_FUNCTION(visibleStaysPut)
	{
		TEST_START;
		using namespace BringIntoViewTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		Fixture f;
		TEST_ASSERT(setUp(window, f));
		SheetView& view = window.sheetView();
		const QRectF area = view.elementArea({ f.nearby });
		TEST_ASSERT(!area.isNull());

		// The contact near the top-left corner, not centred.
		showAt(view, 1.3, area.topLeft() - QPointF(1, 1));
		TEST_ASSERT_M(inside(view, area), describe(view, area));
		const double zoom = view.zoom();
		const QPointF origin = view.origin();
		TEST_ASSERT(jumpTo(f.nearby));
		TEST_COMPARE(view.attention(), f.nearby);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ f.nearby });
		TEST_ASSERT_M(view.zoom() == zoom && view.origin() == origin, describe(view, area));
	}

	// Partly visible (across the left edge): the view moves so the whole contact and its margin are inside.
	TEST_FUNCTION(partlyVisibleComesIntoView)
	{
		TEST_START;
		using namespace BringIntoViewTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		Fixture f;
		TEST_ASSERT(setUp(window, f));
		SheetView& view = window.sheetView();
		const QRectF area = view.elementArea({ f.nearby });
		TEST_ASSERT(!area.isNull());

		showAt(view, 1, QPointF(area.center().x(), area.top() - 2));
		TEST_ASSERT_M(visibleArea(view).intersects(area) && !inside(view, area), describe(view, area));
		TEST_ASSERT(jumpTo(f.nearby));
		TEST_COMPARE(view.attention(), f.nearby);
		TEST_ASSERT_M(std::abs(view.zoom() - 1) < 1e-9, describe(view, area));
		TEST_ASSERT_M(inside(view, framed(area)), describe(view, area));
	}

	// On sheet 2: the jump opens it in a new tab with the contact inside; that tab, scrolled away and behind sheet 1's
	// tab, is brought forward and framed again (its own viewport, not the place's old one, is what the jump moves).
	TEST_FUNCTION(otherSheetOpens)
	{
		TEST_START;
		using namespace BringIntoViewTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		Fixture f;
		TEST_ASSERT(setUp(window, f));
		SheetView* first = &window.sheetView();
		const QUuid root = window.session().context().project.root;

		TEST_ASSERT(jumpTo(f.other));
		SheetView* second = &window.sheetView();
		TEST_COMPARE(second->sheet(), f.sheet2);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ f.other });
		TEST_COMPARE(second->attention(), f.other);
		QRectF area = second->elementArea({ f.other });
		TEST_ASSERT(!area.isNull());
		TEST_ASSERT_M(inside(*second, area), describe(*second, area));

		TEST_ASSERT(second != first);

		// Scrolled away, then sheet 1's tab is current.
		showAt(*second, 2, QPointF(-50, -50));
		TEST_ASSERT(!visibleArea(*second).intersects(area));
		TEST_ASSERT(window.showLocation(root, f.sheet1) == first);
		TEST_ASSERT(&window.sheetView() == first);
		TEST_COMPARE(window.sheetView().sheet(), f.sheet1);
		TEST_ASSERT(jumpTo(f.other));
		SheetView& shown = window.sheetView();
		TEST_ASSERT(&shown == second);
		TEST_COMPARE(shown.sheet(), f.sheet2);
		TEST_COMPARE(shown.attention(), f.other);
		area = shown.elementArea({ f.other });
		TEST_ASSERT_M(shown.zoom() <= 2 + 1e-9, describe(shown, area));
		TEST_ASSERT_M(inside(shown, framed(area)), describe(shown, area));
	}
};

TEST_INSTANTIATE(TST_bringIntoView);
