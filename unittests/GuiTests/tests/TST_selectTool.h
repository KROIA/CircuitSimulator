// @file TST_selectTool.h
// @brief The select and move tool (T-041): drag K1 and undo, rubber band, Ctrl+click, Esc, Del, the context menu and
// the selection highlight; the drag preview drawn as the result and dragging a wire corner (T-093); window and crossing
// areas by drag direction (T-170). MainWindow with the latch example, unthreaded; synthetic input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include "tests/ExampleHelpers.h"
#include <QAction>
#include <QApplication>
#include <QImage>
#include <QMenu>
#include <QMouseEvent>
#include <algorithm>
#include <functional>
#include <memory>
#include <set>

namespace SelectToolTestHelpers
{
	using namespace CircuitSimulator;

	inline void mouse(QWidget& view, QEvent::Type type, const QPointF& position, Qt::MouseButton button, Qt::MouseButtons buttons,
					  Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, modifiers);
		QApplication::sendEvent(&view, &event);
	}

	// A left-button drag in `steps` moves with `modifiers` held; with `beforeRelease` called before the release.
	inline void dragWith(QWidget& view, const QPointF& from, const QPointF& to, Qt::KeyboardModifiers modifiers,
						 const std::function<void()>& beforeRelease = {}, int steps = 8)
	{
		mouse(view, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton, modifiers);
		for (int step = 1; step <= steps; ++step)
			mouse(view, QEvent::MouseMove, from + (to - from) * step / steps, Qt::NoButton, Qt::LeftButton, modifiers);
		if (beforeRelease)
			beforeRelease();
		mouse(view, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton, modifiers);
		QApplication::processEvents();
	}

	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.openProject(QStringLiteral(":/examples/latch.csim"));
	}

	inline SelectTool* selectTool(MainWindow& window)
	{
		return dynamic_cast<SelectTool*>(&window.sheetView().tool());
	}

	// The element under the centre of the first instance of a device (K1 = the coil).
	inline Id elementOf(MainWindow& window, const QString& tag)
	{
		const std::optional<QPointF> position = window.sheetView().viewportPosition(tag);
		return position ? window.sheetView().elementAt(*position) : 0;
	}

	inline QPointF positionOf(MainWindow& window, const QString& tag)
	{
		return window.sheetView().viewportPosition(tag).value_or(QPointF(-1, -1));
	}

	inline const Definition* root(MainWindow& window)
	{
		const CommandContext& context = window.session().context();
		return context.project.definition(context.project.root);
	}

	inline QPoint instancePosition(MainWindow& window, Id id)
	{
		const Definition* block = root(window);
		const Instance* instance = block ? block->instance(id) : nullptr;
		return instance ? instance->position : QPoint(-1000, -1000);
	}

	inline std::set<Id> selectedInstances(MainWindow& window)
	{
		std::set<Id> ids;
		const Definition* block = root(window);
		for (Id id : window.session().context().selection)
			if (block && block->instance(id))
				ids.insert(id);
		return ids;
	}

	inline QStringList menuItems(QMenu& menu)
	{
		QStringList names;
		for (QAction* action : menu.actions())
			names.append(action->isSeparator() ? QStringLiteral("-") : action->objectName());
		return names;
	}

	// A viewport point on empty space of the latch sheet.
	inline QPointF emptyPoint(MainWindow& window)
	{
		return window.sheetView().toViewport(QPointF(5, 16));
	}
}

class TST_selectTool : public UnitTest::Test
{
	TEST_CLASS(TST_selectTool)
public:
	TST_selectTool()
		: Test("TST_selectTool")
	{
		ADD_TEST(TST_selectTool::isDefaultEditTool);
		ADD_TEST(TST_selectTool::dragK1ThenUndoRestores);
		ADD_TEST(TST_selectTool::rubberBandSelectsThreeParts);
		ADD_TEST(TST_selectTool::clickAndCtrlClick);
		ADD_TEST(TST_selectTool::escCancelsThenDeselects);
		ADD_TEST(TST_selectTool::deleteKeyDeletesSelection);
		ADD_TEST(TST_selectTool::contextMenuItems);
		ADD_TEST(TST_selectTool::dragPreviewShowsTheResult);
		ADD_TEST(TST_selectTool::dragWireCorner);
		ADD_TEST(TST_selectTool::noHoverMarkAfterOpening);
		ADD_TEST(TST_selectTool::uOnceAfterClickingAWire);
		ADD_TEST(TST_selectTool::rightDragSelectsWithoutMenu);
		ADD_TEST(TST_selectTool::rightClickStillOpensMenu);
		ADD_TEST(TST_selectTool::windowAndCrossingByDirection);
	}

private:
	TEST_FUNCTION(isDefaultEditTool)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(selectTool(window) != nullptr);
		TEST_ASSERT(window.actionHub().action(QStringLiteral("tool.select"))->isEnabled());
		TEST_ASSERT(!window.sheetView().tool().statusHint().isEmpty());

