// @file TST_netHighlight.h
// @brief The net highlight (T-132): H over a wire, pin or label (or H, then a click on one) highlights its whole net
// on the sheet in the view's overlay: all its wire segments, its pins and the labels joined by name (page references
// too); other nets stay plain and the selection is untouched. Esc and the next click clear it, so do a document change
// and the simulation start; it works while simulating. The wire's context menu offers it. MainWindow with the latch
// example plus labels, unthreaded; real key routing for the keys, synthetic mouse input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QMouseEvent>
#include <algorithm>
#include <memory>

namespace NetHighlightTestHelpers
{
	using namespace CircuitSimulator;
	using KeyRoutingTestHelpers::realKeyClick;

	constexpr Id kTopRail = 39;		// (8, 4)-(18, 4), the top rail
	constexpr Id kTopRailEnd = 41;	// (24, 4)-(30, 4), the same net
	constexpr Id kBottomRail = 42;	// (8, 20)-(18, 20), another net
	constexpr Id kCoil = 8;			// K1; its upper pin at (8, 15) is on the wires (8, 14)-(8, 15) and (8, 14)-(12, 14)
	const QPointF kEmpty(36, 12);	// nothing there

	inline void mouse(SheetView& view, QEvent::Type type, const QPointF& grid, Qt::MouseButton button, Qt::MouseButtons buttons)
	{
		const QPointF position = view.toViewport(grid);
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, Qt::NoModifier);
		QApplication::sendEvent(&view, &event);
		QApplication::processEvents();
	}

	inline void moveTo(SheetView& view, const QPointF& grid)
	{
		mouse(view, QEvent::MouseMove, grid, Qt::NoButton, Qt::NoButton);
	}

	inline void clickAt(SheetView& view, const QPointF& grid)
	{
		moveTo(view, grid);
		mouse(view, QEvent::MouseButtonPress, grid, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, grid, Qt::LeftButton, Qt::NoButton);
	}

	inline const Definition& root(MainWindow& window)
	{
		const CommandContext& context = window.session().context();
		return *context.project.definition(context.project.root);
	}

	inline bool contains(const std::vector<Id>& ids, Id id)
	{
		return std::find(ids.begin(), ids.end(), id) != ids.end();
	}

	struct Fixture
	{
		Id railLabel = 0;	// net label X on the top rail at (5, 4)
		Id farWire = 0;		// (40, 4)-(44, 4)
		Id farLabel = 0;	// page reference X at (44, 4)
		Id otherLabel = 0;	// net label Y on the bottom rail at (5, 20)
	};

	// The latch, unthreaded, with the labels of Fixture; the view fitted to it.
	inline std::optional<Fixture> openFixture(MainWindow& window)
	{
		ProjectSession& session = window.session();
		session.setThreaded(false);
		if (!window.openProject(QStringLiteral(":/examples/latch.csim")))
			return std::nullopt;
		Fixture fixture;
		const auto label = [&session](const char* name, const char* kind, int x, int y) {
			return session.run(QStringLiteral("edit.placeLabel"), { { "name", name }, { "kind", kind }, { "x", x }, { "y", y } }).data.toULongLong();
		};
		fixture.railLabel = label("X", "net", 5, 4);
		fixture.farWire = session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 40, 4 }, QVariantList{ 44, 4 } } } }).data.toULongLong();
		fixture.farLabel = label("X", "pageReference", 44, 4);
		fixture.otherLabel = label("Y", "net", 5, 20);
		if (!fixture.railLabel || !fixture.farWire || !fixture.farLabel || !fixture.otherLabel)
			return std::nullopt;
		window.sheetView().fit();
		QApplication::processEvents();
		return fixture;
	}

	// The colour 2 px below the middle of the horizontal wire from `a` to `b` (inside the highlight's pen, beside the
	// wire's own line), in device pixels of `image`.
	inline QColor besideWire(const SheetView& view, const QImage& image, const QPointF& a, const QPointF& b)
	{
		const QPointF at = view.toViewport((a + b) / 2) + QPointF(0, 2);
		const qreal ratio = image.devicePixelRatio();
		return image.pixelColor((at * ratio).toPoint());
	}

	// How far `colour` leans to orange (red over blue).
	inline int orange(const QColor& colour)
	{
		return colour.red() - colour.blue();
	}
}

