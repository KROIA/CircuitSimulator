// @file TST_m3Feedback.h
// @brief GUI M3 acceptance (T-090) of the T-093 user feedback, on block sheets of the nested example: dragging the
// lamp inside "Delayed light" previews the result before the release (one undo step, the view unchanged by it); the
// wire tool finishes a wire on a pin or on a wire inside "Timer stage" and goes on through clicks in free space;
// dragging a wire corner there moves it in one edit.moveWireVertex step with both ends kept; the Switch NC's blade,
// clicked while simulating, swings away from its seat (to the right on screen). Unthreaded, synthetic input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/TST_m3Helpers.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QImage>
#include <algorithm>

namespace M3FeedbackTestHelpers
{
	using namespace CircuitSimulator;

	const QString kSwitchNc = QStringLiteral("88e1b01f-f84b-5280-be7b-db0183fbe504");
	const QString kLamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");

	// The nested example opened, the view pushed into A1 (and A1/A3 with `stage`), zoom 1 from (-2, -2).
	inline bool openInside(MainWindow& window, M3TestHelpers::Nested& ids, bool stage)
	{
		using NestedSliceUiTestHelpers::doubleClickOn;
		if (!M3TestHelpers::openNested(window, ids))
			return false;
		SheetView& view = window.sheetView();
		view.fit();
		if (!doubleClickOn(view, QStringLiteral("A1")))
			return false;
		view.fit();
		if (stage && !doubleClickOn(view, QStringLiteral("A3")))
			return false;
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -2));
		QApplication::processEvents();
		return stage ? NavigationTestHelpers::at(view, ids.stage, { ids.a1, ids.a3 }) : NavigationTestHelpers::at(view, ids.light, { ids.a1 });
	}

	inline const Definition* shown(MainWindow& window)
	{
		return M3TestHelpers::shownBlock(window);
	}

	// Runs the simulation past a symbol transition (the contact blade's 80 ms): one step lets the view see the new
	// state and start the transition on the simulation clock, the next one ends it. Each delivers its frame.
	inline bool settleBlade(ProjectSession& session)
	{
		return ParityTestHelpers::advance(session, 0.05) && ParityTestHelpers::advance(session, 0.2) && ParityTestHelpers::advance(session, 0.05);
	}

	// The instance at `position` on the shown sheet (0 = none).
	inline Id shownInstanceAt(MainWindow& window, const QPoint& position)
	{
		const Definition* block = shown(window);
		const Sheet* sheet = block ? block->sheet(window.sheetView().sheet()) : nullptr;
		if (sheet)
			for (const Instance& instance : sheet->instances())
				if (instance.position == position)
					return instance.id();
		return 0;
	}

	// Mean x (device pixels) of the pixels in `area` that differ between `a` and `b` and are farther from the background in
	// `a` (drawn there, not in `b`); -1 when there are none.
	inline double inkOnlyIn(const QImage& a, const QImage& b, const QRect& area, const QColor& background, int& found)
	{
		double sum = 0;
		found = 0;
		for (int y = area.top(); y <= area.bottom(); ++y)
			for (int x = area.left(); x <= area.right(); ++x)
				if (const QColor inA = a.pixelColor(x, y), inB = b.pixelColor(x, y); ParityTestHelpers::distance(inA, inB) > 30 && ParityTestHelpers::distance(inA, background) > ParityTestHelpers::distance(inB, background))
				{
					sum += x;
					++found;
				}
		return found ? sum / found : -1;
	}
}

