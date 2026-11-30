// @file TST_pageFrameGui.h
// @brief Page mode in the window (T-136): panning (setOrigin, a middle-button drag, zoom about a far point) keeps
// the view's centre on the paper, a `none` sheet pans freely; the place tool says in the status bar that a part
// outside the frame cannot be placed there, a click there is refused with a status-bar message, inside it places;
// a drag-move stops at the frame and the hint says so. Synthetic input in a ForeignInputGuard, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QStatusBar>

namespace PageFrameGuiTestHelpers
{
	using namespace CircuitSimulator;

	constexpr double kTolerance = 1e-6;
	const QRectF kA3Paper(0, 0, 168, 118.8);	// A3 landscape at 2.5 mm, grid units

	inline QPointF centreOf(const SheetView& view)
	{
		return view.origin() + QPointF(view.width(), view.height()) / (2 * view.pixelsPerGrid());
	}

	inline bool onPaper(const SheetView& view)
	{
		return kA3Paper.adjusted(-kTolerance, -kTolerance, kTolerance, kTolerance).contains(centreOf(view));
	}

	inline void mouse(SheetView& view, QEvent::Type type, const QPointF& viewport, Qt::MouseButton button, Qt::MouseButtons buttons,
					  Qt::KeyboardModifiers modifiers = Qt::NoModifier)
	{
		QMouseEvent event(type, viewport, view.mapToGlobal(viewport), button, buttons, modifiers);
		QApplication::sendEvent(&view, &event);
		QApplication::processEvents();
	}

	inline void moveToGrid(SheetView& view, const QPointF& grid)
	{
		mouse(view, QEvent::MouseMove, view.toViewport(grid), Qt::NoButton, Qt::NoButton);
	}

	inline void clickGrid(SheetView& view, const QPointF& grid)
	{
		moveToGrid(view, grid);
		const QPointF at = view.toViewport(grid);
		mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
	}

	inline const Definition& root(MainWindow& window)
	{
		const CommandContext& context = window.session().context();
		return *context.project.definition(context.project.root);
	}

	// The latch example on an A3-landscape sheet (frame (4, 4) to (164, 114.8)), the whole paper in view.
	inline bool openLatchOnA3(MainWindow& window)
	{
		window.session().setThreaded(false);
		if (!window.openProject(QStringLiteral(":/examples/latch.csim")))
			return false;
		ActionHub& hub = window.actionHub();
		return hub.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(window.session().context().sheet) }, { "format", "A3-landscape" } }).ok
			&& hub.run(QStringLiteral("view.fitPage")).ok;
	}
}

