// @file TST_paritySimulation.h
// @brief Web-app parity, simulation side (T-058; design-planning "Web-app parity baseline"): the legend's net
// colours, the timer progress bar, the star-delta sequence with the Y / delta display, the direction of rotation, the turning motor arc,
// the live values in words, the status bar naming a warning, the overvoltage and phase-loss warnings, PE green / yellow and the phase colours with their sine brightness in
// AC slow motion. MainWindow, unthreaded: sim.advance drives the simulation time; the drawn sheet is probed by
// pixel in grid units (ParityHelpers.h). No sleeps.
//
// Gap tests document web-app behaviour the desktop app lacks so far. They fail today and are registered only when
// the environment variable CS_PARITY_GAPS is set; each names its web-app reference. None is open: I-005, I-006 and
// I-007 closed the last ones (motorArcTurns, statusBarNamesWarning, directionInWords).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/ExampleHelpers.h"
#include "tests/ParityHelpers.h"
#include "tests/TST_messagesPanel.h"
#include "tests/TST_propertiesPanel.h"
#include "ForeignInputGuard.h"
#include <QAbstractButton>
#include <QComboBox>
#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QStatusBar>
#include <QToolButton>
#include <algorithm>
#include <cmath>

namespace ParitySimulationTestHelpers
{
	using namespace CircuitSimulator;
	using namespace ParityTestHelpers;

	const QString kLatch = QStringLiteral(":/examples/latch.csim");
	// The web-app layout of the star-delta circuit (no Q0); the ids and points below are those of that layout. The
	// example itself (with the motor protection switch Q0, the power circuit 12 lower) is used by starDeltaSequence.
	const QString kStarDelta = QStringLiteral(CS_FIXTURES_DIR "/stardelta-webapp.csim");

	// Latch example ids.
	constexpr Id kLatchTimer = 15;
	constexpr Id kLatchLamp = 18;
	// Star-delta example ids.
	constexpr Id kMotor = 8;
	constexpr Id kWireL1ToK1 = 33;	// (8,6)-(8,18)
	constexpr Id kWireL2ToK1 = 34;	// (10,8)-(10,18)
	constexpr Id kWireL3ToK1 = 35;	// (12,10)-(12,18)
	const QPointF kMotorCentre(10, 34);
	const QPointF kExampleMotorCentre(10, 46);	// in the example (stardelta.csim)
	constexpr double kPi = 3.14159265358979323846;

	// Presses and releases the part `notation` with the mouse, `hold` seconds apart; the view shows everything.
	inline bool pushButton(MainWindow& window, const QString& notation, double hold = 0.1)
	{
		SheetView& view = window.sheetView();
		view.fit();
		QApplication::processEvents();
		const std::optional<QPointF> at = view.viewportPosition(notation);
		if (!at)
			return false;
		press(view, *at);
		const bool held = advance(window.session(), hold);
		release(view, *at);
		return held;
	}

	// Simulation time of the latest frame.
	inline double now(MainWindow& window)
	{
		const std::shared_ptr<const Frame>& frame = window.sheetView().frame();
		return frame ? frame->time : -1;
	}

	// The window's Y or delta glyph next to the star-delta motor (label colour), as a mask.
	inline QImage modeGlyph(MainWindow& window, const QPointF& motorCentre = kMotorCentre)
	{
		SheetView& view = window.sheetView();
		showArea(view, QRectF(motorCentre - QPointF(5, 5), QSizeF(10, 10)));
		const QImage image = shot(view);
		// Right of the corner lead at x 2 (motor revision 6: the leads start straight from the terminals).
		return mask(view, image, QRectF(motorCentre + QPointF(2.12, -1.7), QSizeF(0.63, 0.85)), themeOf(view).label, 40);
	}

	inline int ones(const QImage& mask)
	{
		int found = 0;
		for (int y = 0; y < mask.height(); ++y)
			for (int x = 0; x < mask.width(); ++x)
				found += mask.pixelIndex(x, y);
		return found;
	}

	// Pixels of `warn` where the warning sign goes: the top-right corner of the instance's box.
	inline int warningSign(MainWindow& window, Id instance)
	{
		SheetView& view = window.sheetView();
		const QRectF box = boxOf(window, instance);
		showArea(view, box.adjusted(-2, -2, 2, 2));
		const QImage image = shot(view);
		return count(view, image, QRectF(box.right() - 0.7, box.top() - 0.5, 1.0, 1.0), themeOf(view).warn, 40);
	}