class TST_m3Feedback : public UnitTest::Test
{
	TEST_CLASS(TST_m3Feedback)
public:
	TST_m3Feedback()
		: Test("TST_m3Feedback")
	{
		ADD_TEST(TST_m3Feedback::dragPreviewInBlock);
		ADD_TEST(TST_m3Feedback::wireFinishesOnPinOrWire);
		ADD_TEST(TST_m3Feedback::wireVertexDrag);
		ADD_TEST(TST_m3Feedback::ncContactSwingsAway);
	}

private:
	// Inside A1, H1 is dragged 6 grid to the right: during the drag the tool previews H1 moved with its wires
	// following, the project unchanged; the release makes that sheet in one undo step and the view looks the same.
	TEST_FUNCTION(dragPreviewInBlock)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3FeedbackTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		M3TestHelpers::Nested ids;
		TEST_ASSERT(openInside(window, ids, false));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		SelectTool* tool = dynamic_cast<SelectTool*>(&view.tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const std::optional<QPointF> at = view.viewportPosition(ids.h1);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, at->toPoint()));
		TEST_ASSERT(session.context().selection == std::vector<Id>{ ids.h1 });
		const QPoint before = shown(window)->instance(ids.h1)->position;
		const int steps = session.undoStack().count();
		const QPoint offset(6, 0);

		bool previewed = false;
		bool unchanged = false;
		std::vector<Sheet> previewSheets;
		view.setFocusPolicy(Qt::NoFocus);	// no keyboard cursor in the grabs (I-025)
		view.clearFocus();
		QImage during;
		SelectToolTestHelpers::dragWith(view, *at, *at + QPointF(offset) * view.pixelsPerGrid(), Qt::NoModifier, [&]() {
			const Definition* preview = tool->previewBlock();
			if (!preview || !preview->instance(ids.h1))
				return;
			previewed = preview->instance(ids.h1)->position == before + offset;
			unchanged = shown(window)->instance(ids.h1)->position == before && session.undoStack().count() == steps;
			previewSheets = preview->sheets();
			during = view.grab().toImage();
		});
		TEST_ASSERT_M(previewed, "the drag previews H1 moved");
		TEST_ASSERT_M(unchanged, "the project is unchanged during the drag");
		TEST_ASSERT(tool->previewBlock() == nullptr);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(shown(window)->instance(ids.h1)->position == before + offset);
		TEST_ASSERT(shown(window)->sheets() == previewSheets);
		TEST_ASSERT(!during.isNull() && view.grab().toImage() == during);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("edit.undo"))));
		TEST_ASSERT(shown(window)->instance(ids.h1)->position == before);
	}

	// Inside A1/A3 (Timer stage) with the wire tool: a wire from free space ends on a lamp's free pin, one from free
	// space ends inside the segment of a wire, each with the click there (committed, the tool stays and draws no
	// more); clicks in free space are corners and the drawing goes on.
	TEST_FUNCTION(wireFinishesOnPinOrWire)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace M3FeedbackTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openInside(window, ids, true));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		// A lamp off to the right: free pins at (30, 8) and (30, 12).
		TEST_ASSERT(ParityTestHelpers::key(window, QKeySequence(Qt::Key_L)));
		ParityTestHelpers::clickGrid(view, QPointF(30, 10));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(shownInstanceAt(window, QPoint(30, 10)) != 0);

		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("tool.wire")));
		WireTool* wire = dynamic_cast<WireTool*>(&view.tool());
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		int steps = session.undoStack().count();

		// On a pin.
		ParityTestHelpers::clickGrid(view, QPointF(27, 4));
		TEST_ASSERT(wire->start() == QPoint(27, 4));
		ParityTestHelpers::clickGrid(view, QPointF(30, 8));
		TEST_ASSERT_M(!wire->start().has_value(), "the click on the pin finishes the wire");
		TEST_COMPARE(session.undoStack().count(), ++steps);
		TEST_ASSERT(dynamic_cast<WireTool*>(&view.tool()) == wire);

		// On a wire, inside the segment (4, 4)-(18, 4), after a corner in free space.
		ParityTestHelpers::clickGrid(view, QPointF(14, 0));
		ParityTestHelpers::clickGrid(view, QPointF(6, 0));
		TEST_ASSERT_M(wire->start() == QPoint(6, 0), "a click in free space is a corner");
		ParityTestHelpers::clickGrid(view, QPointF(6, 4));
		TEST_ASSERT_M(!wire->start().has_value(), "the click on the wire finishes it");
		TEST_ASSERT(dynamic_cast<WireTool*>(&view.tool()) == wire);
		TEST_ASSERT(session.undoStack().count() > steps);

		// The drawn wires are joined to what they ended on: the lamp's pin and the rail are on their nets. The chains are
		// stored as segments (T-129), so their ends are segment ends.
		bool fromStart = false;
		bool toPin = false;
		bool toRail = false;
		for (const Wire& drawn : shown(window)->sheets().front().wires())
		{
			const auto endsAt = [&drawn](const QPoint& at) { return drawn.points.front() == at || drawn.points.back() == at; };
			fromStart = fromStart || endsAt(QPoint(27, 4));
			toPin = toPin || endsAt(QPoint(30, 8));
			toRail = toRail || endsAt(QPoint(6, 4));
		}
		TEST_ASSERT(fromStart && toPin && toRail);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
	}

	// Inside A1/A3, the corner (18, 16) of the wire from the contact to the port "out" is hovered (marked), dragged
	// to (16, 18): one edit.moveWireVertex step, the wire keeps both ends on the pins; undo puts it back. The wire is
	// two segments (T-129), 11 and 13, meeting at the corner.
	TEST_FUNCTION(wireVertexDrag)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace M3FeedbackTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openInside(window, ids, true));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		SelectTool* tool = dynamic_cast<SelectTool*>(&view.tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		constexpr Id kOutWire = 11;	// (18, 12)-(18, 16)
		constexpr Id kOutBend = 13;	// (18, 16)-(22, 16)
		const Wire* original = shown(window)->wire(kOutWire);
		TEST_ASSERT(original && original->points == (std::vector<QPoint>{ { 18, 12 }, { 18, 16 } }));
		const Wire* bend = shown(window)->wire(kOutBend);
		TEST_ASSERT(bend && bend->points == (std::vector<QPoint>{ { 18, 16 }, { 22, 16 } }));
		const int steps = session.undoStack().count();
		const QPointF corner = view.toViewport(QPointF(18, 16));

		SelectToolTestHelpers::mouse(view, QEvent::MouseMove, corner + QPointF(2, -1), Qt::NoButton, Qt::NoButton);
		const std::optional<WireVertexHit> hovered = tool->hoveredVertex();
		TEST_ASSERT(hovered && (hovered->wire == kOutWire || hovered->wire == kOutBend) && hovered->position == QPoint(18, 16));
		SelectToolTestHelpers::dragWith(view, corner, view.toViewport(QPointF(16, 18)), Qt::NoModifier);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("edit.moveWireVertex"));
		// The segments still run from (18, 12) through the moved corner (16, 18) to (22, 16); none ends at the old corner.
		std::vector<std::pair<QPoint, QPoint>> segments;
		for (const Wire& w : shown(window)->sheets().front().wires())
			segments.emplace_back(w.points.front(), w.points.back());
		std::vector<QPoint> reached{ QPoint(18, 12) };
		for (bool grown = true; grown;)
		{
			grown = false;
			for (const auto& [a, b] : segments)
			{
				const bool hasA = std::find(reached.begin(), reached.end(), a) != reached.end();
				const bool hasB = std::find(reached.begin(), reached.end(), b) != reached.end();
				if (hasA != hasB)
				{
					reached.push_back(hasA ? b : a);
					grown = true;
				}
			}
		}
		const auto isReached = [&reached](const QPoint& at) { return std::find(reached.begin(), reached.end(), at) != reached.end(); };
		TEST_ASSERT(isReached(QPoint(16, 18)) && isReached(QPoint(22, 16)));
		TEST_ASSERT(!isReached(QPoint(18, 16)));

		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.home"), QStringLiteral("edit.undo")));
		TEST_ASSERT(shown(window)->wire(kOutWire)->points == (std::vector<QPoint>{ { 18, 12 }, { 18, 16 } }));
		TEST_ASSERT(shown(window)->wire(kOutBend)->points == (std::vector<QPoint>{ { 18, 16 }, { 22, 16 } }));
	}

	// A Switch NC placed from the Insert tab; simulating, a click opens it: the pixels its blade gains lie right of the
	// ones it leaves (the blade swings away from its seat, clockwise), and a second click brings the drawing back.
	TEST_FUNCTION(ncContactSwingsAway)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace M3FeedbackTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.new")));
		SheetView& view = window.sheetView();
		view.setZoom(2, QPointF());
		view.setOrigin(QPointF(0, 0));
		TEST_ASSERT(showPanel(window, QStringLiteral("library")));	// the component browser, T-127
		TEST_ASSERT(UnitTest::Gui::click(window.componentBrowser().tile(kSwitchNc)));
		ParityTestHelpers::clickGrid(view, QPointF(10, 8));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		const Id s1 = ParityTestHelpers::instanceAt(window, QPoint(10, 8));
		TEST_ASSERT(s1 != 0);
		if (!s1)
			return;
		const QString tag = ParityTestHelpers::tagOf(window, s1);
		const QRectF box = instanceBounds(session.context().project, *shown(window)->instance(s1)).adjusted(-1, -1, 1, 1);

		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(session.context().simulating());
		const std::optional<QPointF> at = view.viewportPosition(s1);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		// Both pictures with the mouse in the same place: after one click (open) and after the second (closed).
		const QPointF aside = view.toViewport(QPointF(box.right() + 6, box.bottom() + 6));
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, at->toPoint()));
		TEST_ASSERT(settleBlade(session));
		SelectToolTestHelpers::mouse(view, QEvent::MouseMove, aside, Qt::NoButton, Qt::NoButton);
		const QImage open = ParityTestHelpers::shot(view);
		TEST_ASSERT_M(!ParityTestHelpers::flag(session, tag + QStringLiteral(".closed")), "the first click opens the NC contact");
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, at->toPoint()));
		TEST_ASSERT(settleBlade(session));
		SelectToolTestHelpers::mouse(view, QEvent::MouseMove, aside, Qt::NoButton, Qt::NoButton);
		const QImage closed = ParityTestHelpers::shot(view);
		TEST_ASSERT(ParityTestHelpers::flag(session, tag + QStringLiteral(".closed")));
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, at->toPoint()));
		TEST_ASSERT(settleBlade(session));
		SelectToolTestHelpers::mouse(view, QEvent::MouseMove, aside, Qt::NoButton, Qt::NoButton);
		const QImage openAgain = ParityTestHelpers::shot(view);
		TEST_ASSERT_M(open == openAgain, "the open drawing is stable");
		TEST_ASSERT(open != closed);

		const QRect area = ParityTestHelpers::deviceRect(view, open, box);
		const QColor background = ParityTestHelpers::themeOf(view).bg;
		int gained = 0;
		int left = 0;
		const double gainedX = inkOnlyIn(open, closed, area, background, gained);
		const double leftX = inkOnlyIn(closed, open, area, background, left);
		int anywhere = 0;
		inkOnlyIn(open, closed, open.rect(), background, anywhere);
		TEST_ASSERT_M(gained > 10 && left > 10, QStringLiteral("%1: gained %2, left %3 in (%4,%5 %6x%7), %8 in the whole view")
													.arg(tag).arg(gained).arg(left).arg(area.x()).arg(area.y()).arg(area.width()).arg(area.height()).arg(anywhere).toStdString());
		TEST_ASSERT_M(gainedX > leftX, QStringLiteral("the open blade lies right of the closed one: x %1 vs %2").arg(gainedX).arg(leftX).toStdString());
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));
	}
};

TEST_INSTANTIATE(TST_m3Feedback);
