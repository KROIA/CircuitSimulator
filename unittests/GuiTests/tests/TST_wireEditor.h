// @file TST_wireEditor.h
// @brief The KiCad-style wire editor UI (T-129b) on the latch example: the wire tool snaps to wires when zoomed out,
// shows the connect ring, keeps a chain and commits it as one undo step, discards it on Esc, finishes it on a right
// click, turns its corners by the first mouse move and `/`; the select tool selects one segment with grips, drags a
// grip (edit.moveWireVertex), drags the body keeping the connections and Alt-drags it detached, selects the
// connection by double click, U and the wire menu in both stages, deletes one segment, drops merged-away ids from the
// selection and breaks hover ties deterministically. MainWindow, unthreaded; synthetic input inside ForeignInputGuard,
// the window exposed before the first event (I-020).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <algorithm>
#include <functional>
#include <memory>
#include <set>

namespace WireEditorTestHelpers
{
	using namespace CircuitSimulator;

	inline void mouse(QWidget& view, QEvent::Type type, const QPointF& position, Qt::MouseButton button, Qt::MouseButtons buttons,
					  Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, modifiers);
		QApplication::sendEvent(&view, &event);
	}

	inline void moveGrid(SheetView& view, const QPointF& grid)
	{
		mouse(view, QEvent::MouseMove, view.toViewport(grid), Qt::NoButton, Qt::NoButton);
		QApplication::processEvents();
	}

	// Moves to the grid point, then clicks there with `button`.
	inline void clickGrid(SheetView& view, const QPointF& grid, Qt::MouseButton button = Qt::LeftButton)
	{
		const QPointF at = view.toViewport(grid);
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, at, button, button);
		mouse(view, QEvent::MouseButtonRelease, at, button, Qt::NoButton);
		QApplication::processEvents();
	}

	// A double click as Qt delivers it: press, release, double click, release.
	inline void doubleClickGrid(SheetView& view, const QPointF& grid)
	{
		const QPointF at = view.toViewport(grid);
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
	}

	// A left-button drag in grid units in 8 steps with `modifiers` held; `beforeRelease` runs before the release.
	inline void dragGrid(SheetView& view, const QPointF& from, const QPointF& to, Qt::KeyboardModifiers modifiers,
						 const std::function<void()>& beforeRelease = {})
	{
		const QPointF a = view.toViewport(from);
		const QPointF b = view.toViewport(to);
		mouse(view, QEvent::MouseMove, a, Qt::NoButton, Qt::NoButton, modifiers);
		mouse(view, QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton, modifiers);
		for (int step = 1; step <= 8; ++step)
			mouse(view, QEvent::MouseMove, a + (b - a) * step / 8, Qt::NoButton, Qt::LeftButton, modifiers);
		if (beforeRelease)
			beforeRelease();
		mouse(view, QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton, modifiers);
		QApplication::processEvents();
	}

	// True when the view takes the key from the window's shortcuts (QEvent::ShortcutOverride accepted).
	inline bool viewClaims(SheetView& view, Qt::Key key)
	{
		QKeyEvent event(QEvent::ShortcutOverride, key, Qt::NoModifier);
		event.ignore();
		QApplication::sendEvent(&view, &event);
		return event.isAccepted();
	}

	// The latch at zoom 1, the sheet from (-2, -2) in the view's top left corner.
	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		if (!window.openProject(QStringLiteral(":/examples/latch.csim")))
			return false;
		window.sheetView().setZoom(1, QPointF());
		window.sheetView().setOrigin(QPointF(-2, -2));
		return true;
	}

	inline const Definition* root(MainWindow& window)
	{
		const CommandContext& context = window.session().context();
		return context.project.definition(context.project.root);
	}

	inline const std::vector<Id>& selection(MainWindow& window)
	{
		return window.session().context().selection;
	}

	template<typename Tool>
	Tool* toolOf(MainWindow& window)
	{
		return dynamic_cast<Tool*>(&window.sheetView().tool());
	}

	// The id of the segment a-b (either way round) on the root's first sheet; 0 when there is none.
	inline Id segment(const Definition& block, const QPoint& a, const QPoint& b)
	{
		for (const Wire& wire : block.sheets().front().wires())
			if (wire.points == std::vector<QPoint>{ a, b } || wire.points == std::vector<QPoint>{ b, a })
				return wire.id();
		return 0;
	}

	// Adds the chain through edit.addWire; the id of its first segment.
	inline Id addChain(MainWindow& window, std::initializer_list<QPoint> points)
	{
		QVariantList list;
		for (const QPoint& p : points)
			list.append(QVariant(QVariantList{ p.x(), p.y() }));
		return Id(window.session().run(QStringLiteral("edit.addWire"), { { "points", list } }).data.toULongLong());
	}

	// The net (pins and wires) of `wire` on the root block; empty when no net holds it.
	inline const Net* netOf(const std::vector<Net>& nets, Id wire)
	{
		for (const Net& net : nets)
			if (std::find(net.wires.begin(), net.wires.end(), wire) != net.wires.end())
				return &net;
		return nullptr;
	}

	// The nets of the root block as sets of pins (instance id, pin id); nets without pins are left out.
	inline std::set<std::set<std::pair<Id, int>>> pinNets(MainWindow& window)
	{
		std::set<std::set<std::pair<Id, int>>> nets;
		for (const Net& net : root(window)->nets(window.session().context().project))
		{
			std::set<std::pair<Id, int>> pins;
			for (const PinRef& pin : net.pins)
				pins.insert({ pin.instance, int(pin.pin) });
			if (!pins.empty())
				nets.insert(pins);
		}
		return nets;
	}

	inline bool hasDot(MainWindow& window, const QPoint& at)
	{
		const std::shared_ptr<const std::vector<QPoint>> dots = junctionDots(window.session().context().project, *root(window), window.sheetView().sheet());
		return dots && std::find(dots->begin(), dots->end(), at) != dots->end();
	}

	inline QStringList menuItems(QMenu& menu)
	{
		QStringList names;
		for (QAction* action : menu.actions())
			names.append(action->isSeparator() ? QStringLiteral("-") : action->objectName());
		return names;
	}

	inline std::vector<Id> sorted(std::vector<Id> ids)
	{
		std::sort(ids.begin(), ids.end());
		return ids;
	}
}

