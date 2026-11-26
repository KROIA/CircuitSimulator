// @file TST_dragTurns.h
// @brief Turning while dragging (I-050): R and Shift+M pressed during a drag of the selection turn the drag preview at
// once, about the pivot the drop uses, at the current drag position; the drop commits move and turn as one undo step;
// Esc cancels both. One part and several (with the wire between), and the place tool's ghost turning with the button
// held. Every mouse move after a turn shows the selection only at the drag position, with and without a frame (I-052).
// MainWindow with the latch example, unthreaded; real drags (press, moves) and keys routed as Qt does.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include "tests/TST_selectTool.h"
#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <cmath>
#include <map>

namespace DragTurnsTestHelpers
{
	using namespace CircuitSimulator;

	// The key as Qt routes it to the focused view (the window's edit.rotate and edit.mirror shortcuts unless the view
	// claims the key).
	inline void press(MainWindow& window, const QKeySequence& key)
	{
		KeyRoutingTestHelpers::pressKey(window, window.sheetView(), key);
	}

	inline const Instance* instanceOf(const Definition* block, Id id)
	{
		return block ? block->instance(id) : nullptr;
	}

	// The centre of an instance's box on the sheet.
	inline QPointF centreOf(MainWindow& window, const Definition& block, Id id)
	{
		const Instance* instance = block.instance(id);
		return instance ? instanceBounds(window.session().context().project, *instance).center() : QPointF(-1000, -1000);
	}
}

class TST_dragTurns : public UnitTest::Test
{
	TEST_CLASS(TST_dragTurns)
public:
	TST_dragTurns()
		: Test("TST_dragTurns")
	{
		ADD_TEST(TST_dragTurns::rotateWhileDragging);
		ADD_TEST(TST_dragTurns::escCancelsTurnAndMove);
		ADD_TEST(TST_dragTurns::severalPartsAndMirror);
		ADD_TEST(TST_dragTurns::placeToolTurnsWithButtonHeld);
		ADD_TEST(TST_dragTurns::previewFollowsEveryMove);
	}

private:
	// K1 dragged by (3, 2), R mid-drag: the preview shows K1 turned at once at the drag position (about its origin, the
	// pivot of edit.rotate, where the moved part has it), moving on keeps the turn; the release commits exactly the
	// preview as one undo step, which undo reverts whole.
	TEST_FUNCTION(rotateWhileDragging)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace DragTurnsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		TEST_ASSERT(k1 != 0);
		const std::vector<Sheet> original = root(window)->sheets();
		const Instance before = *root(window)->instance(k1);
		const QPointF centreBefore = centreOf(window, *root(window), k1);
		const QPointF from = positionOf(window, QStringLiteral("K1"));
		const QPoint offset(3, 2);
		const QPointF to = from + QPointF(offset) * view.pixelsPerGrid();