		// Simulation switches to the operate tool, stopping back to the select tool.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(selectTool(window) == nullptr);
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("tool.select"))->isEnabled());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(selectTool(window) != nullptr);

		// tool.select (V) activates it.
		window.sheetView().setTool(nullptr);
		TEST_ASSERT(selectTool(window) == nullptr);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.select"))));
		TEST_ASSERT(selectTool(window) != nullptr);
		TEST_COMPARE(window.actionHub().action(QStringLiteral("tool.select"))->shortcut(), QKeySequence(Qt::Key_V));
	}

	TEST_FUNCTION(dragK1ThenUndoRestores)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		TEST_ASSERT(k1 != 0);
		const QPoint before = instancePosition(window, k1);
		const QPointF from = positionOf(window, QStringLiteral("K1"));
		const QPointF to = from + QPointF(3, 2) * view.pixelsPerGrid();

		// While dragging: a preview, no edit yet.
		bool previewed = false;
		dragWith(view, from, to, Qt::NoModifier, [&]() {
			SelectTool* tool = selectTool(window);
			previewed = tool && tool->dragging() && tool->dragOffset() == QPoint(3, 2) && window.session().undoStack().count() == 0
						&& instancePosition(window, k1) == before;
		});
		TEST_ASSERT(previewed);

		// The release: one edit.move, one undo step.
		TEST_COMPARE(instancePosition(window, k1), before + QPoint(3, 2));
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_COMPARE(window.session().undoStack().text(0), QString("edit.move"));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
		TEST_ASSERT(!selectTool(window)->dragging());

		// Undo restores it; the view shows the step's sheet and K1 is still selected.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("edit.undo"))));
		TEST_COMPARE(instancePosition(window, k1), before);
		TEST_COMPARE(view.sheet(), window.session().context().sheet);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
		TEST_ASSERT(view.elementAt(from) == k1);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("edit.redo"))));
		TEST_COMPARE(instancePosition(window, k1), before + QPoint(3, 2));

		// A drag that ends where it started moves nothing.
		dragWith(view, view.toViewport(QPointF(before + QPoint(3, 2))), view.toViewport(QPointF(before + QPoint(3, 2))) + QPointF(0.2, 0.2) * view.pixelsPerGrid(),
				 Qt::NoModifier);
		TEST_COMPARE(window.session().undoStack().count(), 1);
	}

	TEST_FUNCTION(rubberBandSelectsThreeParts)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();

		// S1, S2 and K1's coil stand in one column; a frame around their boxes.
		std::set<Id> expected;
		QRectF frame;
		for (const char* tag : { "S1", "S2", "K1" })
		{
			const Id id = elementOf(window, QString::fromLatin1(tag));
			TEST_ASSERT_M(id != 0, std::string("element ") + tag);
			expected.insert(id);
			frame |= instanceBounds(window.session().context().project, *root(window)->instance(id));
		}
		frame.adjust(-0.3, -0.3, 0.3, 0.3);

		bool banding = false;
		dragWith(view, view.toViewport(frame.topLeft()), view.toViewport(frame.bottomRight()), Qt::ShiftModifier, [&]() {
			banding = selectTool(window) && selectTool(window)->banding();
		});
		TEST_ASSERT(banding);
		TEST_ASSERT(selectedInstances(window) == expected);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// Ctrl+Shift adds: a frame around G1 keeps the three.
		const Id g1 = elementOf(window, QStringLiteral("G1"));
		const QRectF g1Frame = instanceBounds(window.session().context().project, *root(window)->instance(g1)).adjusted(-0.3, -0.3, 0.3, 0.3);
		dragWith(view, view.toViewport(g1Frame.topLeft()), view.toViewport(g1Frame.bottomRight()), Qt::ShiftModifier | Qt::ControlModifier);
		expected.insert(g1);
		TEST_ASSERT(selectedInstances(window) == expected);
	}

	TEST_FUNCTION(clickAndCtrlClick)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id s1 = elementOf(window, QStringLiteral("S1"));
		const Id s2 = elementOf(window, QStringLiteral("S2"));
		const QImage unselected = view.grab().toImage();

		TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, QStringLiteral("S1")).toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ s1 });
		TEST_ASSERT(view.grab().toImage() != unselected);	// the selection is drawn
		TEST_ASSERT(window.actionHub().action(QStringLiteral("edit.rotate"))->isEnabled());

		const QPointF s2Position = positionOf(window, QStringLiteral("S2"));
		mouse(view, QEvent::MouseButtonPress, s2Position, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
		mouse(view, QEvent::MouseButtonRelease, s2Position, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
		TEST_ASSERT(window.session().context().selection == (std::vector<Id>{ s1, s2 }));

		// A plain click on a selected part keeps the selection while pressed (to drag both), then selects only it.
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, s2Position.toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ s2 });

		// Ctrl+click removes; a click on empty space clears.
		mouse(view, QEvent::MouseButtonPress, s2Position, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
		mouse(view, QEvent::MouseButtonRelease, s2Position, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
		TEST_ASSERT(window.session().context().selection.empty());
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, QStringLiteral("S1")).toPoint()));
		TEST_ASSERT(view.elementAt(emptyPoint(window)) == 0);
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, emptyPoint(window).toPoint()));
		TEST_ASSERT(window.session().context().selection.empty());

		// A drag on empty space pans and keeps the selection.
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, QStringLiteral("S1")).toPoint()));
		const QPointF origin = view.origin();
		TEST_ASSERT(UnitTest::Gui::drag(&view, emptyPoint(window).toPoint(), (emptyPoint(window) + QPointF(60, 30)).toPoint()));
		TEST_ASSERT(view.origin() != origin);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ s1 });
		TEST_COMPARE(window.session().undoStack().count(), 0);
	}

	TEST_FUNCTION(escCancelsThenDeselects)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		const QPoint before = instancePosition(window, k1);
		const QPointF from = positionOf(window, QStringLiteral("K1"));

		// Esc during a drag cancels it: the release moves nothing and the selection stays.
		dragWith(view, from, from + QPointF(4, 0) * view.pixelsPerGrid(), Qt::NoModifier, [&]() {
			UnitTest::Gui::keyClick(&view, Qt::Key_Escape);
		});
		TEST_COMPARE(instancePosition(window, k1), before);
		TEST_COMPARE(window.session().undoStack().count(), 0);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });

		// The next Esc deselects.
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(window.session().context().selection.empty());
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("edit.delete"))->isEnabled());
	}

	TEST_FUNCTION(deleteKeyDeletesSelection)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, QStringLiteral("K1")).toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });

		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Delete));
		TEST_ASSERT(root(window)->instance(k1) == nullptr);
		TEST_ASSERT(window.session().context().selection.empty());
		TEST_COMPARE(window.session().undoStack().count(), 1);

		// R rotates the selection through the same keys.
		const Id s1 = elementOf(window, QStringLiteral("S1"));
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, QStringLiteral("S1")).toPoint()));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_R));
		TEST_COMPARE(root(window)->instance(s1)->rotation, 90);
		TEST_COMPARE(window.session().undoStack().count(), 2);

		// Undo twice brings K1 back.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(root(window)->instance(k1) != nullptr);
	}

	TEST_FUNCTION(contextMenuItems)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		SelectTool* tool = selectTool(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		ActionHub& hub = window.actionHub();
		const Id k1 = elementOf(window, QStringLiteral("K1"));

		// On a part: it becomes the selection. Bind is enabled for the coil K1, Unbind only for a bound contact
		// (T-043); duplicate and copy come with the clipboard (T-055).
		std::unique_ptr<QMenu> part(tool->contextMenu(view, positionOf(window, QStringLiteral("K1"))));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
		TEST_COMPARE(menuItems(*part), (QStringList{ "tool.bind", "edit.unbind", "-", "edit.moveSelection", "edit.rotate", "edit.mirror", "edit.duplicate", "edit.copy", "-",
													 "block.fromSelection", "block.dissolve", "-", "edit.delete" }));
		TEST_ASSERT(hub.action(QStringLiteral("tool.bind"))->isEnabled());
		TEST_ASSERT(!hub.action(QStringLiteral("edit.unbind"))->isEnabled());
		for (const char* id : { "edit.moveSelection", "edit.rotate", "edit.mirror", "edit.duplicate", "edit.copy", "block.fromSelection", "edit.delete" })
			TEST_ASSERT_M(hub.action(QString::fromLatin1(id))->isEnabled(), std::string(id) + " enabled");
		TEST_ASSERT(!hub.action(QStringLiteral("block.dissolve"))->isEnabled());	// K1 is a part (T-076)
		TEST_COMPARE(part->objectName(), QString::fromLatin1(SelectTool::kMenuName));

		// On a wire: select the connection (T-129), highlight the net (T-132) and delete.
		const std::optional<QPointF> wire = view.viewportPosition(Id(21));
		TEST_ASSERT(wire.has_value());
		std::unique_ptr<QMenu> wireMenu(tool->contextMenu(view, *wire));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ 21 });
		TEST_COMPARE(menuItems(*wireMenu), (QStringList{ "edit.selectConnection", "view.highlightNet", "-", "edit.delete" }));

		// On empty space: the selection is cleared, the cursor is the grid point; paste (T-055, disabled without a
		// fragment on the clipboard), draw wire (T-042) and fit.
		std::unique_ptr<QMenu> empty(tool->contextMenu(view, emptyPoint(window)));
		TEST_ASSERT(window.session().context().selection.empty());
		TEST_COMPARE(window.session().context().cursor, QPoint(5, 16));
		TEST_COMPARE(menuItems(*empty), (QStringList{ "edit.paste", "tool.wire", "view.fit" }));
		TEST_ASSERT(hub.action(QStringLiteral("tool.wire"))->isEnabled());
		TEST_ASSERT(hub.action(QStringLiteral("view.fit"))->isEnabled());

		// A real right click pops the menu up; Rotate in it rotates K1.
		bool shown = false;
		UnitTest::Gui::onNextWindowOfClass(QStringLiteral("QMenu"), [&shown](QWidget* menu) {
			shown = menu->objectName() == QLatin1String(SelectTool::kMenuName);
			for (QAction* action : menu->actions())
				if (action->objectName() == QLatin1String("edit.rotate"))
					action->trigger();
			menu->close();
		});
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, QStringLiteral("K1")).toPoint(), Qt::RightButton));
		TEST_ASSERT(UnitTest::Gui::waitFor([&shown]() { return shown; }));
		TEST_COMPARE(root(window)->instance(k1)->rotation, 90);
	}

	// T-093: while S1 and S2 are dragged, the view draws the sheet as the release will leave it (SheetTool::previewBlock):
	// both symbols at the offset, the wire between them moved, the wires to them following; the project itself is
	// unchanged until the release, and the view then looks exactly as during the drag.
	TEST_FUNCTION(dragPreviewShowsTheResult)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;	// T-098: the real mouse and activation stay out

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id s1 = elementOf(window, QStringLiteral("S1"));
		const Id s2 = elementOf(window, QStringLiteral("S2"));
		TEST_ASSERT(s1 != 0 && s2 != 0);
		const QPointF s2Position = positionOf(window, QStringLiteral("S2"));
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, positionOf(window, QStringLiteral("S1")).toPoint()));
		mouse(view, QEvent::MouseButtonPress, s2Position, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
		mouse(view, QEvent::MouseButtonRelease, s2Position, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
		TEST_ASSERT(window.session().context().selection == (std::vector<Id>{ s1, s2 }));
		const QPoint s1Before = instancePosition(window, s1);
		const QPoint s2Before = instancePosition(window, s2);
		const std::vector<QPoint> between = root(window)->wire(25)->points;	// S1's lower pin to S2's upper pin
		const QPoint offset(3, 1);

		SelectTool* tool = selectTool(window);
		TEST_ASSERT(tool != nullptr && tool->previewBlock() == nullptr);
		// The view paints the keyboard cursor while it has the focus, which goes with the window's activation: without
		// the focus both grabs below are alike whatever happens to the activation in between (T-098).
		view.setFocusPolicy(Qt::NoFocus);
		view.clearFocus();
		bool previewed = false;
		bool unchanged = false;
		std::vector<Sheet> previewSheets;
		QImage during;
		dragWith(view, s2Position, s2Position + QPointF(offset) * view.pixelsPerGrid(), Qt::NoModifier, [&]() {
			const Definition* preview = tool->previewBlock();
			if (!preview || !tool->dragging() || tool->dragOffset() != offset)
				return;
			std::vector<QPoint> moved = between;
			for (QPoint& p : moved)
				p += offset;
			// The wire from the rail to S1's upper pin follows the pin; in segment form (T-129) its bend along the
			// rail joins the rail, so the piece that reaches the pin is looked up by its end.
			const std::vector<Wire>& wires = preview->sheets().front().wires();
			const bool upper = std::any_of(wires.begin(), wires.end(), [&offset](const Wire& w) {
				return w.points.front() == QPoint(8, 5) + offset || w.points.back() == QPoint(8, 5) + offset;
			});
			previewed = preview->instance(s1)->position == s1Before + offset && preview->instance(s2)->position == s2Before + offset
						&& preview->wire(25) && preview->wire(25)->points == moved && upper;
			unchanged = instancePosition(window, s1) == s1Before && instancePosition(window, s2) == s2Before
						&& window.session().undoStack().count() == 0;
			previewSheets = preview->sheets();
			during = view.grab().toImage();
		});
		TEST_ASSERT(previewed);
		TEST_ASSERT(unchanged);
		TEST_ASSERT(tool->previewBlock() == nullptr);	// gone with the drag

		// The release made exactly the previewed sheet, and the view shows it as the preview did.
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_ASSERT(root(window)->sheets() == previewSheets);
		TEST_ASSERT(!during.isNull() && view.grab().toImage() == during);
	}

	// T-093: a wire corner is hovered (marked), pressed (the wire is selected, the corner the selected vertex) and
	// dragged; the preview shows the moved corner, the release runs one edit.moveWireVertex; undo puts it back.
	TEST_FUNCTION(dragWireCorner)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const QVariantList points{ QVariantList{ 34, 2 }, QVariantList{ 38, 2 }, QVariantList{ 38, 6 } };
		const Id wire = Id(window.session().run(QStringLiteral("edit.addWire"), { { "points", points } }).data.toULongLong());
		TEST_ASSERT(wire != 0);
		// The chain is two segments (T-129): `wire` (34, 2)-(38, 2) and `second` (38, 2)-(38, 6); the corner is an end of
		// both, so the hit test may name either.
		Id second = 0;
		for (const Wire& w : root(window)->sheets().front().wires())
			if (w.points == std::vector<QPoint>{ { 38, 2 }, { 38, 6 } })
				second = w.id();
		TEST_ASSERT(second != 0);
		const auto isCorner = [wire, second](const std::optional<WireVertexHit>& hit, const QPoint& at, const Definition& block) {
			if (!hit || hit->position != at || (hit->wire != wire && hit->wire != second))
				return false;
			const Wire* w = block.wire(hit->wire);
			return w && hit->index >= 0 && hit->index < int(w->points.size()) && w->points[std::size_t(hit->index)] == at;
		};
		view.fit();
		SelectTool* tool = selectTool(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool || wire == 0)
			return;
		const int steps = window.session().undoStack().count();
		const QPointF corner = view.toViewport(QPointF(38, 2));

		// Hover: the corner is marked, and drawn (the view changes).
		mouse(view, QEvent::MouseMove, view.toViewport(QPointF(36, 0)), Qt::NoButton, Qt::NoButton);
		TEST_ASSERT(!tool->hoveredVertex().has_value());
		const QImage plain = view.grab().toImage();
		mouse(view, QEvent::MouseMove, corner + QPointF(2, -1), Qt::NoButton, Qt::NoButton);
		const std::optional<WireVertexHit> hovered = tool->hoveredVertex();
		TEST_ASSERT(isCorner(hovered, QPoint(38, 2), *root(window)));
		TEST_ASSERT(view.grab().toImage() != plain);
		// I-029: the mark goes when the mouse leaves the view (no stale hover square at a junction); it comes back on
		// the next move over the corner.
		QEvent leave(QEvent::Leave);
		ForeignInputGuardTestHelpers::ForeignInputGuard::sendCrossing(view, leave);
		TEST_ASSERT(!tool->hoveredVertex().has_value());
		mouse(view, QEvent::MouseMove, corner + QPointF(2, -1), Qt::NoButton, Qt::NoButton);
		TEST_ASSERT(isCorner(tool->hoveredVertex(), QPoint(38, 2), *root(window)));
		// A fit without the mouse over the view drops it too (the same zoom again, so `corner` stays).
		view.fit();
		TEST_ASSERT(!tool->hoveredVertex().has_value());
		TEST_ASSERT(view.toViewport(QPointF(38, 2)) == corner);
		mouse(view, QEvent::MouseMove, corner + QPointF(2, -1), Qt::NoButton, Qt::NoButton);
		TEST_ASSERT(isCorner(tool->hoveredVertex(), QPoint(38, 2), *root(window)));

		// Drag the corner to (40, 4): both segments keep their direction, their far ends get a bend.
		const std::vector<std::vector<QPoint>> expected{ { { 34, 2 }, { 34, 4 } }, { { 34, 4 }, { 40, 4 } }, { { 40, 4 }, { 40, 6 } }, { { 40, 6 }, { 38, 6 } } };
		const auto drawn = [&expected](const Definition& block) {
			return std::all_of(expected.begin(), expected.end(), [&block](const std::vector<QPoint>& segment) {
				const std::vector<Wire>& wires = block.sheets().front().wires();
				return std::any_of(wires.begin(), wires.end(), [&segment](const Wire& w) {
					return w.points == segment || w.points == std::vector<QPoint>{ segment[1], segment[0] };
				});
			});
		};
		bool previewed = false;
		dragWith(view, corner, corner + QPointF(2, 2) * view.pixelsPerGrid(), Qt::NoModifier, [&]() {
			const Definition* preview = tool->previewBlock();
			previewed = tool->draggingVertex() && preview && drawn(*preview) && root(window)->wire(wire)->points.size() == 2
						&& window.session().undoStack().count() == steps;
		});
		TEST_ASSERT(previewed);
		TEST_ASSERT(drawn(*root(window)));
		TEST_ASSERT(root(window)->wire(wire)->points == (std::vector<QPoint>{ { 34, 4 }, { 40, 4 } }));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_COMPARE(window.session().undoStack().text(steps), QString("edit.moveWireVertex"));
		const std::vector<Id>& selection = window.session().context().selection;
		TEST_ASSERT(selection.size() == 1 && (selection.front() == wire || selection.front() == second));
		const std::optional<WireVertexHit> selected = tool->selectedVertex();
		TEST_ASSERT(isCorner(selected, QPoint(40, 4), *root(window)) && selected->wire == selection.front());

		// Undo gives the L back; Esc clears the selection and with it the selected vertex.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("edit.undo"))));
		TEST_ASSERT(root(window)->wire(wire)->points == (std::vector<QPoint>{ { 34, 2 }, { 38, 2 } }));
		TEST_ASSERT(root(window)->wire(second)->points == (std::vector<QPoint>{ { 38, 2 }, { 38, 6 } }));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(!tool->selectedVertex().has_value());

		// A wire end on a pin lies in the part's box: a press there takes the part, not the vertex.
		const std::optional<QPointF> pinEnd = view.viewportPosition(QStringLiteral("S1"), QStringLiteral("1"));	// pushbutton NC: 1-2 (T-216)
		TEST_ASSERT(pinEnd.has_value());
		if (pinEnd)
		{
			mouse(view, QEvent::MouseMove, *pinEnd, Qt::NoButton, Qt::NoButton);
			TEST_ASSERT(!tool->hoveredVertex().has_value());
		}
	}

	// I-029: an opened project shows no hover mark on any sheet. The select tool, set on a view not laid out yet, takes
	// the keyboard cursor's move at a tiny zoom, where a vertex is in reach; the fit at the view's size drops that mark.
	TEST_FUNCTION(noHoverMarkAfterOpening)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		window.session().setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("stardelta-doc")));
		const Project& project = window.session().context().project;
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root != nullptr && root->sheets().size() == 3);
		if (!root)
			return;
		std::vector<Id> sheets;
		for (const Sheet& sheet : root->sheets())
			sheets.push_back(sheet.id());
		for (Id sheet : sheets)
		{
			SheetView* view = window.showLocation(project.root, sheet);
			TEST_ASSERT(view != nullptr);
			if (!view)
				continue;
			TEST_ASSERT(UnitTest::Gui::waitFor([&window, view, sheet]() {
				QApplication::processEvents();
				return &window.sheetView() == view && view->sheet() == sheet && view->width() > 100;
			}, 5000));
			view->fit();
			QApplication::processEvents();
			const SelectTool* tool = dynamic_cast<const SelectTool*>(&view->tool());
			TEST_ASSERT(tool != nullptr);
			TEST_ASSERT_M(tool && !tool->hoveredVertex().has_value(), QStringLiteral("hover mark on sheet %1").arg(sheet).toStdString());
		}
	}

	// I-037 (I-034): a click on a wire segment, then U pressed once through Qt's shortcut map: the whole net on the
	// sheet is selected at once, from every segment of the latch the click hits alone; among them the rail segment
	// between two junctions (its own connection) and segments of runs with corners between a pin and a junction (before
	// I-037 the first U selected that run only, the second the net).
	TEST_FUNCTION(uOnceAfterClickingAWire)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Definition* block = root(window);
		const Project& project = window.session().context().project;
		int tested = 0;
		int runs = 0;		// segments of a run with corners, shorter than the net
		bool rail = false;	// the rail segment (8, 4)-(18, 4) between two junctions
		for (const Wire& wire : block->sheet(view.sheet())->wires())
		{
			if (wire.points.size() != 2)
				continue;
			UnitTest::Gui::keyClick(&view, Qt::Key_Escape);	// nothing selected
			const QPointF middle = QPointF(wire.points[0] + wire.points[1]) / 2.0;
			TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.toViewport(middle).toPoint()));
			if (window.session().context().selection != std::vector<Id>{ wire.id() })
				continue;	// a part or a text lies there
			std::vector<Id> net = sheetNetWires(project, *block, wire.id());
			const std::vector<Id> connection = connectedSegments(project, *block, wire.id());
			KeyRoutingTestHelpers::realKeyClick(window, view, Qt::Key_U);
			TEST_ASSERT_M(window.session().context().selection == net, QStringLiteral("wire %1").arg(wire.id()).toStdString());
			++tested;
			runs += connection.size() > 1 && connection.size() < net.size() ? 1 : 0;
			rail = rail || (std::min(wire.points[0].x(), wire.points[1].x()) == 8 && std::max(wire.points[0].x(), wire.points[1].x()) == 18
							&& wire.points[0].y() == 4 && wire.points[1].y() == 4 && net.size() > 3);
		}
		TEST_ASSERT(tested > 5 && runs > 0 && rail);
		TEST_COMPARE(window.session().undoStack().count(), 0);
	}

	// T-154: a right-button drag around S1 and S2 selects both like Shift+drag and opens no menu; with Ctrl it adds G1.
	TEST_FUNCTION(rightDragSelectsWithoutMenu)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const auto frameOf = [&](std::initializer_list<const char*> tags, std::set<Id>& ids) {
			QRectF frame;
			for (const char* tag : tags)
			{
				const Id id = elementOf(window, QString::fromLatin1(tag));
				ids.insert(id);
				if (id != 0)
					frame |= instanceBounds(window.session().context().project, *root(window)->instance(id));
			}
			return frame.adjusted(-0.3, -0.3, 0.3, 0.3);
		};
		const auto rightDrag = [&](const QRectF& frame, Qt::KeyboardModifiers modifiers) {
			const QPointF from = view.toViewport(frame.topLeft());
			const QPointF to = view.toViewport(frame.bottomRight());
			bool banding = false;
			mouse(view, QEvent::MouseButtonPress, from, Qt::RightButton, Qt::RightButton, modifiers);
			for (int step = 1; step <= 8; ++step)
				mouse(view, QEvent::MouseMove, from + (to - from) * step / 8, Qt::NoButton, Qt::RightButton, modifiers);
			banding = selectTool(window) && selectTool(window)->banding();
			mouse(view, QEvent::MouseButtonRelease, to, Qt::RightButton, Qt::NoButton, modifiers);
			QApplication::processEvents();
			return banding;
		};
		const auto closePopup = []() {
			QWidget* popup = QApplication::activePopupWidget();
			if (popup)
				popup->close();
			return popup == nullptr;
		};

		std::set<Id> expected;
		const QRectF frame = frameOf({ "S1", "S2" }, expected);
		TEST_ASSERT(expected.size() == 2 && !expected.count(0));
		TEST_ASSERT(rightDrag(frame, Qt::NoModifier));
		TEST_ASSERT(closePopup());	// no context menu after the drag
		TEST_ASSERT(selectedInstances(window) == expected);
		TEST_ASSERT(selectTool(window) && !selectTool(window)->banding());

		// Ctrl adds: a frame around G1 keeps the two.
		const QRectF g1Frame = frameOf({ "G1" }, expected);
		TEST_ASSERT(rightDrag(g1Frame, Qt::ControlModifier));
		TEST_ASSERT(closePopup());
		TEST_ASSERT(selectedInstances(window) == expected);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// Esc during a right drag cancels it: nothing selected changes and no menu opens.
		const std::vector<Id> before = window.session().context().selection;
		const QPointF from = emptyPoint(window);
		mouse(view, QEvent::MouseButtonPress, from, Qt::RightButton, Qt::RightButton);
		mouse(view, QEvent::MouseMove, from + QPointF(40, 40), Qt::NoButton, Qt::RightButton);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		mouse(view, QEvent::MouseButtonRelease, from + QPointF(40, 40), Qt::RightButton, Qt::NoButton);
		QApplication::processEvents();
		TEST_ASSERT(closePopup());
		TEST_ASSERT(window.session().context().selection == before);

		// A left drag on empty space still pans.
		const QPointF origin = view.origin();
		TEST_ASSERT(UnitTest::Gui::drag(&view, emptyPoint(window).toPoint(), (emptyPoint(window) + QPointF(60, 30)).toPoint()));
		TEST_ASSERT(view.origin() != origin);
		TEST_ASSERT(window.session().context().selection == before);
	}

	// T-154: a right click without moving still opens the context menu (the test closes it).
	TEST_FUNCTION(rightClickStillOpensMenu)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		bool shown = false;
		UnitTest::Gui::onNextWindowOfClass(QStringLiteral("QMenu"), [&shown](QWidget* menu) {
			shown = menu->objectName() == QLatin1String(SelectTool::kMenuName);
			menu->close();
		});
		const QPointF at = positionOf(window, QStringLiteral("K1"));
		mouse(view, QEvent::MouseButtonPress, at, Qt::RightButton, Qt::RightButton);
		mouse(view, QEvent::MouseMove, at + QPointF(1, 1), Qt::NoButton, Qt::RightButton);	// below the drag distance
		mouse(view, QEvent::MouseButtonRelease, at + QPointF(1, 1), Qt::RightButton, Qt::NoButton);
		TEST_ASSERT(UnitTest::Gui::waitFor([&shown]() { return shown; }));
		if (QWidget* popup = QApplication::activePopupWidget())
			popup->close();
		QApplication::processEvents();
		TEST_ASSERT(QApplication::activePopupWidget() == nullptr);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
	}

	// T-170 (KiCad): a right drag from left to right is a window (only what lies wholly inside), from right to left a
	// crossing (also what it touches); up or down does not matter. S1 wholly inside is taken by both; K1 half inside
	// and a wire segment passing through the frame with both ends outside only by a crossing. Ctrl adds in both modes,
	// Shift+left drag follows the same rule; no menu opens; the tints of the two differ in both themes.
	TEST_FUNCTION(windowAndCrossingByDirection)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Project& project = window.session().context().project;
		const auto rightDrag = [&](const QPointF& fromGrid, const QPointF& toGrid, Qt::KeyboardModifiers modifiers, AreaSelection& mode, QString& hint) {
			const QPointF from = view.toViewport(fromGrid);
			const QPointF to = view.toViewport(toGrid);
			mouse(view, QEvent::MouseButtonPress, from, Qt::RightButton, Qt::RightButton, modifiers);
			for (int step = 1; step <= 8; ++step)
				mouse(view, QEvent::MouseMove, from + (to - from) * step / 8, Qt::NoButton, Qt::RightButton, modifiers);
			const bool banding = selectTool(window) && selectTool(window)->banding();
			if (banding)
			{
				mode = selectTool(window)->bandMode();
				hint = selectTool(window)->statusHint();
			}
			mouse(view, QEvent::MouseButtonRelease, to, Qt::RightButton, Qt::NoButton, modifiers);
			QApplication::processEvents();
			QWidget* popup = QApplication::activePopupWidget();
			if (popup)
				popup->close();
			return banding && popup == nullptr;	// no context menu after the drag
		};
		const auto selected = [&](Id id) {
			const std::vector<Id>& ids = window.session().context().selection;
			return std::find(ids.begin(), ids.end(), id) != ids.end();
		};
		AreaSelection mode = AreaSelection::Window;
		QString windowHint;
		QString crossingHint;
		QString hint;

		// S1 wholly inside: both directions take it; bottom right to top left is a crossing.
		const Id s1 = elementOf(window, QStringLiteral("S1"));
		TEST_ASSERT(s1 != 0);
		if (s1 == 0)
			return;
		const QRectF s1Frame = instanceBounds(project, *root(window)->instance(s1)).adjusted(-0.3, -0.3, 0.3, 0.3);
		TEST_ASSERT(rightDrag(s1Frame.topLeft(), s1Frame.bottomRight(), Qt::NoModifier, mode, windowHint));
		TEST_ASSERT(mode == AreaSelection::Window);
		TEST_ASSERT(selected(s1));
		TEST_ASSERT(rightDrag(s1Frame.bottomRight(), s1Frame.topLeft(), Qt::NoModifier, mode, crossingHint));
		TEST_ASSERT(mode == AreaSelection::Crossing);
		TEST_ASSERT(selected(s1));
		TEST_ASSERT(!windowHint.isEmpty() && !crossingHint.isEmpty() && windowHint != crossingHint);

		// K1 half inside: dragged from bottom left to top right (a window: only x counts) it is not taken, dragged from
		// top right to bottom left (a crossing) it is.
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		TEST_ASSERT(k1 != 0);
		if (k1 == 0)
			return;
		const QRectF k1Box = instanceBounds(project, *root(window)->instance(k1));
		const QRectF half(QPointF(k1Box.left() - 0.5, k1Box.top() - 0.3), QPointF(k1Box.center().x(), k1Box.bottom() + 0.3));
		TEST_ASSERT(rightDrag(half.bottomLeft(), half.topRight(), Qt::NoModifier, mode, hint));
		TEST_ASSERT(mode == AreaSelection::Window && hint == windowHint);
		TEST_ASSERT(!selected(k1));
		TEST_ASSERT(rightDrag(half.topRight(), half.bottomLeft(), Qt::NoModifier, mode, hint));
		TEST_ASSERT(mode == AreaSelection::Crossing && hint == crossingHint);
		TEST_ASSERT(selected(k1));

		// A wire segment through a small frame, both ends outside it, nothing else touched.
		const Sheet* sheet = root(window)->sheet(view.sheet());
		TEST_ASSERT(sheet != nullptr);
		if (!sheet)
			return;
		const double halfSide = std::max(0.5, (QApplication::startDragDistance() + 4) / view.pixelsPerGrid());
		Id wire = 0;
		QRectF onWire;
		for (const Wire& candidate : sheet->wires())
		{
			if (candidate.points.size() != 2)
				continue;
			const QPointF middle = (QPointF(candidate.points[0]) + QPointF(candidate.points[1])) / 2;
			const QRectF frame(middle - QPointF(halfSide, halfSide), middle + QPointF(halfSide, halfSide));
			if (frame.contains(QPointF(candidate.points[0])) || frame.contains(QPointF(candidate.points[1])))
				continue;
			if (elementsIn(project, *root(window), view.sheet(), frame, AreaSelection::Crossing) == std::vector<Id>{ candidate.id() })
			{
				wire = candidate.id();
				onWire = frame;
				break;
			}
		}
		TEST_ASSERT(wire != 0);
		if (wire == 0)
			return;
		TEST_ASSERT(rightDrag(onWire.topLeft(), onWire.bottomRight(), Qt::NoModifier, mode, hint));
		TEST_ASSERT(window.session().context().selection.empty());
		TEST_ASSERT(rightDrag(onWire.bottomRight(), onWire.topLeft(), Qt::NoModifier, mode, hint));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ wire });

		// Ctrl adds in both modes: a window around S1, then a crossing over K1's half keep the wire.
		TEST_ASSERT(rightDrag(s1Frame.topLeft(), s1Frame.bottomRight(), Qt::ControlModifier, mode, hint));
		TEST_ASSERT(selected(wire) && selected(s1) && !selected(k1));
		TEST_ASSERT(rightDrag(half.topRight(), half.bottomLeft(), Qt::ControlModifier, mode, hint));
		TEST_ASSERT(selected(wire) && selected(s1) && selected(k1));
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// Shift+left drag follows the same rule.
		dragWith(view, view.toViewport(half.topLeft()), view.toViewport(half.bottomRight()), Qt::ShiftModifier);
		TEST_ASSERT(!selected(k1));
		dragWith(view, view.toViewport(half.bottomRight()), view.toViewport(half.topLeft()), Qt::ShiftModifier);
		TEST_ASSERT(selected(k1));

		// The tints differ in both themes: a window's is the selection colour, a crossing's greener.
		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light })
		{
			const Theme& theme = Theme::get(kind);
			const QColor windowFill = SelectTool::areaFill(theme, AreaSelection::Window);
			const QColor crossingFill = SelectTool::areaFill(theme, AreaSelection::Crossing);
			TEST_ASSERT(windowFill.rgb() == theme.sel.rgb());
			TEST_ASSERT(crossingFill.rgb() != windowFill.rgb() && crossingFill.alpha() == windowFill.alpha());
			TEST_ASSERT(crossingFill.green() > crossingFill.blue());
		}
	}
};

TEST_INSTANTIATE(TST_selectTool);