class TST_wireEditor : public UnitTest::Test
{
	TEST_CLASS(TST_wireEditor)
public:
	TST_wireEditor()
		: Test("TST_wireEditor")
	{
		ADD_TEST(TST_wireEditor::railReproduction);
		ADD_TEST(TST_wireEditor::snapsToWireZoomedOut);
		ADD_TEST(TST_wireEditor::connectRing);
		ADD_TEST(TST_wireEditor::chainIsOneUndoStepAndPosture);
		ADD_TEST(TST_wireEditor::escDiscardsRightClickFinishes);
		ADD_TEST(TST_wireEditor::segmentSelectionGripsAndDelete);
		ADD_TEST(TST_wireEditor::gripDragAndStaleIds);
		ADD_TEST(TST_wireEditor::bodyDragKeepsConnections);
		ADD_TEST(TST_wireEditor::altDragDetaches);
		ADD_TEST(TST_wireEditor::selectConnectionBothStages);
		ADD_TEST(TST_wireEditor::hoverTies);
	}

private:
	// The T-129 design's reproduction: a wire from inside the rail at (20, 4) down to (20, 8). The old gestures (click,
	// click, Esc) now discard the chain (decision 2), so nothing is added; finished by a double click it is one undo
	// step, the rail is broken at (20, 4) with a junction dot there, and the new wire is on the rail's net.
	TEST_FUNCTION(railReproduction)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		ProjectSession& session = window.session();
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		WireTool* wire = toolOf<WireTool>(window);
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		const Id rail = segment(*root(window), { 18, 4 }, { 24, 4 });
		TEST_ASSERT(rail != 0);
		TEST_ASSERT(!hasDot(window, { 20, 4 }));

		// Click, click, Esc: discarded.
		clickGrid(view, QPointF(20, 4));
		clickGrid(view, QPointF(20, 8));
		TEST_ASSERT(wire->chain() == (QList<QPoint>{ { 20, 4 }, { 20, 8 } }));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(wire->chain().isEmpty());
		TEST_COMPARE(session.undoStack().count(), 0);
		TEST_ASSERT(segment(*root(window), { 20, 4 }, { 20, 8 }) == 0);