	// The label of a live value in the Properties panel, once it shows `text` (nullptr when it does not).
	inline QLabel* liveShows(const QString& name, const QString& text)
	{
		QLabel* label = nullptr;
		UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			label = UnitTest::Gui::find<QLabel>(name);
			return label && label->text() == text;
		});
		return label && label->text() == text ? label : nullptr;
	}

	// The timer's live text: elapsed of a 3 s preset and the output, in the UI locale (PropertiesPanel).
	inline QString timerText(double elapsed, bool output)
	{
		return QLocale().toString(elapsed, 'f', 1) + (output ? QStringLiteral(" / 3 s · output ON") : QStringLiteral(" / 3 s · output off"));
	}

	inline bool showProperties(MainWindow& window)
	{
		const bool ok = window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok;
		QApplication::processEvents();
		return ok;
	}

	// Removes wires with the select tool: a click on the first, Ctrl+click on the others, then the Delete key.
	inline bool deleteWires(MainWindow& window, const std::vector<std::pair<Id, QPointF>>& wires)
	{
		SheetView& view = window.sheetView();
		showArea(view, QRectF(2, 4, 26, 20));
		bool first = true;
		for (const auto& [wire, at] : wires)
		{
			const QPointF point = view.toViewport(at);
			if (view.elementAt(point) != wire)
				return false;
			click(view, point, first ? Qt::NoModifier : Qt::ControlModifier);
			first = false;
		}
		std::vector<Id> expected;
		for (const auto& wire : wires)
			expected.push_back(wire.first);
		std::vector<Id> selection = window.session().context().selection;
		std::sort(selection.begin(), selection.end());
		std::sort(expected.begin(), expected.end());
		if (selection != expected)
			return false;
		key(window, QKeySequence(Qt::Key_Delete));
		const Definition* block = rootBlock(window);
		for (const Wire& left : block->sheets().front().wires())
			for (const auto& wire : wires)
				if (left.id() == wire.first)
					return false;
		return true;
	}

	// Mean angle (degrees, screen: clockwise from +x) of the `ink` pixels on the ring of the motor's rotation arc,
	// leaving out the leads (every 45 degrees but 180). nullopt when there are too few.
	inline std::optional<double> arcAngle(MainWindow& window)
	{
		SheetView& view = window.sheetView();
		showArea(view, QRectF(kMotorCentre - QPointF(3, 3), QSizeF(6, 6)));
		const QImage image = shot(view);
		const Theme& theme = themeOf(view);
		const double ratio = image.devicePixelRatio();
		const QPointF centre = view.toViewport(kMotorCentre) * ratio;
		const double grid = view.pixelsPerGrid() * ratio;
		double sx = 0;
		double sy = 0;
		int found = 0;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
			{
				const double dx = x + 0.5 - centre.x();
				const double dy = y + 0.5 - centre.y();
				const double r = std::hypot(dx, dy) / grid;
				if (r < 1.4 || r > 1.6 || distance(image.pixelColor(x, y), theme.ink) > 40)
					continue;
				const double angle = std::atan2(dy, dx) * 180 / kPi;
				const double lead = std::fmod(angle + 360 + 22.5, 45.0) - 22.5;	// distance to the nearest multiple of 45
				if (std::abs(lead) < 12 && std::abs(std::abs(angle) - 180) > 12)
					continue;
				sx += dx / std::hypot(dx, dy);
				sy += dy / std::hypot(dx, dy);
				++found;
			}
		if (found < 10)
			return std::nullopt;
		return std::atan2(sy, sx) * 180 / kPi;
	}
}