class TST_pageFrameGui : public UnitTest::Test
{
	TEST_CLASS(TST_pageFrameGui)
public:
	TST_pageFrameGui()
		: Test("TST_pageFrameGui")
	{
		ADD_TEST(TST_pageFrameGui::panStaysOnThePaper);
		ADD_TEST(TST_pageFrameGui::placeOutsideRefusedWithHint);
		ADD_TEST(TST_pageFrameGui::dragStopsAtTheFrame);
	}

private:
	// A3: a pan far away, a large middle-button drag and a zoom about a far point all leave the centre on the paper
	// (at its edge); fit and fitPage are unaffected. A `none` sheet pans as far as asked.
	TEST_FUNCTION(panStaysOnThePaper)
	{
		TEST_START;
		using namespace PageFrameGuiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		ProjectSession session;
		session.setThreaded(false);
		SheetView view(9);
		view.resize(600, 400);
		view.setSession(&session);
		addSheetViewCommands(session.registry(), [&view]() { return &view; });
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(view));
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);	// A3 landscape (D-046)
		const Id sheet = session.context().sheet;
		TEST_ASSERT(session.run(QStringLiteral("view.fitPage")).ok);
		TEST_ASSERT(onPaper(view));
		view.setZoom(1.0, QPointF(300, 200));
		TEST_ASSERT(onPaper(view));

		// Far right and down: the centre stops at the paper's bottom-right corner.
		view.setOrigin(QPointF(5000, 5000));
		TEST_ASSERT(onPaper(view));
		TEST_ASSERT(std::abs(centreOf(view).x() - kA3Paper.right()) < kTolerance && std::abs(centreOf(view).y() - kA3Paper.bottom()) < kTolerance);

		// A middle-button drag of many view widths to the right moves the sheet right: the centre stops at the left edge.
		const QPointF from(100, 200);
		mouse(view, QEvent::MouseButtonPress, from, Qt::MiddleButton, Qt::MiddleButton);
		for (int step = 1; step <= 10; ++step)
			mouse(view, QEvent::MouseMove, from + QPointF(step * 500, 0), Qt::NoButton, Qt::MiddleButton);
		mouse(view, QEvent::MouseButtonRelease, from + QPointF(5000, 0), Qt::MiddleButton, Qt::NoButton);
		TEST_ASSERT(onPaper(view));
		TEST_ASSERT(std::abs(centreOf(view).x() - kA3Paper.left()) < kTolerance);

		// Zoom in about a point far off the paper: the centre stays on it.
		view.setOrigin(QPointF(-5000, -5000));
		TEST_ASSERT(onPaper(view));
		view.setZoom(3.0, QPointF(0, 0));
		TEST_ASSERT(onPaper(view));

		// Fit still fits (the content's centre lies on the paper).
		TEST_ASSERT(session.run(QStringLiteral("view.fitPage")).ok);
		const QPointF centre = view.toViewport(kA3Paper.center());
		TEST_ASSERT(std::abs(centre.x() - view.width() / 2.0) < 1 && std::abs(centre.y() - view.height() / 2.0) < 1);

		// `none`: free.
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(sheet) }, { "format", "none" } }).ok);
		view.setOrigin(QPointF(5000, 5000));
		TEST_ASSERT(std::abs(view.origin().x() - 5000) < kTolerance && std::abs(view.origin().y() - 5000) < kTolerance);
	}

	// The place tool over the left margin: the hint says the lamp cannot be placed there, a click is refused (status
	// bar message, nothing placed, no undo step); inside the frame the hint is the normal one and a click places.
	TEST_FUNCTION(placeOutsideRefusedWithHint)
	{
		TEST_START;
		using namespace PageFrameGuiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatchOnA3(window));
		SheetView& view = window.sheetView();
		QLabel* hint = UnitTest::Gui::find<QLabel>("statusBar.hint");
		TEST_ASSERT(hint != nullptr);
		if (!hint)
			return;
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.place"), { { "definition", "Lamp" } }).ok);
		PlaceTool* tool = dynamic_cast<PlaceTool*>(&view.tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		const std::size_t instances = root(window).sheets().front().instances().size();
		const int steps = window.session().undoStack().count();

		moveToGrid(view, QPointF(3, 60));	// on the paper, left of the frame
		TEST_ASSERT(tool->ghostOutside());
		TEST_COMPARE(hint->text(), tool->statusHint());
		TEST_ASSERT_M(hint->text().contains(QStringLiteral("Outside the frame")), hint->text().toStdString());
		clickGrid(view, QPointF(3, 60));
		TEST_COMPARE(root(window).sheets().front().instances().size(), instances);
		TEST_COMPARE(window.session().undoStack().count(), steps);
		const QString message = window.statusBar()->currentMessage();
		TEST_ASSERT_M(message.contains(QStringLiteral("outside the frame")), message.toStdString());

		moveToGrid(view, QPointF(100, 60));
		TEST_ASSERT(!tool->ghostOutside());
		TEST_ASSERT(!hint->text().contains(QStringLiteral("Outside the frame")));
		clickGrid(view, QPointF(100, 60));
		TEST_COMPARE(root(window).sheets().front().instances().size(), instances + 1);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.select")).ok);
	}

	// A lamp dragged far to the right stops with its origin on the frame line x = 164; the hint says the frame
	// stopped it; the release moves it there.
	TEST_FUNCTION(dragStopsAtTheFrame)
	{
		TEST_START;
		using namespace PageFrameGuiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatchOnA3(window));
		SheetView& view = window.sheetView();
		const CommandResult placed = window.actionHub().run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 150 }, { "y", 60 } });
		TEST_ASSERT(placed.ok);
		const Id lamp = Id(placed.data.toULongLong());
		QLabel* hint = UnitTest::Gui::find<QLabel>("statusBar.hint");
		TEST_ASSERT(hint != nullptr);
		if (!hint)
			return;

		const QPointF from = view.toViewport(QPointF(150, 60));
		mouse(view, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
		const QPointF to = view.toViewport(QPointF(166, 60));	// right margin, on the paper
		mouse(view, QEvent::MouseMove, (from + to) / 2, Qt::NoButton, Qt::LeftButton);
		mouse(view, QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
		const SelectTool* tool = dynamic_cast<const SelectTool*>(&view.tool());
		TEST_ASSERT(tool != nullptr);
		if (tool)
			TEST_COMPARE(tool->dragOffset(), QPoint(14, 0));
		TEST_ASSERT_M(hint->text().contains(QStringLiteral("Stopped at the frame")), hint->text().toStdString());
		mouse(view, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
		TEST_COMPARE(root(window).instance(lamp)->position, QPoint(164, 60));
	}
};

TEST_INSTANTIATE(TST_pageFrameGui);