		// Click, double click: committed.
		clickGrid(view, QPointF(20, 4));
		doubleClickGrid(view, QPointF(20, 8));
		TEST_ASSERT(!wire->start().has_value());
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_COMPARE(session.undoStack().text(0), QString("edit.addWire"));
		const Definition* block = root(window);
		const Id drawn = segment(*block, { 20, 4 }, { 20, 8 });
		TEST_ASSERT(drawn != 0);
		TEST_ASSERT(segment(*block, { 18, 4 }, { 20, 4 }) != 0 && segment(*block, { 20, 4 }, { 24, 4 }) != 0);
		TEST_ASSERT(hasDot(window, { 20, 4 }));
		const std::vector<Net> nets = block->nets(session.context().project);
		const Net* net = netOf(nets, drawn);
		TEST_ASSERT(net != nullptr && net == netOf(nets, segment(*block, { 2, 4 }, { 8, 4 })));
		TEST_ASSERT(toolOf<WireTool>(window) == wire);

		// One undo takes the whole chain back and mends the rail.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(segment(*root(window), { 20, 4 }, { 20, 8 }) == 0);
		TEST_COMPARE(segment(*root(window), { 18, 4 }, { 24, 4 }), rail);
		TEST_ASSERT(!hasDot(window, { 20, 4 }));
	}

	// Zoomed out (4 pixels per grid) a click 1.2 grid below the rail lands on it: the snap reaches a wire within
	// kPinSnapPixels; the wire ends there, connected (junction dot, the rail's net). The label tool's snap (pins only)
	// keeps the grid point.
	TEST_FUNCTION(snapsToWireZoomedOut)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		view.setZoom(SheetView::kMinZoom, QPointF());
		view.setOrigin(QPointF(-2, -2));
		TEST_ASSERT(view.pixelsPerGrid() <= 4.01);
		const QPointF besideRail(20.3, 5.2);
		TEST_COMPARE(WireTool::snap(view, view.toViewport(besideRail), true), QPoint(20, 4));
		TEST_COMPARE(WireTool::snap(view, view.toViewport(besideRail)), QPoint(20, 5));

		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		WireTool* wire = toolOf<WireTool>(window);
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		clickGrid(view, QPointF(36, 0));
		clickGrid(view, besideRail);	// horizontally first, then down onto the rail: ends there
		TEST_ASSERT(!wire->start().has_value());
		TEST_COMPARE(window.session().undoStack().count(), 1);
		const Definition* block = root(window);
		const Id down = segment(*block, { 20, 0 }, { 20, 4 });
		TEST_ASSERT(down != 0 && segment(*block, { 36, 0 }, { 20, 0 }) != 0);
		TEST_ASSERT(hasDot(window, { 20, 4 }));
		const std::vector<Net> nets = block->nets(window.session().context().project);
		TEST_ASSERT(netOf(nets, down) != nullptr && netOf(nets, down) == netOf(nets, segment(*block, { 2, 4 }, { 8, 4 })));
	}

	// The ring at the snapped mouse point says whether a click there connects: on a pin, a label point, a wire and the
	// open chain itself; not in free space. A connecting ring is drawn differently.
	TEST_FUNCTION(connectRing)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(window.session().run(QStringLiteral("edit.placeLabel"), { { "name", "NET1" }, { "x", 44 }, { "y", 0 } }).ok);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		WireTool* wire = toolOf<WireTool>(window);
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		view.setFocusPolicy(Qt::NoFocus);	// no keyboard cursor in the grabs
		view.clearFocus();

		const struct
		{
			QPointF at;
			QPoint snapped;
			bool connects;
		} cases[] = {
			{ { 38.1, 12.2 }, { 38, 12 }, false },	// free space
			{ { 18.2, 6.2 }, { 18, 6 }, true },		// a contact's pin
			{ { 44.2, 0.2 }, { 44, 0 }, true },		// the label's point
			{ { 13.1, 4.2 }, { 13, 4 }, true },		// inside the rail
		};
		for (const auto& c : cases)
		{
			moveGrid(view, c.at);
			TEST_ASSERT(wire->mousePoint() == c.snapped);
			TEST_COMPARE(wire->mouseConnects(), c.connects);
		}

		// The same place drawn with and without the connection: the ring differs.
		moveGrid(view, QPointF(40, 16));
		const QImage plain = view.grab().toImage();
		TEST_ASSERT(window.session().run(QStringLiteral("edit.placeLabel"), { { "name", "NET2" }, { "x", 40 }, { "y", 16 } }).ok);
		const QImage labelOnly = view.grab().toImage();
		moveGrid(view, QPointF(40.2, 16.2));
		moveGrid(view, QPointF(40, 16));
		TEST_ASSERT(wire->mouseConnects());
		const QImage ring = view.grab().toImage();
		TEST_ASSERT(ring != labelOnly && labelOnly != plain);
		const QPoint centre = view.toViewport(QPointF(40, 16)).toPoint() * view.devicePixelRatioF();
		TEST_ASSERT(ring.pixelColor(centre) == Theme::get(view.theme()).sel);	// the dot inside

		// The open chain counts: from (36, 20) to (42, 20), back over (38, 20).
		clickGrid(view, QPointF(36, 20));
		clickGrid(view, QPointF(42, 20));
		moveGrid(view, QPointF(38, 20));
		TEST_ASSERT(wire->mouseConnects());
		moveGrid(view, QPointF(38, 21));
		TEST_ASSERT(!wire->mouseConnects());
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
	}

	// A chain through free space is kept by the tool and committed once (one undo step) by the double click. The first
	// mouse move from each point decides its corner; `/` switches it while a chain is open and is the window's shortcut
	// otherwise.
	TEST_FUNCTION(chainIsOneUndoStepAndPosture)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		ProjectSession& session = window.session();
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		WireTool* wire = toolOf<WireTool>(window);
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;
		const std::size_t wiresBefore = root(window)->sheets().front().wires().size();
		TEST_ASSERT(!viewClaims(view, Qt::Key_Slash));	// no chain: the window's shortcut (Search Parts)
		const QString idleHint = wire->statusHint();

		clickGrid(view, QPointF(36, 8));
		TEST_ASSERT(viewClaims(view, Qt::Key_Slash));
		TEST_ASSERT(wire->statusHint() != idleHint);
		moveGrid(view, QPointF(40, 10));	// mostly sideways: horizontal first
		TEST_ASSERT(!wire->verticalFirst());
		clickGrid(view, QPointF(40, 10));
		TEST_ASSERT(wire->chain() == (QList<QPoint>{ { 36, 8 }, { 40, 8 }, { 40, 10 } }));
		moveGrid(view, QPointF(41, 14));	// mostly down: vertical first
		TEST_ASSERT(wire->verticalFirst());
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::Key_Slash)) == false);	// the view takes it
		TEST_ASSERT(!wire->verticalFirst());
		moveGrid(view, QPointF(41, 15));	// decided: further moves keep it
		TEST_ASSERT(!wire->verticalFirst());
		clickGrid(view, QPointF(41, 14));
		TEST_ASSERT(wire->chain() == (QList<QPoint>{ { 36, 8 }, { 40, 8 }, { 40, 10 }, { 41, 10 }, { 41, 14 } }));
		TEST_COMPARE(session.undoStack().count(), 0);	// nothing in the document yet
		TEST_COMPARE(root(window)->sheets().front().wires().size(), wiresBefore);

		doubleClickGrid(view, QPointF(44, 14));
		TEST_ASSERT(wire->chain().isEmpty());
		TEST_ASSERT(!viewClaims(view, Qt::Key_Slash));
		TEST_COMPARE(wire->statusHint(), idleHint);
		TEST_COMPARE(session.undoStack().count(), 1);
		const Definition* block = root(window);
		const std::vector<std::pair<QPoint, QPoint>> runs{ { { 36, 8 }, { 40, 8 } }, { { 40, 8 }, { 40, 10 } }, { { 40, 10 }, { 41, 10 } },
														   { { 41, 10 }, { 41, 14 } }, { { 41, 14 }, { 44, 14 } } };
		for (const auto& [a, b] : runs)
			TEST_ASSERT_M(segment(*block, a, b) != 0, "segment from " + std::to_string(a.x()) + "," + std::to_string(a.y()));
		TEST_COMPARE(block->sheets().front().wires().size(), wiresBefore + runs.size());

		// One undo takes it all back.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(root(window)->sheets().front().wires().size(), wiresBefore);

		// A click that leaves without a move decides by itself: mostly down, vertical first.
		clickGrid(view, QPointF(36, 8));
		mouse(view, QEvent::MouseButtonPress, view.toViewport(QPointF(37, 12)), Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, view.toViewport(QPointF(37, 12)), Qt::LeftButton, Qt::NoButton);
		TEST_ASSERT(wire->chain() == (QList<QPoint>{ { 36, 8 }, { 36, 12 }, { 37, 12 } }));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
	}

	// Esc discards the open chain (the tool stays), the next Esc returns to select. A right click finishes the chain at
	// its last point (the piece to the mouse is not added); with no chain it returns to select.
	TEST_FUNCTION(escDiscardsRightClickFinishes)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		ProjectSession& session = window.session();
		QAction* wireAction = window.actionHub().action(QStringLiteral("tool.wire"));
		TEST_ASSERT(UnitTest::Gui::triggerAction(wireAction));
		WireTool* wire = toolOf<WireTool>(window);
		TEST_ASSERT(wire != nullptr);
		if (!wire)
			return;

		clickGrid(view, QPointF(36, 8));
		clickGrid(view, QPointF(40, 8));
		clickGrid(view, QPointF(40, 12));
		TEST_COMPARE(wire->chain().size(), qsizetype(3));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(wire->chain().isEmpty() && toolOf<WireTool>(window) == wire);
		TEST_COMPARE(session.undoStack().count(), 0);
		TEST_ASSERT(segment(*root(window), { 36, 8 }, { 40, 8 }) == 0);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);

		TEST_ASSERT(UnitTest::Gui::triggerAction(wireAction));
		clickGrid(view, QPointF(36, 8));
		clickGrid(view, QPointF(40, 8));
		moveGrid(view, QPointF(44, 12));
		clickGrid(view, QPointF(44, 12), Qt::RightButton);
		TEST_ASSERT(wire->chain().isEmpty() && toolOf<WireTool>(window) == wire);
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_ASSERT(segment(*root(window), { 36, 8 }, { 40, 8 }) != 0);
		TEST_ASSERT(segment(*root(window), { 40, 8 }, { 44, 8 }) == 0 && segment(*root(window), { 40, 8 }, { 40, 12 }) == 0);
		TEST_ASSERT(QApplication::activePopupWidget() == nullptr);
		clickGrid(view, QPointF(44, 12), Qt::RightButton);
		TEST_ASSERT(toolOf<SelectTool>(window) != nullptr);
	}

	// A click on a wire selects that one segment, which shows grips at its two ends; Del deletes only it.
	TEST_FUNCTION(segmentSelectionGripsAndDelete)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		SelectTool* tool = toolOf<SelectTool>(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const Id left = segment(*root(window), { 8, 4 }, { 18, 4 });
		const Id right = segment(*root(window), { 18, 4 }, { 24, 4 });
		TEST_ASSERT(left != 0 && right != 0);
		TEST_ASSERT(tool->grips(view).empty());
		const QString plainHint = tool->statusHint();

		clickGrid(view, QPointF(13, 4));
		TEST_ASSERT(selection(window) == std::vector<Id>{ left });
		const std::vector<WireVertexHit> grips = tool->grips(view);
		TEST_COMPARE(grips.size(), std::size_t(2));
		std::set<std::pair<int, int>> ends;
		for (const WireVertexHit& grip : grips)
		{
			TEST_COMPARE(grip.wire, left);
			ends.insert({ grip.position.x(), grip.position.y() });
		}
		TEST_ASSERT(ends == (std::set<std::pair<int, int>>{ { 8, 4 }, { 18, 4 } }));
		TEST_ASSERT(tool->statusHint() != plainHint);	// the wire hint

		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Delete));
		TEST_ASSERT(root(window)->wire(left) == nullptr);
		TEST_ASSERT(root(window)->wire(right) != nullptr && segment(*root(window), { 18, 4 }, { 24, 4 }) == right);
		TEST_ASSERT(segment(*root(window), { 2, 4 }, { 8, 4 }) != 0);
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_ASSERT(selection(window).empty() && tool->grips(view).empty());
	}

	// A grip drag moves the point (edit.moveWireVertex) and keeps the segment selected with its moved end as the
	// selected vertex. When the end lands on a collinear segment the two merge (result -1): no vertex stays selected,
	// and the id that merged away leaves the selection.
	TEST_FUNCTION(gripDragAndStaleIds)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		ProjectSession& session = window.session();
		SelectTool* tool = toolOf<SelectTool>(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;

		// An L: (34, 2)-(38, 2)-(38, 6). Its end (34, 2) dragged up to (34, 0): the free corner slides along.
		const Id a = addChain(window, { { 34, 2 }, { 38, 2 }, { 38, 6 } });
		TEST_ASSERT(a != 0);
		clickGrid(view, QPointF(36, 2));
		TEST_ASSERT(selection(window) == std::vector<Id>{ a });
		const int steps = session.undoStack().count();
		bool previewed = false;
		dragGrid(view, QPointF(34, 2), QPointF(34, 0), Qt::NoModifier, [&]() {
			const Definition* preview = tool->previewBlock();
			previewed = tool->draggingVertex() && preview && preview->wire(a) && preview->wire(a)->points.front().y() == 0;
		});
		TEST_ASSERT(previewed);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("edit.moveWireVertex"));
		TEST_COMPARE(segment(*root(window), { 34, 0 }, { 38, 0 }), a);
		TEST_ASSERT(segment(*root(window), { 38, 0 }, { 38, 6 }) != 0);
		TEST_ASSERT(selection(window) == std::vector<Id>{ a });
		TEST_ASSERT(tool->selectedVertex().has_value() && tool->selectedVertex()->position == QPoint(34, 0));

		// Merged into a lower id: (42, 12)-(46, 12) first, then (34, 12)-(38, 12) whose end goes to (42, 12).
		const Id lower = addChain(window, { { 42, 12 }, { 46, 12 } });
		const Id higher = addChain(window, { { 34, 12 }, { 38, 12 } });
		TEST_ASSERT(lower != 0 && higher > lower);
		clickGrid(view, QPointF(36, 12));
		TEST_ASSERT(selection(window) == std::vector<Id>{ higher });
		dragGrid(view, QPointF(38, 12), QPointF(42, 12), Qt::NoModifier);
		TEST_ASSERT(root(window)->wire(higher) == nullptr);
		TEST_COMPARE(segment(*root(window), { 34, 12 }, { 46, 12 }), lower);
		TEST_ASSERT(selection(window).empty());	// the merged-away id is gone
		TEST_ASSERT(!tool->selectedVertex().has_value());

		// Merging a higher id into the dragged one: it stays selected, its vertex does not (-1).
		const Id first = addChain(window, { { 34, 16 }, { 38, 16 } });
		const Id second = addChain(window, { { 42, 16 }, { 46, 16 } });
		TEST_ASSERT(first != 0 && second > first);
		clickGrid(view, QPointF(36, 16));
		dragGrid(view, QPointF(38, 16), QPointF(42, 16), Qt::NoModifier);
		TEST_COMPARE(segment(*root(window), { 34, 16 }, { 46, 16 }), first);
		TEST_ASSERT(root(window)->wire(second) == nullptr);
		TEST_ASSERT(selection(window) == std::vector<Id>{ first });
		TEST_ASSERT(!tool->selectedVertex().has_value());

		// A command run elsewhere that merges a selected id away: it leaves the selection too.
		const Id third = addChain(window, { { 34, 20 }, { 38, 20 } });
		const Id fourth = addChain(window, { { 40, 20 }, { 44, 20 } });
		session.setSelection({ third, fourth });
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.moveWireVertex"), { { "wire", qulonglong(fourth) }, { "vertex", 0 }, { "to", QVariantList{ 38, 20 } } }).ok);
		TEST_ASSERT(root(window)->wire(fourth) == nullptr);
		TEST_ASSERT(selection(window) == std::vector<Id>{ third });
	}

	// Dragging the body of the wire between S3's pin (18, 10) and M1's pin (18, 13) two grid to the right: the pins
	// stay joined through new pieces, the nets are unchanged, and the release makes exactly the previewed sheet.
	TEST_FUNCTION(bodyDragKeepsConnections)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		SelectTool* tool = toolOf<SelectTool>(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const Id wire = segment(*root(window), { 18, 10 }, { 18, 13 });
		TEST_ASSERT(wire != 0);
		const auto netsBefore = pinNets(window);

		clickGrid(view, QPointF(18, 11.5));
		TEST_ASSERT(selection(window) == std::vector<Id>{ wire });
		std::vector<Sheet> previewSheets;
		bool attached = false;
		dragGrid(view, QPointF(18, 11.5), QPointF(20, 11.5), Qt::NoModifier, [&]() {
			const Definition* preview = tool->previewBlock();
			if (!preview || !tool->dragging() || tool->detached())
				return;
			previewSheets = preview->sheets();
			attached = preview->wire(wire) && segment(*preview, { 18, 10 }, { 20, 10 }) != 0 && segment(*preview, { 18, 13 }, { 20, 13 }) != 0;
		});
		TEST_ASSERT(attached);
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_COMPARE(window.session().undoStack().text(0), QString("edit.move"));
		TEST_ASSERT(root(window)->sheets() == previewSheets);
		TEST_ASSERT(segment(*root(window), { 20, 10 }, { 20, 13 }) == wire);
		TEST_ASSERT(pinNets(window) == netsBefore);
	}

	// Alt+drag moves the same wire detached (edit.move {detach: true}): it leaves the pins, the two pins are no longer
	// on one net, and the preview showed that.
	TEST_FUNCTION(altDragDetaches)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		SelectTool* tool = toolOf<SelectTool>(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const Id wire = segment(*root(window), { 18, 10 }, { 18, 13 });
		TEST_ASSERT(wire != 0);
		const auto netsBefore = pinNets(window);

		clickGrid(view, QPointF(18, 11.5));
		std::vector<Sheet> previewSheets;
		QString hint;
		dragGrid(view, QPointF(18, 11.5), QPointF(20, 11.5), Qt::AltModifier, [&]() {
			const Definition* preview = tool->previewBlock();
			if (!preview || !tool->dragging() || !tool->detached())
				return;
			previewSheets = preview->sheets();
			hint = tool->statusHint();
		});
		TEST_ASSERT(!previewSheets.empty() && !hint.isEmpty());
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_ASSERT(root(window)->sheets() == previewSheets);
		TEST_ASSERT(segment(*root(window), { 20, 10 }, { 20, 13 }) == wire);
		TEST_ASSERT(segment(*root(window), { 18, 10 }, { 20, 10 }) == 0 && segment(*root(window), { 18, 13 }, { 20, 13 }) == 0);
		TEST_ASSERT(pinNets(window) != netsBefore);
	}

	// edit.selectConnection from the select tool: a double click on the wire (2, 12)-(2, 20) selects its connection
	// (up to the junction at (8, 20)), a second one the whole net on the sheet. U (the window's shortcut, and the view's
	// key when the shortcut did not take it) and the wire's context menu select the whole net at once (I-037). No undo
	// step.
	TEST_FUNCTION(selectConnectionBothStages)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		SelectTool* tool = toolOf<SelectTool>(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const Project& project = window.session().context().project;
		const Id wire = segment(*root(window), { 2, 12 }, { 2, 20 });
		TEST_ASSERT(wire != 0);
		const std::vector<Id> connection = connectedSegments(project, *root(window), wire);
		const std::vector<Id> net = sheetNetWires(project, *root(window), wire);
		TEST_ASSERT(connection.size() >= 2 && net.size() > connection.size());

		// Double click, twice.
		doubleClickGrid(view, QPointF(2, 16));
		TEST_ASSERT(sorted(selection(window)) == connection);
		doubleClickGrid(view, QPointF(2, 16));
		TEST_ASSERT(sorted(selection(window)) == net);
		TEST_COMPARE(window.session().undoStack().count(), 0);

		// U: the action has the key and is the window's; the first press through the window's shortcut, the second
		// through the view (no shortcut map in between).
		QAction* action = window.actionHub().action(QStringLiteral("edit.selectConnection"));
		TEST_ASSERT(action != nullptr);
		if (!action)
			return;
		TEST_COMPARE(action->shortcut(), QKeySequence(Qt::Key_U));
		TEST_ASSERT(window.actions().contains(action));
		for (QAction* other : window.actionHub().actions())
			TEST_ASSERT_M(other == action || !other->shortcuts().contains(QKeySequence(Qt::Key_U)), "U clash: " + other->objectName().toStdString());
		clickGrid(view, QPointF(5, 16));	// empty space: nothing selected
		TEST_ASSERT(selection(window).empty());
		TEST_ASSERT(!action->isEnabled() || !window.actionHub().run(QStringLiteral("edit.selectConnection")).ok);
		clickGrid(view, QPointF(2, 16));
		TEST_ASSERT(selection(window) == std::vector<Id>{ wire });
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::Key_U)));
		TEST_ASSERT(sorted(selection(window)) == net);
		clickGrid(view, QPointF(5, 16));
		clickGrid(view, QPointF(2, 16));
		TEST_ASSERT(selection(window) == std::vector<Id>{ wire });
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_U));
		TEST_ASSERT(sorted(selection(window)) == net);
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_U));	// again: still the net
		TEST_ASSERT(sorted(selection(window)) == net);

		// The wire's context menu.
		clickGrid(view, QPointF(5, 16));
		std::unique_ptr<QMenu> menu(tool->contextMenu(view, view.toViewport(QPointF(2, 16))));
		TEST_ASSERT(selection(window) == std::vector<Id>{ wire });
		TEST_COMPARE(menuItems(*menu), (QStringList{ "edit.selectConnection", "view.highlightNet", "-", "edit.delete" }));
		TEST_ASSERT(action->isEnabled());
		action->trigger();
		TEST_ASSERT(sorted(selection(window)) == net);
		TEST_COMPARE(window.session().undoStack().count(), 0);
	}

	// Where two segments end at one point the hit is deterministic: a selected segment first, else the one the mouse
	// approaches along, else the lower id.
	TEST_FUNCTION(hoverTies)
	{
		TEST_START;
		using namespace WireEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		SelectTool* tool = toolOf<SelectTool>(window);
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const Id across = addChain(window, { { 34, 2 }, { 38, 2 }, { 38, 6 } });
		const Id down = segment(*root(window), { 38, 2 }, { 38, 6 });
		TEST_ASSERT(across != 0 && down != 0 && across < down);
		window.session().setSelection({});
		const QPointF corner = view.toViewport(QPointF(38, 2));
		const auto hitAt = [&](const QPointF& offset) {
			const std::optional<WireVertexHit> hit = tool->vertexAt(view, corner + offset);
			return hit && hit->position == QPoint(38, 2) ? hit->wire : Id(0);
		};
		TEST_COMPARE(hitAt(QPointF(-3, 0)), across);	// from the left, along (34, 2)-(38, 2)
		TEST_COMPARE(hitAt(QPointF(0, 3)), down);		// from below, along (38, 2)-(38, 6)
		TEST_COMPARE(hitAt(QPointF(0, 0)), across);		// on the point: the lower id
		TEST_COMPARE(hitAt(QPointF(3, -1)), across);	// away from both: the lower id
		window.session().setSelection({ down });
		TEST_COMPARE(hitAt(QPointF(-3, 0)), down);		// the selected one first

		// The hover mark follows the same rule.
		window.session().setSelection({});
		mouse(view, QEvent::MouseMove, corner + QPointF(0, 3), Qt::NoButton, Qt::NoButton);
		TEST_ASSERT(tool->hoveredVertex().has_value() && tool->hoveredVertex()->wire == down);
	}
};

TEST_INSTANTIATE(TST_wireEditor);