		bool turnedAtOnce = false;
		bool keptWhileMoving = false;
		bool fourTurnsBack = false;
		bool documentUntouched = false;
		std::vector<Sheet> previewSheets;
		QString why;
		dragWith(view, from, to, Qt::NoModifier, [&]() {
			SelectTool* tool = selectTool(window);
			if (!tool || !tool->dragging() || tool->dragOffset() != offset)
			{
				why = QStringLiteral("not dragging");
				return;
			}
			press(window, QKeySequence(Qt::Key_R));
			const Definition* preview = tool->previewBlock();
			const Instance* turned = instanceOf(preview, k1);
			if (!turned)
			{
				why = QStringLiteral("no preview");
				return;
			}
			// About the pivot edit.rotate uses (the first selected part's origin), at the drag position: the origin is
			// where the moved, unturned part has it; the box turned about it.
			const Instance turnedCopy = *turned;	// the preview is drawn again on every change
			const QPointF centre = centreOf(window, *preview, k1);
			const QPointF arm = centreBefore - QPointF(before.position);
			const QPointF expected = QPointF(before.position + offset) + QPointF(-arm.y(), arm.x());	// a quarter turn clockwise (y down)
			turnedAtOnce = tool->dragTurns() == 1 && turnedCopy.rotation == (before.rotation + 90) % 360 && turnedCopy.mirrored == before.mirrored
						   && turnedCopy.position == before.position + offset && std::abs(centre.x() - expected.x()) <= 1
						   && std::abs(centre.y() - expected.y()) <= 1 && tool->dragOffset() == offset;	// texts in the box stay upright
			why = QStringLiteral("rotation %1, position (%6, %7), centre (%2, %3), expected (%4, %5)")
					  .arg(turnedCopy.rotation)
					  .arg(centre.x())
					  .arg(centre.y())
					  .arg(expected.x())
					  .arg(expected.y())
					  .arg(turnedCopy.position.x())
					  .arg(turnedCopy.position.y());
			// One grid further and back: the preview stays turned.
			mouse(view, QEvent::MouseMove, to + QPointF(1, 0) * view.pixelsPerGrid(), Qt::NoButton, Qt::LeftButton);
			const Instance* further = instanceOf(tool->previewBlock(), k1);
			keptWhileMoving = further && further->rotation == turnedCopy.rotation && further->position == turnedCopy.position + QPoint(1, 0);
			mouse(view, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
			// Four turns are none; then one more for the drop.
			for (int k = 0; k < 3; ++k)
				press(window, QKeySequence(Qt::Key_R));
			const Instance* round = instanceOf(tool->previewBlock(), k1);
			fourTurnsBack = tool->dragTurns() == 0 && round && round->rotation == before.rotation && round->position == before.position + offset;
			press(window, QKeySequence(Qt::Key_R));
			previewSheets = tool->previewBlock() ? tool->previewBlock()->sheets() : std::vector<Sheet>();
			documentUntouched = root(window)->sheets() == original && window.session().undoStack().count() == 0;
		});
		TEST_ASSERT_M(turnedAtOnce, why.toStdString());
		TEST_ASSERT(keptWhileMoving);
		TEST_ASSERT(fourTurnsBack);
		TEST_ASSERT(documentUntouched);
		TEST_ASSERT(selectTool(window) && selectTool(window)->dragTurns() == 0 && !selectTool(window)->dragging());

		// The drop: the previewed sheet, one undo step.
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_COMPARE(window.session().undoStack().text(0), QString("edit.move"));
		TEST_ASSERT(root(window)->sheets() == previewSheets);
		TEST_COMPARE(root(window)->instance(k1)->rotation, (before.rotation + 90) % 360);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });

		// One undo reverts move and turn.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("edit.undo"))));
		TEST_ASSERT(root(window)->sheets() == original);
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("edit.undo"))->isEnabled());	// nothing more to undo

		// R while the button is down but before the mouse moved also starts the drag turned in place.
		mouse(view, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
		press(window, QKeySequence(Qt::Key_R));
		const Instance* inPlace = instanceOf(selectTool(window)->previewBlock(), k1);
		TEST_ASSERT(selectTool(window)->dragging() && inPlace && inPlace->rotation == (before.rotation + 90) % 360);
		mouse(view, QEvent::MouseButtonRelease, from, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_COMPARE(root(window)->instance(k1)->rotation, (before.rotation + 90) % 360);

		// Without a drag, R still rotates the selection through the window's edit.rotate.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("edit.undo"))));
		press(window, QKeySequence(Qt::Key_R));
		TEST_COMPARE(root(window)->instance(k1)->rotation, (before.rotation + 90) % 360);
		TEST_COMPARE(window.session().undoStack().count(), 1);
	}

	// Esc during a turned drag cancels move and turn: the release changes nothing.
	TEST_FUNCTION(escCancelsTurnAndMove)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace DragTurnsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		const std::vector<Sheet> original = root(window)->sheets();
		const QPointF from = positionOf(window, QStringLiteral("K1"));
		bool turned = false;
		bool cancelled = false;
		dragWith(view, from, from + QPointF(4, 1) * view.pixelsPerGrid(), Qt::NoModifier, [&]() {
			press(window, QKeySequence(Qt::Key_R));
			press(window, QKeySequence(Qt::SHIFT | Qt::Key_M));
			turned = selectTool(window)->dragTurns() != 0 || selectTool(window)->dragMirrored();
			UnitTest::Gui::keyClick(&view, Qt::Key_Escape);
			cancelled = selectTool(window)->previewBlock() == nullptr && !selectTool(window)->dragging() && selectTool(window)->dragTurns() == 0
						&& !selectTool(window)->dragMirrored();
		});
		TEST_ASSERT(turned);
		TEST_ASSERT(cancelled);
		TEST_ASSERT(root(window)->sheets() == original);
		TEST_COMPARE(window.session().undoStack().count(), 0);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
	}

	// S1 and S2 (and the wire between them) dragged together, R and Shift+M mid-drag: both turn about the pivot of
	// edit.rotate (the first part's origin); the drop is the preview, one undo step reverts it.
	TEST_FUNCTION(severalPartsAndMirror)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace DragTurnsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id s1 = elementOf(window, QStringLiteral("S1"));
		const Id s2 = elementOf(window, QStringLiteral("S2"));
		TEST_ASSERT(s1 != 0 && s2 != 0);
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, QStringLiteral("S1")).toPoint()));
		const QPointF s2Position = positionOf(window, QStringLiteral("S2"));
		mouse(view, QEvent::MouseButtonPress, s2Position, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
		mouse(view, QEvent::MouseButtonRelease, s2Position, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
		TEST_ASSERT(window.session().context().selection == (std::vector<Id>{ s1, s2 }));
		const std::vector<Sheet> original = root(window)->sheets();
		const Instance s1Before = *root(window)->instance(s1);
		const Instance s2Before = *root(window)->instance(s2);
		const QPoint offset(5, 1);

		bool turned = false;
		bool mirrored = false;
		std::vector<Sheet> previewSheets;
		QString why;
		dragWith(view, s2Position, s2Position + QPointF(offset) * view.pixelsPerGrid(), Qt::NoModifier, [&]() {
			SelectTool* tool = selectTool(window);
			if (!tool || !tool->dragging())
				return;
			press(window, QKeySequence(Qt::Key_R));
			const Definition* preview = tool->previewBlock();
			const Instance* a = instanceOf(preview, s1);
			const Instance* b = instanceOf(preview, s2);
			if (!a || !b)
				return;
			// Turned a quarter about the common pivot edit.rotate uses (the origin of the first selected part, by id) at
			// the drag position: that origin is where the moved part has it, the other part's origin turned about it.
			const Instance& pivotBefore = s1 < s2 ? s1Before : s2Before;
			const Instance& otherBefore = s1 < s2 ? s2Before : s1Before;
			const Instance* pivotNow = s1 < s2 ? a : b;
			const Instance* otherNow = s1 < s2 ? b : a;
			const QPoint arm = otherBefore.position - pivotBefore.position;
			const QPoint expected = pivotBefore.position + offset + QPoint(-arm.y(), arm.x());
			turned = a->rotation == (s1Before.rotation + 90) % 360 && b->rotation == (s2Before.rotation + 90) % 360
					 && pivotNow->position == pivotBefore.position + offset && otherNow->position == expected;
			why = QStringLiteral("pivot (%1, %2), other (%3, %4), expected (%5, %6)")
					  .arg(pivotNow->position.x())
					  .arg(pivotNow->position.y())
					  .arg(otherNow->position.x())
					  .arg(otherNow->position.y())
					  .arg(expected.x())
					  .arg(expected.y());
			press(window, QKeySequence(Qt::SHIFT | Qt::Key_M));
			const Instance* ma = instanceOf(tool->previewBlock(), s1);
			mirrored = tool->dragMirrored() && ma && ma->mirrored != s1Before.mirrored;
			previewSheets = tool->previewBlock()->sheets();
		});
		TEST_ASSERT_M(turned, why.toStdString());
		TEST_ASSERT(mirrored);
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_ASSERT(root(window)->sheets() == previewSheets);
		TEST_ASSERT(window.session().context().selection == (std::vector<Id>{ s1, s2 }));
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("edit.undo"))));
		TEST_ASSERT(root(window)->sheets() == original);
	}

	// The place tool places on the press; R with the button still held turns the ghost for the next part at once.
	TEST_FUNCTION(placeToolTurnsWithButtonHeld)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace DragTurnsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const QString lamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");
		TEST_ASSERT(window.actionHub().run(QStringLiteral("insert.part"), { { "definition", lamp } }).ok);
		PlaceTool* place = dynamic_cast<PlaceTool*>(&view.tool());
		TEST_ASSERT(place != nullptr);
		if (!place)
			return;
		const QPointF at = view.toViewport(QPointF(40, 30));
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		press(window, QKeySequence(Qt::Key_R));
		TEST_COMPARE(place->rotation(), 90);
		TEST_ASSERT(place->ghostVisible());
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
		TEST_COMPARE(window.session().undoStack().count(), 1);	// the part placed on the press, unturned
		const QPointF next = view.toViewport(QPointF(50, 30));
		mouse(view, QEvent::MouseMove, next, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, next, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, next, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
		TEST_COMPARE(window.session().undoStack().count(), 2);
		const Definition* block = root(window);
		int turnedLamps = 0;
		for (const Instance& instance : block->sheets().front().instances())
			if (instance.definition == QUuid::fromString(lamp) && instance.position == QPoint(50, 30))
				turnedLamps += instance.rotation == 90 ? 1 : 0;
		TEST_COMPARE(turnedLamps, 1);
		UnitTest::Gui::keyClick(&view, Qt::Key_Escape);
	}

	// I-052: after R or Shift+M mid-drag every later mouse move shows the dragged selection only at the drag position.
	// A move within a grid step keeps the offset; the preview then must not fall back to the elements turned at the
	// start (the keyboard cursor repaints the view there, so each move showed a frame with them at the start). After
	// each move the preview holds the selection as at the turn, shifted by the offset since, and the frame painted then
	// equals, at the original places, the first frame painted at that offset (no copy turns up there); the original
	// places never show the parts as before the drag. One part with R, one with Shift+M, two parts with R, and an
	// unturned drag (regression); each on an A3 sheet (the clamping by the frame turned the scratch copy in place on
	// every move) and without a frame.
	TEST_FUNCTION(previewFollowsEveryMove)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace DragTurnsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		struct Case
		{
			QString name;
			QStringList tags;	// the last one is pressed for the drag
			std::vector<QKeySequence> keys;
		};
		const std::vector<Case> cases{ { QStringLiteral("R"), { QStringLiteral("K1") }, { QKeySequence(Qt::Key_R) } },
									   { QStringLiteral("Shift+M"), { QStringLiteral("K1") }, { QKeySequence(Qt::SHIFT | Qt::Key_M) } },
									   { QStringLiteral("two parts"), { QStringLiteral("S1"), QStringLiteral("S2") }, { QKeySequence(Qt::Key_R) } },
									   { QStringLiteral("unturned"), { QStringLiteral("K1") }, {} } };
		for (const bool framed : { true, false })
		for (Case test : cases)
		{
			// With a frame the turned drag clamps to the drawing area as turned (T-136).
			test.name += framed ? QStringLiteral(" (A3)") : QStringLiteral(" (no frame)");
			MainWindow window;
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			TEST_ASSERT(openLatch(window));
			if (framed)
			{
				ActionHub& hub = window.actionHub();
				TEST_ASSERT(hub.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(window.session().context().sheet) }, { "format", "A3-landscape" } }).ok);
				TEST_ASSERT(hub.run(QStringLiteral("view.fitPage")).ok);
				QApplication::processEvents();
			}
			SheetView& view = window.sheetView();
			std::vector<Id> ids;
			for (const QString& tag : test.tags)
			{
				ids.push_back(elementOf(window, tag));
				TEST_ASSERT(ids.back() != 0);
			}
			if (ids.size() > 1)
			{
				TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, test.tags.front()).toPoint()));
				for (int k = 1; k < test.tags.size(); ++k)
				{
					const QPointF at = positionOf(window, test.tags[k]);
					mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
					mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
				}
				QApplication::processEvents();
			}
			const Project& project = window.session().context().project;
			// The parts' boxes before the drag, in the viewport, and how the view shows them there.
			std::vector<QRect> places;
			std::vector<QImage> before;
			for (Id id : ids)
			{
				const QRectF box = instanceBounds(project, *root(window)->instance(id));
				places.push_back(QRectF(view.toViewport(box.topLeft()), view.toViewport(box.bottomRight())).toAlignedRect().adjusted(-2, -2, 2, 2));
				before.push_back(view.grab(places.back()).toImage());
			}
			const QPointF from = positionOf(window, test.tags.back());
			const double grid = view.pixelsPerGrid();
			const int steps0 = window.session().undoStack().count();
			QPointF at = from;
			mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
			for (int step = 1; step <= 4; ++step)
			{
				at = from + QPointF(8, 4) * grid * step / 4;
				mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::LeftButton);
			}
			for (const QKeySequence& key : test.keys)
				press(window, key);
			SelectTool* tool = selectTool(window);
			TEST_ASSERT_M(tool && tool->dragging() && tool->previewBlock(), test.name.toStdString());
			if (!tool || !tool->previewBlock())
			{
				mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
				continue;
			}
			std::map<Id, Instance> turned;
			for (Id id : ids)
				turned.emplace(id, *tool->previewBlock()->instance(id));
			const QPoint turnOffset = tool->dragOffset();
			std::map<std::pair<int, int>, std::vector<QImage>> frames;	// the first frame at each offset, at the places

			const std::vector<QPointF> steps{ { 0.3, 0 }, { 0.3, 0.2 }, { 1, 0 }, { 0.3, 0 }, { 0, 1 }, { 0.2, -0.3 }, { -1, 0 }, { 0.25, 0.25 }, { 0.4, 0.4 } };
			QString why;
			for (const QPointF& step : steps)
			{
				at += step * grid;
				mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::LeftButton);
				const QPoint offset = tool->dragOffset();
				const QPoint shift = offset - turnOffset;
				for (Id id : ids)
				{
					const Instance* shown = instanceOf(tool->previewBlock(), id);
					const Instance& expected = turned.at(id);
					if (!shown || shown->position != expected.position + shift || shown->rotation != expected.rotation || shown->mirrored != expected.mirrored)
						why = QStringLiteral("%1: preview of %2 at (%3, %4) rotation %5, expected (%6, %7) rotation %8 (offset %9, %10)")
								  .arg(test.name)
								  .arg(id)
								  .arg(shown ? shown->position.x() : -1000)
								  .arg(shown ? shown->position.y() : -1000)
								  .arg(shown ? shown->rotation : -1)
								  .arg((expected.position + shift).x())
								  .arg((expected.position + shift).y())
								  .arg(expected.rotation)
								  .arg(offset.x())
								  .arg(offset.y());
				}
				std::vector<QImage> frame;
				for (const QRect& place : places)
					frame.push_back(view.grab(place).toImage());
				const auto known = frames.find({ offset.x(), offset.y() });
				if (known == frames.end())
					frames.emplace(std::make_pair(offset.x(), offset.y()), frame);
				else if (known->second != frame)
					why = QStringLiteral("%1: the frame at offset (%2, %3) shows something else at the original places").arg(test.name).arg(offset.x()).arg(offset.y());
				for (std::size_t k = 0; k < frame.size(); ++k)
					if (frame[k] == before[k])
						why = QStringLiteral("%1: the original place of %2 still shows it").arg(test.name).arg(ids[k]);
				if (!why.isEmpty())
					break;
			}
			TEST_ASSERT_M(why.isEmpty(), why.toStdString());
			TEST_ASSERT_M(frames.size() >= 3, test.name.toStdString());	// the moves crossed grid steps

			// The drop is the preview, one undo step.
			const std::vector<Sheet> previewSheets = tool->previewBlock()->sheets();
			mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
			QApplication::processEvents();
			TEST_COMPARE(window.session().undoStack().count(), steps0 + 1);
			TEST_ASSERT(root(window)->sheets() == previewSheets);
		}
	}
};

TEST_INSTANTIATE(TST_dragTurns);