class TST_paritySimulation : public UnitTest::Test
{
	TEST_CLASS(TST_paritySimulation)
public:
	TST_paritySimulation()
		: Test("TST_paritySimulation")
	{
		ADD_TEST(TST_paritySimulation::legendShowsNetColours);
		ADD_TEST(TST_paritySimulation::timerProgressBar);
		ADD_TEST(TST_paritySimulation::starDeltaSequence);
		ADD_TEST(TST_paritySimulation::rotationDirectionReversed);
		ADD_TEST(TST_paritySimulation::overvoltageWarning);
		ADD_TEST(TST_paritySimulation::phaseLossWarning);
		ADD_TEST(TST_paritySimulation::peAndPhaseColours);
		ADD_TEST(TST_paritySimulation::acSlowMotion);
		ADD_TEST(TST_paritySimulation::motorArcTurns);
		ADD_TEST(TST_paritySimulation::statusBarNamesWarning);
		ADD_TEST(TST_paritySimulation::directionInWords);
	}

private:
	// Web app buildLegend(): while simulating, L1, L2, L3, N, PE (green / yellow), DC + and DC 0 V (M) with their
	// colours; the ribbon button switches it. (Shown only while simulating, the actions and the key:
	// TST_sheetOverlays.)
	TEST_FUNCTION(legendShowsNetColours)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kStarDelta));
		SheetView& view = window.sheetView();
		const Theme& theme = themeOf(view);
		const auto legendCount = [&view](const QColor& colour) {
			const QImage image = shot(view);
			const double ratio = image.devicePixelRatio();
			const QRectF box = legendRect(QRectF(view.rect()));
			const QRect inner = QRectF(box.topLeft() * ratio, box.bottomRight() * ratio).toRect().adjusted(2, 2, -2, -2).intersected(image.rect());
			int found = 0;
			for (int y = inner.top(); y <= inner.bottom(); ++y)
				for (int x = inner.left(); x <= inner.right(); ++x)
					found += distance(image.pixelColor(x, y), colour) <= 6 ? 1 : 0;
			return found;
		};
		TEST_ASSERT(!view.legendVisible());

		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(advance(window.session(), 0.05));
		TEST_ASSERT(view.legendVisible());
		const struct
		{
			const char* name;
			QColor colour;
		} entries[] = { { "L1", theme.l1 }, { "L2", theme.l2 }, { "L3", theme.l3 },	 { "N", theme.n },
						{ "PE green", theme.peG }, { "PE yellow", theme.peY }, { "DC +", theme.plus }, { "M", theme.m } };
		for (const auto& entry : entries)
			TEST_ASSERT_M(legendCount(entry.colour) >= 6, std::string("legend swatch ") + entry.name);

		// The ribbon button of the Simulation tab switches it off and on.
		QAbstractButton* button = UnitTest::Gui::find<QAbstractButton>("ribbon.simulation.view.toggleLegend");
		TEST_ASSERT(button != nullptr);
		if (!button)
			return;
		const auto legendArea = [&view]() {
			const QImage image = shot(view);
			const double ratio = image.devicePixelRatio();
			const QRectF box = legendRect(QRectF(view.rect()));
			return image.copy(QRectF(box.topLeft() * ratio, box.bottomRight() * ratio).toRect());
		};
		const QImage shown = legendArea();
		TEST_ASSERT(UnitTest::Gui::click(button));
		TEST_ASSERT(!view.legendVisible());
		TEST_ASSERT(legendArea() != shown);	// the sheet shows through again
		TEST_ASSERT(UnitTest::Gui::click(button));
		TEST_ASSERT(view.legendVisible());
		TEST_ASSERT(legendCount(theme.l1) >= 6);
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(!view.legendVisible());
	}

	// Web app drawSymbol(): an on-delay timer fills its coil from the left in the warning colour with the elapsed
	// share of its preset (acc / preset); the Properties panel shows the value live.
	TEST_FUNCTION(timerProgressBar)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kLatch));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		TEST_ASSERT(showProperties(window));
		// Inside T1's coil at (24, 15), right of the side box with its cross (timer revision 2): the bar fills from the
		// coil's left edge (x -0.8) to -0.8 + 1.6 * progress, this region spans -0.35 .. 0.75.
		const QRectF bar(QPointF(23.65, 14.55), QSizeF(1.1, 0.9));
		const auto share = [](double progress) { return std::clamp((1.6 * progress - 0.45) / 1.1, 0.0, 1.0); };
		const auto barPixels = [&]() {
			showArea(view, QRectF(20, 11, 8, 8));
			const QImage image = shot(view);
			return count(view, image, bar, themeOf(view).warn, 40);
		};

		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(advance(session, 0.05));
		view.fit();
		TEST_ASSERT(clickInstance(view, kLatchTimer));	// selects it (no mouse action): the live values
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ kLatchTimer });
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.progress"), QStringLiteral("0")) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.timer"), timerText(0, false)) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.state"), QStringLiteral("off")) != nullptr);
		TEST_COMPARE(barPixels(), 0);

		// S2 starts K1, K1 starts the timer.
		TEST_ASSERT(pushButton(window, QStringLiteral("S2")));
		TEST_ASSERT(advance(session, 0.85));
		const double early = signal(session, QStringLiteral("T1.progress")).toDouble();
		TEST_ASSERT_M(early > 0.2 && early < 0.4, "progress " + std::to_string(early));
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.progress"), valueText(early)) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.timer"), timerText(early * 3, false)) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.state"), QStringLiteral("energised")) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.voltage"), QStringLiteral("24 V across")) != nullptr);
		const int earlyPixels = barPixels();
		TEST_ASSERT(advance(session, 1.0));
		const double later = signal(session, QStringLiteral("T1.progress")).toDouble();
		TEST_ASSERT(later > early + 0.25);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.progress"), valueText(later)) != nullptr);
		const int laterPixels = barPixels();
		// The bar grows with the share.
		TEST_ASSERT_M(laterPixels > earlyPixels, std::to_string(earlyPixels) + " -> " + std::to_string(laterPixels));
		TEST_ASSERT(!flag(session, QStringLiteral("T1.output")));

		// Done: the output switches H1.
		TEST_ASSERT(advance(session, 1.5));
		TEST_ASSERT(flag(session, QStringLiteral("T1.output")));
		TEST_ASSERT(flag(session, QStringLiteral("H1.on")));
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.timer"), timerText(3, true)) != nullptr);
		// The full bar: the earlier counts are the share of the progress values.
		const int fullPixels = barPixels();
		TEST_ASSERT(fullPixels >= laterPixels);
		if (fullPixels > 0)
		{
			TEST_COMPARE_F(double(earlyPixels) / fullPixels, share(early), 0.15);
			TEST_COMPARE_F(double(laterPixels) / fullPixels, share(later), 0.15);
		}
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
	}

	// The star-delta example through the GUI: the example button, the start button, Q0 and S1 with the mouse. The motor
	// runs in star (Y next to it, as the web app's "M1 · Y"), clockwise, then after the timer in delta (delta); S0
	// stops everything. No warnings on the way.
	TEST_FUNCTION(starDeltaSequence)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		window.session().setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("stardelta")));	// File > Open Example
		ProjectSession& session = window.session();
		TEST_ASSERT(rootBlock(window) && rootBlock(window)->instance(kMotor));
		TEST_ASSERT(showProperties(window));
		TEST_COMPARE(ones(modeGlyph(window, kExampleMotorCentre)), 0);	// edit mode: no Y, no delta

		TEST_ASSERT(selectRibbonTab(QStringLiteral("ribbon.tab.simulation")));
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QToolButton>("ribbon.sim.start")));
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(advance(session, 0.05));
		TEST_ASSERT(!flag(session, QStringLiteral("M1.on")));
		TEST_COMPARE(ones(modeGlyph(window, kExampleMotorCentre)), 0);

		// Q0 (motor protection switch) on with the mouse: the toggle closes on the press.
		TEST_ASSERT(pushButton(window, QStringLiteral("Q0")));
		TEST_ASSERT(flag(session, QStringLiteral("Q0.closed")));
		TEST_ASSERT(!flag(session, QStringLiteral("M1.on")));

		// S1: K1 and K2 (star), the motor runs in star, clockwise.
		TEST_ASSERT(pushButton(window, QStringLiteral("S1")));
		TEST_ASSERT(advance(session, 0.15));
		TEST_ASSERT(flag(session, QStringLiteral("K1.output")));
		TEST_ASSERT(flag(session, QStringLiteral("K2.output")));
		TEST_ASSERT(!flag(session, QStringLiteral("K3.output")));
		TEST_ASSERT(flag(session, QStringLiteral("M1.on")));
		TEST_COMPARE(signal(session, QStringLiteral("M1.mode")).toString(), QString("star"));
		TEST_COMPARE(signal(session, QStringLiteral("M1.speed")).toDouble(), 1.0);
		const QImage star = modeGlyph(window, kExampleMotorCentre);
		TEST_ASSERT_M(ones(star) > 10, "Y beside the motor");
		window.sheetView().fit();
		TEST_ASSERT(clickInstance(window.sheetView(), kMotor));
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.mode"), QStringLiteral("star")) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.speed"), QStringLiteral("1")) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.on"), QStringLiteral("true")) != nullptr);

		// Still star just before the timer, delta after it (3 s from K1).
		TEST_ASSERT(advance(session, 2.7));
		TEST_COMPARE(signal(session, QStringLiteral("M1.mode")).toString(), QString("star"));
		TEST_ASSERT(advance(session, 0.4));
		TEST_ASSERT(flag(session, QStringLiteral("T1.output")));
		TEST_ASSERT(!flag(session, QStringLiteral("K2.output")));
		TEST_ASSERT(flag(session, QStringLiteral("K3.output")));
		TEST_ASSERT(flag(session, QStringLiteral("M1.on")));
		TEST_COMPARE(signal(session, QStringLiteral("M1.mode")).toString(), QString("delta"));
		TEST_COMPARE(signal(session, QStringLiteral("M1.speed")).toDouble(), 1.0);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.mode"), QStringLiteral("delta")) != nullptr);
		const QImage delta = modeGlyph(window, kExampleMotorCentre);
		TEST_ASSERT_M(ones(delta) > 10, "delta beside the motor");
		TEST_ASSERT_M(delta != star, "the glyph changed from Y to delta");

		// No warning on the way (the switch-over included), none drawn.
		TEST_ASSERT(MessagesPanelTestHelpers::rowOf(QStringLiteral("runtime.phaseMissing")) < 0);
		TEST_ASSERT(MessagesPanelTestHelpers::rowOf(QStringLiteral("runtime.overvoltage")) < 0);
		TEST_ASSERT(!window.status().shortCircuit());
		TEST_COMPARE(warningSign(window, kMotor), 0);

		// S0 stops it all.
		TEST_ASSERT(pushButton(window, QStringLiteral("S0")));
		TEST_ASSERT(advance(session, 0.1));
		for (const char* off : { "K1.output", "K2.output", "K3.output", "T1.output", "M1.on" })
			TEST_ASSERT_M(!flag(session, QString::fromLatin1(off)), std::string(off) + " off");
		TEST_COMPARE(ones(modeGlyph(window, kExampleMotorCentre)), 0);
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QToolButton>("ribbon.sim.stop")));
		TEST_ASSERT(!session.context().simulating());
	}

	// Web app step(): the direction follows the phase sequence. L1 and L2 swapped at K1 through the GUI (the two
	// wires deleted, two new ones drawn): the motor turns counter-clockwise (speed -1), in the Properties panel too.
	TEST_FUNCTION(rotationDirectionReversed)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kStarDelta));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		TEST_ASSERT(deleteWires(window, { { kWireL1ToK1, QPointF(8, 16.5) }, { kWireL2ToK1, QPointF(10, 16.5) } }));

		// K1's first pole from L2 (8,8), its second from L1 (10,6): ends inside the rails join them, crossings do not.
		// The click on the rail completes each wire (T-093).
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_W)));
		TEST_ASSERT(dynamic_cast<WireTool*>(&view.tool()) != nullptr);
		for (const auto& [from, to] : { std::pair{ QPoint(8, 18), QPoint(8, 8) }, std::pair{ QPoint(10, 18), QPoint(10, 6) } })
		{
			clickGrid(view, QPointF(from));
			clickGrid(view, QPointF(to));
		}
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		TEST_COMPARE(session.undoStack().count(), 3);	// one delete, two wires

		TEST_ASSERT(showProperties(window));
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(advance(session, 0.05));
		TEST_ASSERT(pushButton(window, QStringLiteral("S1")));
		TEST_ASSERT(advance(session, 0.15));
		TEST_ASSERT(flag(session, QStringLiteral("M1.on")));
		TEST_COMPARE(signal(session, QStringLiteral("M1.mode")).toString(), QString("star"));
		TEST_COMPARE(signal(session, QStringLiteral("M1.speed")).toDouble(), -1.0);
		view.fit();
		TEST_ASSERT(clickInstance(view, kMotor));
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.speed"), QStringLiteral("-1")) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.state"), QStringLiteral("running in star (Y), counter-clockwise")) != nullptr);
		TEST_ASSERT(MessagesPanelTestHelpers::rowOf(QStringLiteral("runtime.phaseMissing")) < 0);
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
	}

	// Web app step(): a load on above 1.25 x its rated voltage warns ("overvoltage: 24 V on a 12 V part") with a
	// warning sign at the part. H1 rated 12 V in the Properties panel, lit from 24 V.
	TEST_FUNCTION(overvoltageWarning)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kLatch));
		ProjectSession& session = window.session();
		TEST_ASSERT(showProperties(window));
		window.sheetView().fit();
		TEST_ASSERT(clickInstance(window.sheetView(), kLatchLamp));
		QComboBox* voltage = PropertiesPanelTestHelpers::waitFind<QComboBox>(QStringLiteral("properties.parameter.ratedVoltage"));
		TEST_ASSERT(voltage != nullptr && voltage->isEditable());
		if (!voltage)
			return;
		TEST_ASSERT(PropertiesPanelTestHelpers::enter(voltage->lineEdit(), QStringLiteral("12")));
		const std::optional<ParameterValue> rated = PropertiesPanelTestHelpers::parameterOf(window, kLatchLamp, QStringLiteral("ratedVoltage"));
		TEST_ASSERT(rated && std::holds_alternative<double>(*rated) && std::get<double>(*rated) == 12.0);

		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(pushButton(window, QStringLiteral("S2")));
		TEST_ASSERT(advance(session, 1.0));
		TEST_ASSERT(!flag(session, QStringLiteral("H1.on")));
		TEST_ASSERT(!flag(session, QStringLiteral("H1.warning")));
		TEST_COMPARE(warningSign(window, kLatchLamp), 0);
		const int warningsBefore = window.status().warnings();

		// The timer lights H1 at 24 V: the warning, as a sign at the lamp, a Messages row and the count.
		TEST_ASSERT(advance(session, 2.5));
		TEST_ASSERT(flag(session, QStringLiteral("H1.on")));
		TEST_ASSERT(flag(session, QStringLiteral("H1.warning")));
		TEST_ASSERT_M(warningSign(window, kLatchLamp) > 10, "the warning sign at H1");
		const int row = MessagesPanelTestHelpers::rowOf(QStringLiteral("runtime.overvoltage"), kLatchLamp);
		TEST_ASSERT_M(row >= 0, "a Messages row for H1");
		if (row >= 0)
		{
			const QString text = MessagesPanelTestHelpers::table()->item(row, 1)->text() + MessagesPanelTestHelpers::table()->item(row, 2)->text();
			TEST_ASSERT_M(text.contains(QStringLiteral("24")) && text.contains(QStringLiteral("12")), text.toStdString());
		}
		TEST_ASSERT(window.status().warnings() > warningsBefore);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.warning"), QStringLiteral("true")) != nullptr);

		// S1 switches it off: the sign goes, the row stays in the log.
		TEST_ASSERT(pushButton(window, QStringLiteral("S1")));
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, QStringLiteral("H1.warning")));
		TEST_COMPARE(warningSign(window, kLatchLamp), 0);
		TEST_ASSERT(MessagesPanelTestHelpers::rowOf(QStringLiteral("runtime.overvoltage"), kLatchLamp) >= 0);
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
	}

	// Web app step(): a three-phase motor with one or two live phases does not start and warns ("phase missing:
	// motor hums but does not start"). L3's wire to K1 deleted through the GUI.
	TEST_FUNCTION(phaseLossWarning)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kStarDelta));
		ProjectSession& session = window.session();
		TEST_ASSERT(deleteWires(window, { { kWireL3ToK1, QPointF(12, 16.5) } }));
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(advance(session, 0.05));
		TEST_COMPARE(warningSign(window, kMotor), 0);

		TEST_ASSERT(pushButton(window, QStringLiteral("S1")));
		TEST_ASSERT(advance(session, 0.15));
		TEST_ASSERT(flag(session, QStringLiteral("K1.output")));
		TEST_ASSERT_M(!flag(session, QStringLiteral("M1.on")), "the motor does not start");
		TEST_ASSERT(flag(session, QStringLiteral("M1.warning")));
		TEST_ASSERT_M(warningSign(window, kMotor) > 10, "the warning sign at M1");
		TEST_ASSERT(MessagesPanelTestHelpers::rowOf(QStringLiteral("runtime.phaseMissing"), kMotor) >= 0);
		TEST_ASSERT(window.status().warnings() >= 1);
		TEST_COMPARE(ones(modeGlyph(window)), 0);	// not running: no Y

		// S0: K1 drops, the warning ends.
		TEST_ASSERT(pushButton(window, QStringLiteral("S0")));
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, QStringLiteral("M1.warning")));
		TEST_COMPARE(warningSign(window, kMotor), 0);
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
	}

	// Web app netStyle(): while simulating, the PE net is green with yellow dashes, N blue, and each phase has its
	// colour with the brightness 0.3 + 0.35 (1 + sin(wt + phase)); in edit mode all are ink.
	TEST_FUNCTION(peAndPhaseColours)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kStarDelta));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		const Theme& theme = themeOf(view);
		const double x = 15.5;	// the rails L1 (y 6), L2 (8), L3 (10), N (12), PE (14); nothing else there
		showArea(view, QRectF(3, 3, 24, 13));
		QImage image = shot(view);
		for (const double y : { 6.0, 8.0, 10.0, 12.0, 14.0 })
			TEST_ASSERT_M(nearest(view, image, QPointF(x, y), theme.ink) <= 20, "ink in edit mode at y " + std::to_string(y));

		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(advance(session, 0.4));
		showArea(view, QRectF(3, 3, 24, 13));
		image = shot(view);
		const double t = now(window);
		TEST_ASSERT(t > 0.3);
		const double third = 2 * kPi / 3;
		const struct
		{
			const char* name;
			double y;
			QColor colour;
			double angle;
		} phases[] = { { "L1", 6, theme.l1, 0 }, { "L2", 8, theme.l2, -third }, { "L3", 10, theme.l3, third } };
		for (const auto& phase : phases)
		{
			const QColor expected = blend(theme.bg, phase.colour, phaseBrightness(phase.angle, t));
			const int off = nearest(view, image, QPointF(x, phase.y), expected);
			TEST_ASSERT_M(off <= 20, std::string(phase.name) + " colour off by " + std::to_string(off));
		}
		TEST_ASSERT_M(nearest(view, image, QPointF(x, 12), theme.n) <= 20, "N colour");

		// PE along its rail: green and yellow dashes.
		int green = 0;
		int yellow = 0;
		for (double along = 13.0; along <= 17.5; along += 0.05)
		{
			const QPoint p = devicePixel(view, image, QPointF(along, 14));
			if (!image.rect().contains(p))
				continue;
			const QColor c = image.pixelColor(p);
			green += distance(c, theme.peG) <= 30 ? 1 : 0;
			yellow += distance(c, theme.peY) <= 30 ? 1 : 0;
		}
		TEST_ASSERT_M(green >= 5 && yellow >= 5, "PE green " + std::to_string(green) + ", yellow " + std::to_string(yellow));
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
	}

	// AC slow motion (web app AC_HZ = 0.5; here on simulation time, D-039 Q8): L1's brightness follows the sine
	// with a period of 2 s simulation time, full at t = 0.5, dimmest at 1.5, full again at 2.5. Without simulation
	// time going on, the picture stands still. (Pause needs a threaded run; the unthreaded test stands for it.)
	TEST_FUNCTION(acSlowMotion)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kStarDelta));
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		const Theme& theme = themeOf(view);
		const QPointF l1(15.5, 6);
		const auto l1Colour = [&]() {
			showArea(view, QRectF(3, 3, 24, 13));
			const QImage image = shot(view);
			const QPoint p = devicePixel(view, image, l1);
			return image.pixelColor(p);
		};
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(advance(session, 0.5));
		const double t1 = now(window);
		const QColor bright = l1Colour();
		TEST_ASSERT(advance(session, 1.0));
		const double t2 = now(window);
		const QColor dim = l1Colour();
		TEST_ASSERT(advance(session, 1.0));
		const double t3 = now(window);
		const QColor again = l1Colour();

		TEST_ASSERT(std::abs(phaseBrightness(0, t1) - phaseBrightness(0, t2)) > 0.5);
		showArea(view, QRectF(3, 3, 24, 13));
		TEST_ASSERT_M(nearest(view, shot(view), l1, blend(theme.bg, theme.l1, phaseBrightness(0, t3))) <= 20, "L1 at t3");
		TEST_ASSERT_M(distance(bright, blend(theme.bg, theme.l1, phaseBrightness(0, t1))) <= 30, "L1 bright at t1");
		TEST_ASSERT_M(distance(dim, blend(theme.bg, theme.l1, phaseBrightness(0, t2))) <= 30, "L1 dim at t2");
		TEST_ASSERT_M(distance(bright, dim) > 100, "the brightness swings");
		TEST_ASSERT_M(distance(bright, again) <= 30, "one period later the same");

		// Without simulation time going on (here: no sim.advance) the picture stands still.
		QApplication::processEvents();
		const QImage first = shot(view);
		QApplication::processEvents();
		const QImage second = shot(view);
		TEST_ASSERT(first == second);
		TEST_COMPARE_F(now(window), t3, 1e-12);
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
	}

	// Web app drawSymbol() (index.html, the motor: `if (o.on) { const a = (o.dir || 1) * performance.now() /
	// (o.mode === 'Y' ? 260 : 130); g.arc(0,0,30,a,a+1.2) }`): the running motor's arc turns with the direction of
	// rotation, slower in star. Was gap I-005; the sheet view now keeps an animation state per frame.
	TEST_FUNCTION(motorArcTurns)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kStarDelta));
		ProjectSession& session = window.session();
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(pushButton(window, QStringLiteral("S1")));
		TEST_ASSERT(advance(session, 3.5));
		TEST_COMPARE(signal(session, QStringLiteral("M1.mode")).toString(), QString("delta"));
		const std::optional<double> before = arcAngle(window);
		TEST_ASSERT(advance(session, 0.1));	// 440 degrees per second in delta: 44 degrees
		const std::optional<double> after = arcAngle(window);
		TEST_ASSERT(before && after);
		if (before && after)
		{
			const double turned = std::remainder(*after - *before, 360.0);
			TEST_ASSERT_M(turned > 20 && turned < 70, "the arc turned clockwise by " + std::to_string(turned) + " degrees");
		}
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
	}

	// Web app status line (index.html, `warn ? \`⚠ ${warn}\``): while a part warns, the status bar names it
	// ("⚠ M1: phase missing: motor hums but does not start"); the tooltip lists all active warnings; it clears with
	// the warning. Was gap I-006.
	TEST_FUNCTION(statusBarNamesWarning)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kStarDelta));
		ProjectSession& session = window.session();
		TEST_ASSERT(deleteWires(window, { { kWireL3ToK1, QPointF(12, 16.5) } }));
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(advance(session, 0.05));
		QLabel* field = UnitTest::Gui::find<QLabel>("statusBar.warning");
		TEST_ASSERT(field != nullptr);
		if (!field)
			return;
		TEST_ASSERT(!field->isVisible());	// nothing warns yet

		TEST_ASSERT(pushButton(window, QStringLiteral("S1")));
		TEST_ASSERT(advance(session, 0.15));
		TEST_ASSERT(flag(session, QStringLiteral("M1.warning")));
		QApplication::processEvents();
		TEST_ASSERT(field->isVisible());
		TEST_ASSERT_M(field->text().startsWith(QChar(0x26A0)) && field->text().contains(QStringLiteral("M1: Phase loss")), field->text().toStdString());
		TEST_ASSERT_M(field->toolTip().startsWith(QStringLiteral("M1: Phase loss: only ")) && field->toolTip().endsWith(QStringLiteral(" live.")), field->toolTip().toStdString());

		// S0: K1 drops, no phase is live, the warning clears and with it the field.
		TEST_ASSERT(pushButton(window, QStringLiteral("S0")));
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, QStringLiteral("M1.warning")));
		QApplication::processEvents();
		TEST_ASSERT(!field->isVisible());
		TEST_ASSERT(field->toolTip().isEmpty());
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
	}

	// Web app liveText() (index.html, `running in star (Y), clockwise` / `counter-clockwise`, `N V per winding`):
	// the live values read as words; the raw signals stay below them. Was gap I-007.
	TEST_FUNCTION(directionInWords)
	{
		TEST_START;
		using namespace ParitySimulationTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(open(window, kStarDelta));
		ProjectSession& session = window.session();
		TEST_ASSERT(showProperties(window));
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
		TEST_ASSERT(advance(session, 0.05));
		window.sheetView().fit();
		TEST_ASSERT(clickInstance(window.sheetView(), kMotor));
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.state"), QStringLiteral("stopped")) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.voltage"), QStringLiteral("0 V per winding")) != nullptr);

		TEST_ASSERT(pushButton(window, QStringLiteral("S1")));
		TEST_ASSERT(advance(session, 0.15));
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.speed"), QStringLiteral("1")) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.state"), QStringLiteral("running in star (Y), clockwise")) != nullptr);
		// Star: 400 V / sqrt(3) per winding.
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.voltage"), QStringLiteral("231 V per winding")) != nullptr);
		const QLabel* warning = UnitTest::Gui::find<QLabel>("properties.live.text.warning");
		TEST_ASSERT(warning && !warning->isVisible());

		TEST_ASSERT(advance(session, 3.0));
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.state"), QStringLiteral("running in delta (Δ), clockwise")) != nullptr);
		TEST_ASSERT(liveShows(QStringLiteral("properties.live.text.voltage"), QStringLiteral("400 V per winding")) != nullptr);
		TEST_ASSERT(key(window, QKeySequence(Qt::Key_Space)));
	}
};

TEST_INSTANTIATE(TST_paritySimulation);