class TST_netHighlight : public UnitTest::Test
{
	TEST_CLASS(TST_netHighlight)
public:
	TST_netHighlight()
		: Test("TST_netHighlight")
	{
		ADD_TEST(TST_netHighlight::keyThenClickHighlightsTheNet);
		ADD_TEST(TST_netHighlight::keyOverPinOrLabel);
		ADD_TEST(TST_netHighlight::escAndNextClickClear);
		ADD_TEST(TST_netHighlight::documentAndModeChangesClear);
		ADD_TEST(TST_netHighlight::contextMenu);
	}

private:
	// H with the mouse on empty space arms picking; a click on the top rail highlights its net: every segment of it,
	// the coil's and the source's pins on it, the label X on it and the far page reference X with its wire. The
	// bottom rail, its label Y and the selection stay as they were. The overlay draws it in the highlight colour.
	TEST_FUNCTION(keyThenClickHighlightsTheNet)
	{
		TEST_START;
		using namespace NetHighlightTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		const std::optional<Fixture> fixture = openFixture(window);
		TEST_ASSERT(fixture.has_value());
		SheetView& view = window.sheetView();
		const CommandInfo* info = window.session().registry().info(QStringLiteral("view.highlightNet"));
		TEST_ASSERT(info && info->defaultShortcut == QKeySequence(Qt::Key_H));
		TEST_ASSERT((info->flags & CommandFlag::EditMode) && (info->flags & CommandFlag::SimulationMode) && !(info->flags & CommandFlag::ChangesDocument));

		moveTo(view, kEmpty);
		const QImage before = view.grab().toImage();
		TEST_ASSERT(realKeyClick(window, view, Qt::Key_H));	// the window's shortcut
		TEST_ASSERT(view.netHighlightArmed());
		TEST_ASSERT(view.netHighlight() == nullptr);
		const std::size_t steps = std::size_t(window.session().undoStack().count());

		clickAt(view, QPointF(13, 4));
		TEST_ASSERT(!view.netHighlightArmed());
		const SheetNet* net = view.netHighlight();
		TEST_ASSERT(net != nullptr);
		TEST_ASSERT(window.session().context().selection.empty());	// the picking click selects nothing
		TEST_COMPARE(std::size_t(window.session().undoStack().count()), steps);

		for (Id wire : { Id(20), Id(21), Id(24), Id(30), Id(33), Id(36), kTopRail, Id(40), kTopRailEnd, fixture->farWire })
			TEST_ASSERT_M(contains(net->wires, wire), "wire " + std::to_string(wire));
		for (Id wire : { kBottomRail, Id(22), Id(23), Id(29), Id(43), Id(44), Id(27), Id(28) })
			TEST_ASSERT_M(!contains(net->wires, wire), "not wire " + std::to_string(wire));
		TEST_ASSERT(net->labels == (std::vector<Id>{ fixture->railLabel, fixture->farLabel }));
		TEST_ASSERT(net->pins.size() >= 4);	// the source's + and the upper pins of S1, K1's contact and the lamps
		for (const PinRef& pin : net->pins)
			TEST_ASSERT(root(window).instance(pin.instance) != nullptr);
		// The same as the headless net of the rail.
		const SheetNet expected = sheetNet(window.session().context().project, root(window), kTopRail);
		TEST_ASSERT(net->wires == expected.wires && net->pins == expected.pins && net->labels == expected.labels);

		// Pixels: beside the top rail's far segment the highlight colour shows; the bottom rail is unchanged.
		const QImage after = view.grab().toImage();
		const QColor highlighted = besideWire(view, after, QPointF(24, 4), QPointF(30, 4));
		TEST_ASSERT_M(orange(highlighted) > orange(besideWire(view, before, QPointF(24, 4), QPointF(30, 4))) + 60,
					  "highlight colour " + highlighted.name().toStdString());
		TEST_ASSERT(besideWire(view, after, QPointF(24, 20), QPointF(30, 20)) == besideWire(view, before, QPointF(24, 20), QPointF(30, 20)));
	}

	// H acts on what is under the mouse at once: a pin (K1's upper pin) highlights the net of the wires on it; the
	// far page reference highlights the top rail's net.
	TEST_FUNCTION(keyOverPinOrLabel)
	{
		TEST_START;
		using namespace NetHighlightTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		const std::optional<Fixture> fixture = openFixture(window);
		TEST_ASSERT(fixture.has_value());
		SheetView& view = window.sheetView();

		moveTo(view, QPointF(8, 15));
		TEST_ASSERT(realKeyClick(window, view, Qt::Key_H));
		TEST_ASSERT(!view.netHighlightArmed());
		const SheetNet* pin = view.netHighlight();
		TEST_ASSERT(pin != nullptr);
		TEST_ASSERT(std::any_of(pin->pins.begin(), pin->pins.end(), [](const PinRef& ref) { return ref.instance == kCoil; }));
		TEST_ASSERT(contains(pin->wires, 27) && contains(pin->wires, 28));
		TEST_ASSERT(!contains(pin->wires, kTopRail) && !contains(pin->wires, kBottomRail));
		TEST_ASSERT(pin->labels.empty());

		const Label* pageReference = root(window).label(fixture->farLabel);
		TEST_ASSERT(pageReference != nullptr);
		moveTo(view, labelBounds(*pageReference).center());
		TEST_ASSERT(realKeyClick(window, view, Qt::Key_H));
		const SheetNet* label = view.netHighlight();
		TEST_ASSERT(label != nullptr && contains(label->wires, kTopRail) && contains(label->labels, fixture->railLabel));

		// H on empty space arms picking; H again cancels it.
		moveTo(view, kEmpty);
		TEST_ASSERT(realKeyClick(window, view, Qt::Key_H));
		TEST_ASSERT(view.netHighlightArmed() && view.netHighlight() == nullptr);
		TEST_ASSERT(realKeyClick(window, view, Qt::Key_H));
		TEST_ASSERT(!view.netHighlightArmed() && view.netHighlight() == nullptr);
	}

	// Esc clears the highlight and nothing else (the selection stays); the next click clears it and does what it
	// always does (on empty space: the selection goes). Esc also ends picking.
	TEST_FUNCTION(escAndNextClickClear)
	{
		TEST_START;
		using namespace NetHighlightTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openFixture(window).has_value());
		SheetView& view = window.sheetView();

		clickAt(view, QPointF(13, 20));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kBottomRail });
		moveTo(view, QPointF(13, 4));
		TEST_ASSERT(realKeyClick(window, view, Qt::Key_H));
		TEST_ASSERT(view.netHighlight() != nullptr && contains(view.netHighlight()->wires, kTopRail));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kBottomRail });	// a highlight, not a selection

		TEST_ASSERT(!realKeyClick(window, view, Qt::Key_Escape));
		TEST_ASSERT(view.netHighlight() == nullptr);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kBottomRail });

		TEST_ASSERT(realKeyClick(window, view, Qt::Key_H));
		TEST_ASSERT(view.netHighlight() != nullptr);
		clickAt(view, kEmpty);
		TEST_ASSERT(view.netHighlight() == nullptr);
		TEST_ASSERT(window.session().context().selection.empty());

		TEST_ASSERT(realKeyClick(window, view, Qt::Key_H));
		TEST_ASSERT(view.netHighlightArmed());
		TEST_ASSERT(!realKeyClick(window, view, Qt::Key_Escape));
		TEST_ASSERT(!view.netHighlightArmed());
		clickAt(view, QPointF(13, 4));	// no longer picks: an ordinary click selects the segment
		TEST_ASSERT(view.netHighlight() == nullptr);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kTopRail });
	}

	// A document change and the simulation's start clear it; while simulating H works too, and the stop clears it.
	TEST_FUNCTION(documentAndModeChangesClear)
	{
		TEST_START;
		using namespace NetHighlightTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openFixture(window).has_value());
		SheetView& view = window.sheetView();
		ActionHub& hub = window.actionHub();

		TEST_ASSERT(hub.run(QStringLiteral("view.highlightNet"), { { "element", qulonglong(kTopRail) } }).ok);
		TEST_ASSERT(view.netHighlight() != nullptr);
		TEST_ASSERT(hub.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QVariantList{ 40, 30 }, QVariantList{ 44, 30 } } } }).ok);
		TEST_ASSERT(view.netHighlight() == nullptr);

		TEST_ASSERT(hub.run(QStringLiteral("view.highlightNet"), { { "element", qulonglong(kTopRail) } }).ok);
		TEST_ASSERT(hub.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(window.session().context().simulating());
		TEST_ASSERT(view.netHighlight() == nullptr);

		moveTo(view, QPointF(13, 20));
		TEST_ASSERT(realKeyClick(window, view, Qt::Key_H));
		TEST_ASSERT(view.netHighlight() != nullptr && contains(view.netHighlight()->wires, kBottomRail));
		TEST_ASSERT(hub.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(view.netHighlight() == nullptr);

		// An element that is no wire or label of the sheet is refused.
		TEST_ASSERT(!window.session().run(QStringLiteral("view.highlightNet"), { { "element", qulonglong(kCoil) } }).ok);
		TEST_ASSERT(view.netHighlight() == nullptr);
	}

	// The wire's context menu offers Highlight Net: the net of the wire right-clicked. Without the mouse over the view
	// (a popup menu may take it away; here: before any mouse event) H takes the first selected wire or label.
	TEST_FUNCTION(contextMenu)
	{
		TEST_START;
		using namespace NetHighlightTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		{
			MainWindow window;
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			TEST_ASSERT(openFixture(window).has_value());
			SheetView& view = window.sheetView();
			TEST_ASSERT(!view.pointer().has_value());
			window.session().setSelection({ kTopRailEnd });
			TEST_ASSERT(window.actionHub().run(QStringLiteral("view.highlightNet")).ok);
			TEST_ASSERT(view.netHighlight() != nullptr && contains(view.netHighlight()->wires, kTopRail));
			TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kTopRailEnd });
		}

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openFixture(window).has_value());
		SheetView& view = window.sheetView();
		SelectTool* tool = dynamic_cast<SelectTool*>(&view.tool());
		TEST_ASSERT(tool != nullptr);
		moveTo(view, QPointF(27, 4));
		std::unique_ptr<QMenu> menu(tool->contextMenu(view, view.toViewport(QPointF(27, 4))));
		QAction* highlight = nullptr;
		for (QAction* action : menu->actions())
			if (action->objectName() == QLatin1String("view.highlightNet"))
				highlight = action;
		TEST_ASSERT(highlight != nullptr && highlight->isEnabled());
		highlight->trigger();
		QApplication::processEvents();
		TEST_ASSERT(view.netHighlight() != nullptr && contains(view.netHighlight()->wires, kTopRail));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kTopRailEnd });
	}
};

TEST_INSTANTIATE(TST_netHighlight);
