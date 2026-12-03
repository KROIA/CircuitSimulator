// @file TST_m5Acceptance.h
// @brief The GUI M5 acceptance suite (T-186): one test per M5 item, each starting from a clean start (File > New, a
// built-in example through File > Open Example, or a fixture opened like File > Open does) and driven the way a user
// does: Simulation ribbon (Start, speed, Run Until, Pause When, snapshots), clicks and presses on the symbols, the
// Properties panel (selection by a click, parameter rows, tunable rows, key bindings), the Scope and Phasors panels,
// the component browser and the export buttons. Core APIs are only read (query.signal, the frame, the model). Scene
// setup of new circuits places parts and wires through edit.place / edit.addWire (as TST_m4Acceptance does); the
// unit-level detail stays with each item's own tests.
// Items: protection devices (T-165, T-171: MCB, motor protection switch, fuse, RCD, overload relay trip under their
// fault and are reset by hand), R/L/C values (T-175), power in the tooltip (T-176), Phasors panel (T-177), instruments
// (T-178), power supply (T-179), Run Until / Pause When (T-182), snapshots (T-183), tunable values (T-180/T-181), the
// motor split (T-189), the delay mark (T-190), export at rest (T-191), and the M5 done-when again from a clean start
// (T-174: Q0 trips on overload and the Scope records star, delta and the trip; F1 trips on a control-circuit short).
// I-048: the RCD's unbound test button pressed from the operate context menu (gapRcdTestButtonWithoutBinding, once a
// gap test behind CS_M5_GAPS; the gate is gone with its last gap).
//
// Unthreaded simulation at "as fast as possible" (Run Until runs at once); a held press advances the time with
// sim.advance while the mouse button is down (as TST_m4Acceptance's tap). Synthetic input inside a ForeignInputGuard,
// the window exposed first; condition-based waits only, no sleeps; every dialog is closed before a test ends.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include "tests/TST_m4Acceptance.h"
#include "tests/TST_m4Helpers.h"
#include "tests/TST_componentBrowser.h"
#include "tests/TST_instrumentText.h"
#include "tests/TST_propertiesPanel.h"
#include "tests/TST_scopeUi.h"
#include "tests/TST_simulationUi.h"
#include "tests/TST_snapshotsUi.h"
#include "tests/TST_timeControlUi.h"
#include "tests/TST_tunableUi.h"
#include "render/HitTest.h"
#include "render/TraceRenderer.h"
#include "ui/PhasorPanel.h"
#include "ui/ScopePanel.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFile>
#include <QImage>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QTemporaryDir>
#include <QToolButton>
#include <algorithm>
#include <cmath>
#include <functional>

namespace M5AcceptanceTestHelpers
{
	using namespace CircuitSimulator;
	using namespace M4TestHelpers;

	const QString kMcb1 = QStringLiteral("c8fda0c8-6020-5ebb-a50d-eaa6a50d9d80");
	const QString kMps = QStringLiteral("a5c69f51-0a3d-54b4-9ea8-e8b6ff0633bd");	// 2.2 A, magnetic 13 x Ir
	const QString kFuse1 = QStringLiteral("8797b441-9a40-5077-9b8d-d2a32991c146");
	const QString kRcd2 = QStringLiteral("a5d3fe28-e2a8-535e-95bd-b7339b6a9f12");
	const QString kOverload = QStringLiteral("81413a30-cf79-53e5-83a5-0b4e2914b3ca");
	const QString kMains1 = QStringLiteral("6dc0010d-51ae-5bce-aec9-c01012c95513");
	const QString kResistor = QStringLiteral("b6b67b35-991a-5f59-bfe0-37809d6d3d10");
	const QString kAmmeter = QStringLiteral("75885b43-7c2e-5de9-8c1a-b42fdb998a84");
	const QString kVoltmeter = QStringLiteral("33b01959-ba3a-540c-a9b5-80f13ce0aed9");
	const QString kWattmeter = QStringLiteral("ef90b1da-375f-5c10-8fcf-45a2b5781162");
	const QString kMultimeter = QStringLiteral("30336352-4a77-5c17-a913-b0b2915d0a02");
	const QString kMotorDc = QStringLiteral("bec06456-8384-5d27-a455-ed51c254350a");
	const QString kMotor1 = QStringLiteral("5e34bc56-aaab-51e5-96a7-64a02f4781be");

	const QStringList kSavedLanes = { "S1.closed", "Q1.output", "Q2.output", "Q3.output", "K1.output", "M1.mode", "Q0.tripped" };	// T-231: M1.current dropped (analog)

	inline QString fixture(const char* path)
	{
		return QStringLiteral(CS_FIXTURES_DIR "/") + QLatin1String(path);
	}

	inline QVariant read(MainWindow& window, const QString& signal)
	{
		return window.session().run(QStringLiteral("query.signal"), { { "signal", signal } }).data;
	}

	inline bool flag(MainWindow& window, const QString& signal)
	{
		return LatchSliceTestHelpers::flag(window.session(), signal);
	}

	inline double now(MainWindow& window)
	{
		return TimeControlUiTestHelpers::now(window.session());
	}

	// File > New, shown and unthreaded, without paper (content anywhere), the Properties panel shown.
	inline bool blank(MainWindow& window)
	{
		return newProject(window) && withoutFrame(window) && window.session().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok;
	}

	// A fixture opened as File > Open opens a chosen file, shown and unthreaded, the Properties panel shown.
	inline bool openFixture(MainWindow& window, const QString& path)
	{
		return show(window) && window.openProject(path) && window.session().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok;
	}

	// Scene setup: wire chains through edit.addWire.
	inline bool wires(MainWindow& window, std::initializer_list<std::vector<QPoint>> chains)
	{
		bool ok = true;
		for (const std::vector<QPoint>& chain : chains)
			ok = addWire(window.session(), chain) && ok;
		return ok;
	}

	// Simulation > Start, then Speed > As fast as possible (so Run Until runs at once).
	inline bool start(MainWindow& window)
	{
		if (!M4AcceptanceTestHelpers::startSimulation(window))
			return false;
		QAction* fastest = window.simulationControls().speedChoice(SimulationRunner::asFastAsPossible);
		if (!fastest)
			return false;
		fastest->trigger();
		QApplication::processEvents();
		return window.session().context().runner && window.session().context().runner->speed() == SimulationRunner::asFastAsPossible;
	}

	inline bool stop(MainWindow& window)
	{
		return M4AcceptanceTestHelpers::stopSimulation(window);
	}

	// Simulation > Run Until with the time `to`: the dialog filled and confirmed with Run; closed in any case.
	inline bool runUntil(MainWindow& window, double to)
	{
		QAction* action = window.actionHub().action(QStringLiteral("dialog.runUntil"));
		if (!action || !action->isEnabled())
			return false;
		action->trigger();
		QDialog* dialog = TimeControlUiTestHelpers::openDialog(QStringLiteral("dialog.runUntil"));
		QDoubleSpinBox* time = UnitTest::Gui::find<QDoubleSpinBox>("dialog.runUntil.time");
		QPushButton* ok = UnitTest::Gui::find<QPushButton>("dialog.runUntil.ok");
		bool done = dialog && time && ok;
		if (done)
		{
			time->setValue(to);
			done = UnitTest::Gui::click(ok);
			QApplication::processEvents();
		}
		const bool closed = TimeControlUiTestHelpers::openDialog(QStringLiteral("dialog.runUntil")) == nullptr;
		TimeControlUiTestHelpers::closeDialog(QStringLiteral("dialog.runUntil"));
		return done && closed;
	}

	inline bool runFor(MainWindow& window, double seconds)
	{
		return runUntil(window, std::round((now(window) + seconds) * 1000.0) / 1000.0);
	}

	// Simulation > Run Until with "Until a signal has a value": the dialog filled and confirmed; closed in any case.
	// Only for conditions that surely come true (the run has no end otherwise).
	inline bool runUntilSignal(MainWindow& window, const QString& signal, const QString& value)
	{
		QAction* action = window.actionHub().action(QStringLiteral("dialog.runUntil"));
		if (!action || !action->isEnabled())
			return false;
		action->trigger();
		QDialog* dialog = TimeControlUiTestHelpers::openDialog(QStringLiteral("dialog.runUntil"));
		QRadioButton* bySignal = UnitTest::Gui::find<QRadioButton>("dialog.runUntil.bySignal");
		QLineEdit* name = UnitTest::Gui::find<QLineEdit>("dialog.runUntil.signal");
		QLineEdit* expected = UnitTest::Gui::find<QLineEdit>("dialog.runUntil.value");
		QPushButton* ok = UnitTest::Gui::find<QPushButton>("dialog.runUntil.ok");
		bool done = dialog && bySignal && name && expected && ok;
		if (done)
		{
			bySignal->setChecked(true);
			name->setText(signal);
			expected->setText(value);
			done = UnitTest::Gui::click(ok);
			QApplication::processEvents();
		}
		const bool closed = TimeControlUiTestHelpers::openDialog(QStringLiteral("dialog.runUntil")) == nullptr;
		TimeControlUiTestHelpers::closeDialog(QStringLiteral("dialog.runUntil"));
		return done && closed;
	}

	// A press on the part drawn at `instance` held for `seconds` of simulated time, then released.
	inline bool hold(MainWindow& window, SheetView& view, Id instance, double seconds = 0.05)
	{
		return M4AcceptanceTestHelpers::tap(window, view, instance, seconds);
	}

	// A click (press, a step, release) on the part, e.g. to switch a breaker on or off.
	inline bool operate(MainWindow& window, SheetView& view, Id instance)
	{
		return M4AcceptanceTestHelpers::tap(window, view, instance, 0.02);
	}

	// A click on the part that only selects it (nothing to operate, or edit mode with the select tool); true once the
	// session's selection is that part.
	inline bool selectByClick(MainWindow& window, SheetView& view, Id instance)
	{
		if (!ParityTestHelpers::clickInstance(view, instance))
			return false;
		return waitUntil([&window, instance]() { return window.session().context().selection == std::vector<Id>{ instance }; });
	}

	// The instance of device `tag` on the root whose definition has `behaviour` (any when empty), and its sheet.
	struct Located
	{
		Id instance = 0;
		Id sheet = 0;
	};

	inline Located locate(MainWindow& window, const QString& tag, const QString& behaviour = QString())
	{
		const Project& project = window.session().context().project;
		const Definition* root = rootBlock(window);
		if (!root)
			return {};
		for (const Sheet& sheet : root->sheets())
			for (const Instance& instance : sheet.instances())
			{
				const Device* device = root->device(instance.device());
				const Definition* part = project.definition(instance.definition);
				if (device && device->tag == tag && part && (behaviour.isEmpty() || part->behaviour == behaviour))
					return { instance.id(), sheet.id() };
			}
		return {};
	}

	// The root's sheet `sheet` shown in its tab and fitted; null when it does not show.
	inline SheetView* showSheetId(MainWindow& window, Id sheet)
	{
		SheetView* view = window.showLocation(window.session().context().project.root, sheet);
		if (!view)
			return nullptr;
		waitUntil([&window, view, sheet]() { return &window.sheetView() == view && view->sheet() == sheet && view->width() > 100; });
		view->fit();
		QApplication::processEvents();
		return view->sheet() == sheet ? view : nullptr;
	}

	// The visible label `name` (Properties live rows) comes to satisfy `accept`; `last` gets its last text.
	inline bool labelShows(const QString& name, const std::function<bool(const QString&)>& accept, QString* last = nullptr, int timeoutMs = 5000)
	{
		QString text;
		const bool ok = waitUntil([&]() {
			QLabel* label = UnitTest::Gui::find<QLabel>(name);
			text = label ? label->text() : QStringLiteral("<no label>");
			return label && label->isVisible() && accept(text);
		}, timeoutMs);
		if (last)
			*last = text;
		return ok;
	}

	// Edit mode: selects `instance` with a click of the select tool and types `text` into the Properties row of the
	// parameter `key` (a line edit or an editable combo box), confirmed with Return.
	inline bool editParameter(MainWindow& window, Id instance, const QString& key, const QString& text)
	{
		if (!window.session().run(QStringLiteral("tool.select")).ok || !selectByClick(window, window.sheetView(), instance))
			return false;
		QWidget* field = waitFind<QWidget>(QStringLiteral("properties.parameter.") + key);
		if (QComboBox* combo = qobject_cast<QComboBox*>(field); combo && combo->isEditable())
			return PropertiesPanelTestHelpers::enter(combo->lineEdit(), text);
		if (QLineEdit* line = qobject_cast<QLineEdit*>(field))
			return PropertiesPanelTestHelpers::enter(line, text);
		return false;
	}

	inline std::optional<double> numberParameter(MainWindow& window, Id instance, const QString& key)
	{
		const std::optional<ParameterValue> value = PropertiesPanelTestHelpers::parameterOf(window, instance, key);
		const double* number = value ? std::get_if<double>(&*value) : nullptr;
		return number ? std::optional<double>(*number) : std::nullopt;
	}

	// The text the value-text rule of the instrument `instance` (on the root) shows in the sheet view now.
	inline QString instrumentText(MainWindow& window, Id instance)
	{
		SheetView& view = window.sheetView();
		const Project& project = window.session().context().project;
		const Definition* root = rootBlock(window);
		const Instance* placed = root ? root->instance(instance) : nullptr;
		const Definition* part = placed ? project.definition(placed->definition) : nullptr;
		const Symbol* symbol = part ? symbolOf(*part) : nullptr;
		if (!symbol)
			return QStringLiteral("<no symbol>");
		std::size_t index = 0;
		std::size_t rule = 0;
		const SymbolShape* shape = InstrumentTextTestHelpers::valueText(symbol->shapes, index, rule);
		if (!shape)
			return QStringLiteral("<no value text>");
		view.repaint();
		QApplication::processEvents();
		return shownText(*shape, view.animation().value({}, instance, rule));
	}

	// The common DC test loop of a two-pin protection pole: the supply G1 (10,10), the device at (16,10) between L+
	// and the lamp H1 (22,16), back to M; the pushbutton S1 (26,16) across the lamp shorts it while held.
	struct DcLoop
	{
		Id supply = 0;
		Id device = 0;
		Id lamp = 0;
		Id shortButton = 0;
	};

	inline bool dcLoop(MainWindow& window, const QString& device, DcLoop& loop)
	{
		ProjectSession& session = window.session();
		loop.supply = place(session, kSupply, 10, 10);	// L+ (10,8), M (10,12)
		loop.device = place(session, device, 16, 10);	// 1 (16,8), 2 (16,12)
		loop.lamp = place(session, kLamp, 22, 16);	// X1 (22,14), X2 (22,18)
		loop.shortButton = place(session, kPushbuttonNo, 26, 16);	// 1 (26,14), 2 (26,18)
		if (!loop.supply || !loop.device || !loop.lamp || !loop.shortButton)
			return false;
		const bool wired = wires(window, { { QPoint(10, 8), QPoint(16, 8) }, { QPoint(16, 12), QPoint(16, 14), QPoint(22, 14) }, { QPoint(22, 14), QPoint(26, 14) },
										   { QPoint(22, 18), QPoint(26, 18) }, { QPoint(22, 18), QPoint(22, 20), QPoint(10, 20), QPoint(10, 12) } });
		window.sheetView().fit();
		QApplication::processEvents();
		return wired;
	}
}

class TST_m5Acceptance : public UnitTest::Test
{
	TEST_CLASS(TST_m5Acceptance)
public:
	TST_m5Acceptance()
		: Test("TST_m5Acceptance")
	{
		ADD_TEST(TST_m5Acceptance::t165McbTripsAndResets);
		ADD_TEST(TST_m5Acceptance::t165MpsTripsAndResets);
		ADD_TEST(TST_m5Acceptance::t171FuseBlowsAndIsReplaced);
		ADD_TEST(TST_m5Acceptance::t171RcdTripsAndResets);
		ADD_TEST(TST_m5Acceptance::t171OverloadRelayTripsAndResets);
		ADD_TEST(TST_m5Acceptance::t175RlcValuesInProperties);
		ADD_TEST(TST_m5Acceptance::t176PowerInTooltip);
		ADD_TEST(TST_m5Acceptance::t177PhasorsPanel);
		ADD_TEST(TST_m5Acceptance::t178InstrumentsShowValues);
		ADD_TEST(TST_m5Acceptance::t179SupplyFollowsInput);
		ADD_TEST(TST_m5Acceptance::t182RunUntilAndPauseWhen);
		ADD_TEST(TST_m5Acceptance::t183SnapshotRestores);
		ADD_TEST(TST_m5Acceptance::t181TunableEditWhileRunning);
		ADD_TEST(TST_m5Acceptance::t189MotorSplitInBrowser);
		ADD_TEST(TST_m5Acceptance::t190DelayMarkOnTimerContacts);
		ADD_TEST(TST_m5Acceptance::t191ExportAtRestWhileRunning);
		ADD_TEST(TST_m5Acceptance::doneWhenOverloadTripsQ0InScope);
		ADD_TEST(TST_m5Acceptance::doneWhenControlShortTripsF1);
		ADD_TEST(TST_m5Acceptance::gapRcdTestButtonWithoutBinding);
	}

private:
	// T-165: an MCB (B 10 A) in a DC loop starts open; a click switches it on and the lamp lights; holding the
	// pushbutton across the lamp shorts the loop: the MCB trips magnetically (before the supply's breaker), the lamp goes
	// out and Messages lists the trip; a click switches it on again.
	TEST_FUNCTION(t165McbTripsAndResets)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(blank(window));
		DcLoop loop;
		TEST_ASSERT(dcLoop(window, kMcb1, loop));
		const QString f = NewPartsUiTestHelpers::tagOf(window, loop.device);
		const QString h = NewPartsUiTestHelpers::tagOf(window, loop.lamp);
		TEST_COMPARE(f, QString("F1"));
		TEST_ASSERT(start(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(runFor(window, 0.05));
		TEST_ASSERT(!flag(window, f + ".closed") && !flag(window, h + ".on"));	// rest position: open

		TEST_ASSERT(operate(window, view, loop.device));
		TEST_ASSERT(flag(window, f + ".closed") && flag(window, h + ".on"));
		TEST_ASSERT(hold(window, view, loop.shortButton, 0.05));
		TEST_ASSERT(flag(window, f + ".tripped") && !flag(window, f + ".closed"));
		TEST_COMPARE(read(window, f + ".cause").toString(), QString("magnetic"));
		TEST_ASSERT(!flag(window, h + ".on"));
		TEST_ASSERT(!flag(window, QStringLiteral("G1.tripped")));
		TEST_ASSERT(waitUntil([]() { return messageRows(QStringLiteral("runtime.protectionTripped")) >= 1; }));

		// Reset by hand: a click switches it on again.
		TEST_ASSERT(operate(window, view, loop.device));
		TEST_ASSERT(flag(window, f + ".closed") && !flag(window, f + ".tripped"));
		TEST_ASSERT(flag(window, h + ".on"));
		TEST_ASSERT(stop(window));
	}

	// T-165: a motor protection switch (Ir 2.2 A, magnetic 13 x Ir) with one pole in the DC loop: switched on by a
	// click, the short trips it magnetically; a magnetic trip leaves it cold, so a click switches it on at once. (Its
	// thermal trip and reset are in doneWhenOverloadTripsQ0InScope.)
	TEST_FUNCTION(t165MpsTripsAndResets)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(blank(window));
		DcLoop loop;
		TEST_ASSERT(dcLoop(window, kMps, loop));
		const QString q = NewPartsUiTestHelpers::tagOf(window, loop.device);
		const QString h = NewPartsUiTestHelpers::tagOf(window, loop.lamp);
		TEST_COMPARE(q, QString("Q1"));
		TEST_ASSERT(start(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(runFor(window, 0.05));
		TEST_ASSERT(!flag(window, q + ".closed"));

		TEST_ASSERT(operate(window, view, loop.device));
		TEST_ASSERT(flag(window, q + ".closed") && flag(window, h + ".on"));
		TEST_ASSERT(hold(window, view, loop.shortButton, 0.05));
		TEST_ASSERT(flag(window, q + ".tripped") && !flag(window, q + ".closed"));
		TEST_COMPARE(read(window, q + ".cause").toString(), QString("magnetic"));
		TEST_ASSERT(!flag(window, QStringLiteral("G1.tripped")));

		TEST_ASSERT(operate(window, view, loop.device));
		TEST_ASSERT(flag(window, q + ".closed") && !flag(window, q + ".tripped"));
		TEST_ASSERT(flag(window, h + ".on"));
		TEST_ASSERT(stop(window));
	}

	// T-171: a gG fuse, set to 2 A in Properties (one undo step), starts inserted; the short blows it before the
	// supply's breaker, the lamp stays dark after the short is gone; a click replaces it and the lamp lights again.
	TEST_FUNCTION(t171FuseBlowsAndIsReplaced)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(blank(window));
		DcLoop loop;
		TEST_ASSERT(dcLoop(window, kFuse1, loop));
		const QString f = NewPartsUiTestHelpers::tagOf(window, loop.device);
		const QString h = NewPartsUiTestHelpers::tagOf(window, loop.lamp);
		const int before = steps(window);
		TEST_ASSERT(editParameter(window, loop.device, QStringLiteral("ratedCurrent"), QStringLiteral("2")));
		TEST_ASSERT(waitUntil([&]() { return numberParameter(window, loop.device, QStringLiteral("ratedCurrent")) == 2.0; }));
		TEST_COMPARE(steps(window), before + 1);

		TEST_ASSERT(start(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(runFor(window, 0.05));
		TEST_ASSERT(flag(window, f + ".closed") && flag(window, h + ".on"));	// a fuse starts inserted
		TEST_ASSERT(hold(window, view, loop.shortButton, 0.05));
		TEST_ASSERT(runFor(window, 0.05));
		TEST_ASSERT(flag(window, f + ".tripped"));
		TEST_ASSERT(!flag(window, QStringLiteral("G1.tripped")));
		TEST_ASSERT(!flag(window, h + ".on"));	// stays open after the short

		TEST_ASSERT(operate(window, view, loop.device));
		TEST_ASSERT(!flag(window, f + ".tripped") && flag(window, f + ".closed"));
		TEST_ASSERT(flag(window, h + ".on"));
		TEST_ASSERT(stop(window));
	}

	// T-171: an RCD (1+N, 30 mA) on mains 1~: a click switches it on; holding the fault button (a lamp from L' to PE)
	// trips it with the cause residual; a click switches it on again. Its test button, bound to F7 in Properties (it has
	// no default binding), trips it too.
	TEST_FUNCTION(t171RcdTripsAndResets)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(blank(window));
		ProjectSession& session = window.session();
		// Mains 1~ X1 (30,32): L (32,30), N (32,32), PE (32,34); the RCD (38,32): 1 (38,30), 2 (38,34), N (40,30),
		// N' (40,34); the fault button (38,38) and its lamp (38,44) from 2 (L') to PE.
		const Id mains = place(session, kMains1, 30, 32);
		const Id rcd = place(session, kRcd2, 38, 32);
		const Id fault = place(session, kPushbuttonNo, 38, 38);
		const Id faultLamp = place(session, kLamp, 38, 44);
		TEST_ASSERT(mains && rcd && fault && faultLamp);
		TEST_ASSERT(wires(window, { { QPoint(32, 30), QPoint(38, 30) }, { QPoint(32, 32), QPoint(34, 32), QPoint(34, 26), QPoint(40, 26), QPoint(40, 30) },
									{ QPoint(38, 34), QPoint(38, 36) }, { QPoint(38, 40), QPoint(38, 42) },
									{ QPoint(38, 46), QPoint(38, 48), QPoint(32, 48), QPoint(32, 34) } }));
		window.sheetView().fit();
		const QString f = NewPartsUiTestHelpers::tagOf(window, rcd);
		TEST_COMPARE(f, QString("F1"));

		// The test button: Properties > Add key, F7 (one step).
		const int before = steps(window);
		TEST_ASSERT(window.session().run(QStringLiteral("tool.select")).ok && selectByClick(window, window.sheetView(), rcd));
		QPushButton* add = waitFind<QPushButton>(QStringLiteral("properties.action.test.add"));
		TEST_ASSERT(add != nullptr && UnitTest::Gui::click(add));
		QKeySequenceEdit* key = waitFind<QKeySequenceEdit>(QStringLiteral("properties.action.test.0.key"));
		TEST_ASSERT(key != nullptr && UnitTest::Gui::keyClick(key, Qt::Key_F7));
		TEST_ASSERT(waitUntil([&]() { return steps(window) == before + 1; }));
		session.setSelection({});

		TEST_ASSERT(start(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(runFor(window, 0.05));
		TEST_ASSERT(!flag(window, f + ".closed"));	// rest position: open
		TEST_ASSERT(operate(window, view, rcd));
		TEST_ASSERT(flag(window, f + ".closed"));
		TEST_ASSERT(hold(window, view, fault, 0.05));
		TEST_ASSERT(flag(window, f + ".tripped") && !flag(window, f + ".closed"));
		TEST_COMPARE(read(window, f + ".cause").toString(), QString("residual"));
		TEST_ASSERT(!flag(window, NewPartsUiTestHelpers::tagOf(window, mains) + ".tripped"));

		TEST_ASSERT(operate(window, view, rcd));
		TEST_ASSERT(flag(window, f + ".closed") && !flag(window, f + ".tripped"));

		// F7 held: the test button trips it.
		view.setFocus();
		SimulationUiTestHelpers::keyPress(window, view, Qt::Key_F7);
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.05));
		SimulationUiTestHelpers::keyRelease(view, Qt::Key_F7);
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.01));
		TEST_ASSERT(flag(window, f + ".tripped"));
		TEST_ASSERT(operate(window, view, rcd));
		TEST_ASSERT(flag(window, f + ".closed") && !flag(window, f + ".tripped"));
		TEST_ASSERT(stop(window));
	}

	// T-171: a thermal overload relay (Ir 1.27 A, class 10) with pole 1-2 in series with its own 95-96 and a resistor
	// set to 3 ohm in Properties (8 A): it trips thermally after about 8 s; 95-96 opens the loop. A click right after
	// the trip is refused (hot); 40 s later a click resets it.
	TEST_FUNCTION(t171OverloadRelayTripsAndResets)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(blank(window));
		ProjectSession& session = window.session();
		// G1 (10,10); F1 (16,10): 1 (16,8), 2 (16,12), 95 (22,8), 96 (22,12); R1 (28,16): 1 (28,14), 2 (28,18).
		const Id supply = place(session, kSupply, 10, 10);
		const Id relay = place(session, kOverload, 16, 10);
		const Id resistor = place(session, kResistor, 28, 16);
		TEST_ASSERT(supply && relay && resistor);
		TEST_ASSERT(wires(window, { { QPoint(10, 8), QPoint(16, 8) }, { QPoint(16, 12), QPoint(16, 14), QPoint(21, 14), QPoint(21, 6), QPoint(22, 6), QPoint(22, 8) },
									{ QPoint(22, 12), QPoint(22, 14), QPoint(28, 14) }, { QPoint(28, 18), QPoint(28, 20), QPoint(10, 20), QPoint(10, 12) } }));
		window.sheetView().fit();
		const QString f = NewPartsUiTestHelpers::tagOf(window, relay);
		const QString r = NewPartsUiTestHelpers::tagOf(window, resistor);
		TEST_COMPARE(f, QString("F1"));
		TEST_ASSERT(editParameter(window, resistor, QStringLiteral("resistance"), QStringLiteral("3")));
		TEST_ASSERT(waitUntil([&]() { return numberParameter(window, resistor, QStringLiteral("resistance")) == 3.0; }));
		session.setSelection({});

		TEST_ASSERT(start(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(runFor(window, 1.0));
		TEST_ASSERT(flag(window, f + ".closed") && !flag(window, f + ".tripped"));
		TEST_COMPARE_F(read(window, f + ".current").toDouble(), 8.0, 1e-6);

		// t = -240 s ln(1 - 1.13^2 / (8 / 1.27)^2) = 7.85 s.
		TEST_ASSERT(runUntil(window, 7.5));
		TEST_ASSERT(!flag(window, f + ".tripped"));
		TEST_ASSERT(runUntil(window, 8.5));
		TEST_ASSERT(flag(window, f + ".tripped"));
		TEST_COMPARE(read(window, f + ".cause").toString(), QString("thermal"));
		TEST_ASSERT(runFor(window, 0.1));
		TEST_COMPARE_F(read(window, f + ".current").toDouble(), 0.0, 1e-6);	// 95-96 opened the loop

		TEST_ASSERT(operate(window, view, relay));
		TEST_ASSERT(flag(window, f + ".tripped"));	// refused while hot
		TEST_ASSERT(runFor(window, 40.0));
		TEST_ASSERT(operate(window, view, relay));
		TEST_ASSERT(!flag(window, f + ".tripped"));
		TEST_ASSERT(runFor(window, 0.1));
		TEST_COMPARE_F(read(window, f + ".current").toDouble(), 8.0, 1e-6);
		TEST_ASSERT(read(window, r + ".1").isValid());
		TEST_ASSERT(stop(window));
	}

	// T-175: the passive fixture (mains 230 V, R1 100 ohm, L1 0.1 H / 1 ohm, C1 tuned to 50 Hz in series): clicked while
	// simulating, each shows its values in Properties: the resistance row, and the Power group (R1 takes P = I^2 R, L1
	// Q = I^2 omega L, C1 the same Q negative; at resonance I = 230 V / 101 ohm).
	TEST_FUNCTION(t175RlcValuesInProperties)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openFixture(window, fixture("passive/passive.csim")));
		TEST_ASSERT(start(window));
		TEST_ASSERT(runFor(window, 0.1));
		SheetView& view = window.sheetView();
		view.fit();
		QApplication::processEvents();

		const double current = 230.0 / 101.0;
		const double omegaL = 2 * std::acos(-1.0) * 50 * 0.1;
		struct Row
		{
			const char* tag;
			const char* key;
			QString unit;
			double expected;
		};
		const Row rows[] = { { "R1", "p", QStringLiteral("W"), current * current * 100 },
							 { "L1", "p", QStringLiteral("W"), current * current * 1 },
							 { "L1", "q", QStringLiteral("var"), current * current * omegaL },
							 { "C1", "q", QStringLiteral("var"), -current * current * omegaL } };
		for (const Row& row : rows)
		{
			const Located part = locate(window, QString::fromLatin1(row.tag));
			TEST_ASSERT_M(part.instance != 0, row.tag);
			if (!part.instance)
				continue;
			TEST_ASSERT_M(selectByClick(window, view, part.instance), row.tag);
			const QString expected = measurementText(row.expected, row.unit);
			QString shown;
			TEST_ASSERT_M(labelShows(QStringLiteral("properties.live.power.") + QLatin1String(row.key), [&](const QString& text) { return text == expected; }, &shown),
						  std::string(row.tag) + "." + row.key + ": " + shown.toStdString() + " expected " + expected.toStdString());
		}
		// R1's resistance (tunable): 100 ohm.
		const Located r1 = locate(window, QStringLiteral("R1"));
		TEST_ASSERT(selectByClick(window, view, r1.instance));
		QDoubleSpinBox* resistance = waitFind<QDoubleSpinBox>(QStringLiteral("properties.parameter.resistance"));
		TEST_ASSERT(resistance != nullptr);
		if (resistance)
			TEST_COMPARE_F(resistance->value(), 100.0, 1e-9);
		TEST_ASSERT(stop(window));
	}

	// T-176: hovering R1 and L1 of the passive fixture shows the power row in the tooltip (P for R1; P and Q for L1).
	TEST_FUNCTION(t176PowerInTooltip)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openFixture(window, fixture("passive/passive.csim")));
		TEST_ASSERT(start(window));
		TEST_ASSERT(runFor(window, 0.1));
		SheetView& view = window.sheetView();
		view.fit();
		QApplication::processEvents();
		const double current = 230.0 / 101.0;
		const double omegaL = 2 * std::acos(-1.0) * 50 * 0.1;

		const std::optional<QPointF> r1 = view.viewportPosition(QStringLiteral("R1"));
		const std::optional<QPointF> l1 = view.viewportPosition(QStringLiteral("L1"));
		TEST_ASSERT(r1 && l1);
		if (!r1 || !l1)
			return;
		ParityTestHelpers::mouse(view, QEvent::MouseMove, *r1, Qt::NoButton, Qt::NoButton);
		const QString overR1 = view.tool().toolTip(view, *r1);
		const QString expectedR1 = QStringLiteral("Power: P %1, Q ").arg(measurementText(current * current * 100, QStringLiteral("W")));
		TEST_ASSERT_M(overR1.contains(expectedR1), (overR1 + QStringLiteral(" | expected ") + expectedR1).toStdString());
		ParityTestHelpers::mouse(view, QEvent::MouseMove, *l1, Qt::NoButton, Qt::NoButton);
		const QString overL1 = view.tool().toolTip(view, *l1);
		const QString expectedL1 = QStringLiteral("Power: P %1, Q %2, S ")
									   .arg(measurementText(current * current, QStringLiteral("W")), measurementText(current * current * omegaL, QStringLiteral("var")));
		TEST_ASSERT_M(overL1.contains(expectedL1), (overL1 + QStringLiteral(" | expected ") + expectedL1).toStdString());
		TEST_ASSERT(stop(window));
	}

	// T-177: the power fixture: the Simulation ribbon's Phasors button shows the panel; a click on M1 shows its three
	// currents and three voltages, a click on R1 its own phasors; stopping leaves the empty state.
	TEST_FUNCTION(t177PhasorsPanel)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openFixture(window, fixture("power/power.csim")));
		TEST_ASSERT(start(window));
		TEST_ASSERT(runFor(window, 0.05));
		TEST_ASSERT(LatchSliceTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.simulation")));
		QToolButton* button = UnitTest::Gui::find<QToolButton>("ribbon.simulation.view.panel.phasor");
		TEST_ASSERT(button != nullptr && UnitTest::Gui::click(button));
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.phasor"));
		TEST_ASSERT(waitUntil([dock]() { return dock && dock->isVisible(); }));
		PhasorPanel& panel = window.phasorPanel();

		SheetView& view = window.sheetView();
		view.fit();
		QApplication::processEvents();
		const Located motor = locate(window, QStringLiteral("M1"));
		TEST_ASSERT(selectByClick(window, view, motor.instance));
		TEST_ASSERT_M(waitUntil([&]() { return panel.shownCount(Phasor::Kind::Current) == 3; }), std::to_string(panel.shownCount(Phasor::Kind::Current)));
		TEST_COMPARE(panel.shownCount(Phasor::Kind::Voltage), 3);
		TEST_COMPARE(panel.renderer().title(), QString("M1"));
		TEST_ASSERT(!panel.diagram().image().isNull());

		const Located resistor = locate(window, QStringLiteral("R1"));
		TEST_ASSERT(selectByClick(window, view, resistor.instance));
		TEST_ASSERT(waitUntil([&]() { return panel.renderer().title() == QLatin1String("R1") && panel.shownCount(Phasor::Kind::Current) >= 1; }));

		TEST_ASSERT(stop(window));
		TEST_ASSERT(waitUntil([&]() {
			panel.refresh();
			return !panel.renderer().hasValues();
		}));
	}

	// T-178: a new circuit on mains 1~ (230 V): the ammeter P1 and the current path of the wattmeter P2 in series with
	// R1 (100 ohm), the voltmeter P3 and the multimeter P4 (set to V AC in Properties) across R1: each symbol shows its
	// value while simulating (2.30 A, 529 W, 230 V, 230 V) and its Properties row the reading; stopped, the dash.
	TEST_FUNCTION(t178InstrumentsShowValues)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(blank(window));
		ProjectSession& session = window.session();
		// X1 (0,10): L (2,8), N (2,10); P1 (8,10): + (8,8), - (8,12); P2 (8,18): I+ (8,16), I- (8,20), U+ (6,17),
		// U- (6,19); R1 (8,26): (8,24), (8,28); P3 (14,26): + (14,24), - (14,28); P4 (20,26): V (20,24), COM (20,28).
		const Id mains = place(session, kMains1, 0, 10);
		const Id ammeter = place(session, kAmmeter, 8, 10);
		const Id wattmeter = place(session, kWattmeter, 8, 18);
		const Id resistor = place(session, kResistor, 8, 26);
		const Id voltmeter = place(session, kVoltmeter, 14, 26);
		const Id multimeter = place(session, kMultimeter, 20, 26);
		TEST_ASSERT(mains && ammeter && wattmeter && resistor && voltmeter && multimeter);
		TEST_ASSERT(wires(window, { { QPoint(2, 8), QPoint(8, 8) }, { QPoint(8, 12), QPoint(8, 16) }, { QPoint(8, 20), QPoint(8, 24) },
									{ QPoint(8, 24), QPoint(14, 24) }, { QPoint(14, 24), QPoint(20, 24) }, { QPoint(8, 28), QPoint(14, 28) },
									{ QPoint(14, 28), QPoint(20, 28) }, { QPoint(8, 28), QPoint(8, 30), QPoint(4, 30), QPoint(4, 10), QPoint(2, 10) },
									{ QPoint(6, 17), QPoint(6, 12), QPoint(8, 12) }, { QPoint(6, 19), QPoint(6, 28), QPoint(8, 28) } }));
		window.sheetView().fit();
		QApplication::processEvents();

		// The multimeter to V AC in Properties (one step).
		const int before = steps(window);
		TEST_ASSERT(window.session().run(QStringLiteral("tool.select")).ok && selectByClick(window, window.sheetView(), multimeter));
		QComboBox* mode = waitFind<QComboBox>(QStringLiteral("properties.parameter.mode"));
		TEST_ASSERT(mode != nullptr);
		if (mode)
		{
			const int ac = mode->findData(QVariant(1.0));
			TEST_ASSERT(ac >= 0);
			mode->setCurrentIndex(ac >= 0 ? ac : 1);
		}
		TEST_ASSERT(waitUntil([&]() { return numberParameter(window, multimeter, QStringLiteral("mode")) == 1.0; }));
		TEST_COMPARE(steps(window), before + 1);
		session.setSelection({});
		TEST_COMPARE(instrumentText(window, voltmeter), noValueText());

		TEST_ASSERT(start(window));
		TEST_ASSERT(runFor(window, 0.1));
		const std::pair<Id, QString> expected[] = { { ammeter, QStringLiteral("2.30 A") },
													 { wattmeter, QStringLiteral("529 W") },
													 { voltmeter, QStringLiteral("230 V") },
													 { multimeter, QStringLiteral("230 V") } };
		for (const auto& [meter, text] : expected)
		{
			const QString shown = instrumentText(window, meter);
			TEST_ASSERT_M(shown == text, (NewPartsUiTestHelpers::tagOf(window, meter) + QStringLiteral(": ") + shown + QStringLiteral(" expected ") + text).toStdString());
		}

		// The Properties row of the ammeter reads its value.
		SheetView& view = window.sheetView();
		TEST_ASSERT(selectByClick(window, view, ammeter));
		QString row;
		TEST_ASSERT_M(labelShows(QStringLiteral("properties.live.value"), [](const QString& text) {
						  bool ok = false;
						  const double value = text.toDouble(&ok);
						  return ok && std::abs(value - 2.3) < 0.01;
					  }, &row),
					  row.toStdString());

		TEST_ASSERT(stop(window));
		TEST_COMPARE(instrumentText(window, voltmeter), noValueText());
	}

	// T-179: the supply fixture (mains, MCB F1 1+N, power supply T1 230 V AC / 24 V DC with R1 6 ohm): off while F1 is
	// open; a click on F1 switches T1 on (Properties: on true, 4 A); another click off.
	TEST_FUNCTION(t179SupplyFollowsInput)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openFixture(window, fixture("supply/supply.csim")));
		TEST_ASSERT(start(window));
		SheetView& view = window.sheetView();
		view.fit();
		QApplication::processEvents();
		TEST_ASSERT(runFor(window, 0.05));
		const Located f1 = locate(window, QStringLiteral("F1"));
		const Located t1 = locate(window, QStringLiteral("T1"), Keys::kPowerSupply);
		TEST_ASSERT(f1.instance && t1.instance);
		TEST_ASSERT(!flag(window, QStringLiteral("T1.on")));

		TEST_ASSERT(selectByClick(window, view, t1.instance));
		TEST_ASSERT(labelShows(QStringLiteral("properties.live.on"), [](const QString& text) { return text == QLatin1String("false"); }));
		TEST_ASSERT(operate(window, view, f1.instance));
		TEST_ASSERT(runFor(window, 0.05));
		TEST_ASSERT(flag(window, QStringLiteral("F1.closed")) && flag(window, QStringLiteral("T1.on")));
		QString shown;
		TEST_ASSERT_M(labelShows(QStringLiteral("properties.live.on"), [](const QString& text) { return text == QLatin1String("true"); }, &shown), shown.toStdString());
		TEST_ASSERT_M(labelShows(QStringLiteral("properties.live.current"), [](const QString& text) { return text == QLatin1String("4"); }, &shown), shown.toStdString());

		TEST_ASSERT(operate(window, view, f1.instance));
		TEST_ASSERT(runFor(window, 0.05));
		TEST_ASSERT(!flag(window, QStringLiteral("F1.closed")) && !flag(window, QStringLiteral("T1.on")));
		TEST_ASSERT(labelShows(QStringLiteral("properties.live.on"), [](const QString& text) { return text == QLatin1String("false"); }));
		TEST_ASSERT(stop(window));
	}

	// T-182: the latch. Run Until t = 1 s stops at 1.000 s. Pause When > Add Condition K1.output = true; S2 locked
	// down with Shift+click; Run Until 3 s pauses where K1 pulls in and the status bar names the condition. Clear All
	// empties the menu; with S1 locked open, Run Until "K1.output = false" ends where K1 drops. Then a short drawn with the wire tool and
	// Pause When > On a protection trip: Run Until 1 s pauses at G1's trip step, the status bar names G1.
	TEST_FUNCTION(t182RunUntilAndPauseWhen)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openExample(window, QStringLiteral("latch"), 1));
		ProjectSession& session = window.session();
		TEST_ASSERT(start(window));
		TEST_ASSERT(runUntil(window, 1.0));
		TEST_COMPARE_F(now(window), 1.0, 1e-9);
		QLabel* timeField = UnitTest::Gui::find<QLabel>("statusBar.time");
		TEST_ASSERT(timeField && timeField->text().contains(QStringLiteral("1.000")));

		// Pause When > Add Condition: K1.output = true.
		QMenu* menu = window.simulationControls().pauseWhenMenu();
		QAction* add = TimeControlUiTestHelpers::menuAction(menu, QStringLiteral("sim.pauseWhen.add"));
		TEST_ASSERT(add && add->isEnabled());
		if (add)
			add->trigger();
		QDialog* dialog = TimeControlUiTestHelpers::openDialog(QStringLiteral("dialog.pauseWhen"));
		QLineEdit* signal = UnitTest::Gui::find<QLineEdit>("dialog.pauseWhen.signal");
		QLineEdit* value = UnitTest::Gui::find<QLineEdit>("dialog.pauseWhen.value");
		QPushButton* ok = UnitTest::Gui::find<QPushButton>("dialog.pauseWhen.ok");
		TEST_ASSERT(dialog && signal && value && ok);
		if (dialog && signal && value && ok)
		{
			signal->setText(QStringLiteral("K1.output"));
			value->setText(QStringLiteral("true"));
			TEST_ASSERT(UnitTest::Gui::click(ok));
			QApplication::processEvents();
		}
		TimeControlUiTestHelpers::closeDialog(QStringLiteral("dialog.pauseWhen"));
		TEST_COMPARE(session.context().pauseWhen.size(), std::size_t(1));

		// S2 locked down (Shift+click), Run Until 3 s: paused where K1 pulls in.
		SheetView& view = window.sheetView();
		const Located s2 = locate(window, QStringLiteral("S2"));
		const std::optional<QPointF> at = view.viewportPosition(s2.instance);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		ParityTestHelpers::click(view, *at, Qt::ShiftModifier);
		TEST_ASSERT(runUntil(window, 3.0));
		TEST_ASSERT_M(now(window) > 1.0 && now(window) < 1.2, std::to_string(now(window)));
		TEST_ASSERT(flag(window, QStringLiteral("S2.closed")) && flag(window, QStringLiteral("K1.output")));
		QLabel* mode = UnitTest::Gui::find<QLabel>("statusBar.mode");
		TEST_ASSERT_M(mode && mode->text().contains(QStringLiteral("K1.output = true")), mode ? mode->text().toStdString() : "no mode field");
		ParityTestHelpers::click(view, *at);	// releases the lock
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.05));
		TEST_ASSERT(!flag(window, QStringLiteral("S2.closed")));

		// Run Until by signal: K1 drops when S1 (NC) opens; S1 held, the run ends there.
		menu = window.simulationControls().pauseWhenMenu();
		QAction* clear = TimeControlUiTestHelpers::menuAction(menu, QStringLiteral("sim.pauseWhen.clear"));
		TEST_ASSERT(clear && clear->isEnabled());
		if (clear)
			clear->trigger();
		QApplication::processEvents();
		TEST_ASSERT(session.context().pauseWhen.empty());
		const Located s1 = locate(window, QStringLiteral("S1"));
		const std::optional<QPointF> stopAt = view.viewportPosition(s1.instance);
		TEST_ASSERT(stopAt.has_value() && flag(window, QStringLiteral("K1.output")));
		if (stopAt && flag(window, QStringLiteral("K1.output")))
		{
			ParityTestHelpers::click(view, *stopAt, Qt::ShiftModifier);	// S1 locked open
			const double from = now(window);
			TEST_ASSERT(runUntilSignal(window, QStringLiteral("K1.output"), QStringLiteral("false")));
			TEST_ASSERT_M(now(window) > from && now(window) < from + 0.2, std::to_string(now(window)));
			TEST_ASSERT(!flag(window, QStringLiteral("K1.output")));
			ParityTestHelpers::click(view, *stopAt);
		}
		TEST_ASSERT(stop(window));

		// A short drawn with the wire tool, Pause When on a protection trip: paused at G1's trip.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		TEST_ASSERT(drawWire(window, { QPoint(30, 4), QPoint(34, 4), QPoint(34, 20), QPoint(30, 20) }));
		menu = window.simulationControls().pauseWhenMenu();
		QAction* trip = TimeControlUiTestHelpers::menuAction(menu, QStringLiteral("sim.pauseWhen.protectionTrip"));
		TEST_ASSERT(trip && !trip->isChecked());
		if (trip)
			trip->trigger();
		TEST_ASSERT(start(window));
		TEST_ASSERT(runUntil(window, 1.0));
		TEST_ASSERT_M(now(window) > 0.0 && now(window) < 0.1, std::to_string(now(window)));
		TEST_ASSERT(flag(window, QStringLiteral("G1.tripped")));
		mode = UnitTest::Gui::find<QLabel>("statusBar.mode");
		TEST_ASSERT_M(mode && mode->text().contains(QStringLiteral("G1")), mode ? mode->text().toStdString() : "no mode field");
		menu = window.simulationControls().pauseWhenMenu();
		trip = TimeControlUiTestHelpers::menuAction(menu, QStringLiteral("sim.pauseWhen.protectionTrip"));
		if (trip && trip->isChecked())
			trip->trigger();
		TEST_ASSERT(stop(window));
	}

	// T-183: the latch: Take Snapshot at 0.2 s; S2 pressed with the mouse pulls K1 in and it holds itself; restoring the
	// snapshot from Restore's menu brings back 0.2 s with S2 open and K1 off.
	TEST_FUNCTION(t183SnapshotRestores)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		using SnapshotsUiTestHelpers::entryOf;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openExample(window, QStringLiteral("latch"), 1));
		QToolButton* take = UnitTest::Gui::find<QToolButton>("ribbon.sim.snapshot");
		QToolButton* restore = UnitTest::Gui::find<QToolButton>("ribbon.sim.restore");
		QMenu* menu = UnitTest::Gui::find<QMenu>("menu.sim.restore");
		TEST_ASSERT(take && restore && menu);
		if (!take || !restore || !menu)
			return;
		TEST_ASSERT(start(window));
		TEST_ASSERT(runUntil(window, 0.2));
		TEST_ASSERT(LatchSliceTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.simulation")));
		TEST_ASSERT(take->isEnabled() && UnitTest::Gui::click(take));
		QApplication::processEvents();
		QAction* entry = entryOf(menu, 0);
		TEST_ASSERT(entry != nullptr && restore->isEnabled());
		if (!entry)
			return;
		TEST_COMPARE(entry->text(), QString("t = 0.200 s"));

		SheetView& view = window.sheetView();
		TEST_ASSERT(hold(window, view, locate(window, QStringLiteral("S2")).instance, 0.1));
		TEST_ASSERT(runFor(window, 0.3));
		TEST_ASSERT(flag(window, QStringLiteral("K1.output")) && !flag(window, QStringLiteral("S2.closed")));

		entry = entryOf(menu, 0);
		TEST_ASSERT(entry != nullptr);
		if (!entry)
			return;
		entry->trigger();
		QApplication::processEvents();
		TEST_COMPARE_F(now(window), 0.2, 1e-9);
		TEST_ASSERT(!flag(window, QStringLiteral("S2.closed")) && !flag(window, QStringLiteral("K1.output")));
		TEST_ASSERT(runFor(window, 0.1));
		TEST_ASSERT(!flag(window, QStringLiteral("K1.output")));
		TEST_ASSERT(stop(window));
	}

	// T-180/T-181: a supply, a potentiometer and a lamp: while running, G1 clicked shows its voltage as a tunable row;
	// 12 V there halves the supply voltage at the next step; R1 clicked shows its wiper position, 40 % there moves it;
	// neither is a document change.
	TEST_FUNCTION(t181TunableEditWhileRunning)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(show(window));
		const Id potentiometer = TunableUiTestHelpers::potentiometerCircuit(window);
		TEST_ASSERT(potentiometer != 0);
		ProjectSession& session = window.session();
		SheetView& view = window.sheetView();
		view.fit();
		const int before = steps(window);
		const bool clean = session.isClean();
		TEST_ASSERT(start(window));
		TEST_ASSERT(runFor(window, 0.1));
		TEST_COMPARE_F(read(window, QStringLiteral("G1.L+")).toDouble(), 24.0, 1e-6);
		const double lamp = read(window, QStringLiteral("P1.X1.i")).toDouble();
		TEST_ASSERT(std::abs(lamp) > 1e-6);

		const Located g1 = locate(window, QStringLiteral("G1"));
		TEST_ASSERT(selectByClick(window, view, g1.instance));
		QDoubleSpinBox* voltage = waitFind<QDoubleSpinBox>(QStringLiteral("properties.parameter.voltage"));
		TEST_ASSERT(voltage && voltage->isEnabled());
		if (voltage)
			voltage->setValue(12.0);
		QApplication::processEvents();
		TEST_ASSERT(runFor(window, 0.1));
		TEST_COMPARE_F(read(window, QStringLiteral("G1.L+")).toDouble(), 12.0, 1e-6);
		TEST_ASSERT(std::abs(read(window, QStringLiteral("P1.X1.i")).toDouble()) < std::abs(lamp));

		TEST_ASSERT(selectByClick(window, view, potentiometer));
		QDoubleSpinBox* position = waitFind<QDoubleSpinBox>(QStringLiteral("properties.analog.position"));
		TEST_ASSERT(position && position->isEnabled());
		if (position)
			position->setValue(40.0);
		QApplication::processEvents();
		TEST_ASSERT(runFor(window, 0.1));
		TEST_COMPARE_F(read(window, TunableUiTestHelpers::tagOf(window, potentiometer) + QStringLiteral(".position")).toDouble(), 40.0, 1e-9);
		TEST_COMPARE(steps(window), before);
		TEST_COMPARE(session.isClean(), clean);
		TEST_ASSERT(stop(window));
	}

	// T-189: the component browser lists Motor DC and Motor 1~ under Loads; each placed from its tile is a motor with
	// its own terminals (A1-A2, U1-U2), tagged M1 and M2.
	TEST_FUNCTION(t189MotorSplitInBrowser)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		using namespace M4AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window) && withoutFrame(window));
		TEST_ASSERT(browserAndView(window));
		ComponentBrowser& browser = window.componentBrowser();
		QWidget* loads = browser.section(QStringLiteral("domain:electrical/loads"));
		QToolButton* dc = browser.tile(kMotorDc);
		QToolButton* ac = browser.tile(kMotor1);
		TEST_ASSERT(loads && dc && ac);
		if (!loads || !dc || !ac)
			return;
		TEST_ASSERT(loads->isAncestorOf(dc) && loads->isAncestorOf(ac));
		TEST_ASSERT(dc->property("name").toString() != ac->property("name").toString());

		const std::pair<QString, QStringList> motors[] = { { kMotorDc, { "A1", "A2" } }, { kMotor1, { "U1", "U2" } } };
		int x = 20;
		for (const auto& [definition, pins] : motors)
		{
			TEST_ASSERT(armFromBrowser(window, definition));
			ComponentBrowserTestHelpers::clickGrid(window.sheetView(), QPointF(x, 20));
			const Id placed = ComponentBrowserTestHelpers::instanceAt(window, QPoint(x, 20));
			TEST_ASSERT(placed != 0);
			TEST_COMPARE(ComponentBrowserTestHelpers::definitionAt(window, QPoint(x, 20)), QUuid::fromString(definition));
			const Project& project = window.session().context().project;
			const Definition* part = project.definition(QUuid::fromString(definition));
			QStringList names;
			if (part)
				for (const PinDecl& pin : pinsOf(project, *part))
					names.append(pin.name);
			TEST_COMPARE(names, pins);
			if (placed)
				TEST_COMPARE(tagOf(*rootBlock(window), placed), x == 20 ? QString("M1") : QString("M2"));
			UnitTest::Gui::keyClick(&window.sheetView(), Qt::Key_Escape);
			x += 12;
		}
	}

	// T-190: the star-delta example opened from File > Open Example: the timer's contacts (T1 at 50,35 and 58,35) draw the
	// delay mark left of the blade in the sheet view; K2's NC contact (a coil's, at 58,40) does not.
	TEST_FUNCTION(t190DelayMarkOnTimerContacts)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openExample(window, QStringLiteral("stardelta"), 1));
		SheetView& view = window.sheetView();
		view.setTheme(Theme::Kind::Light);
		view.fitRect(QRectF(46, 31, 16, 12));
		QApplication::processEvents();
		const QColor ink = Theme::get(Theme::Kind::Light).ink;
		const auto markInk = [&](const QPointF& contact) { return inkIn(view, QRectF(contact.x() - 0.95, contact.y() - 0.15, 0.35, 0.4), ink); };
		const int timerNo = markInk(QPointF(58, 35));
		const int coilNc = markInk(QPointF(58, 40));
		TEST_ASSERT_M(timerNo >= 10, "T1 NO: " + std::to_string(timerNo));
		TEST_ASSERT_M(coilNc <= 2, "K2 NC: " + std::to_string(coilNc));
		// The break contacts' blade lies elsewhere: T1's NC carries more ink left of its blade than K2's NC (the same
		// symbol, coil-driven) in the same place.
		const auto leftInk = [&](const QPointF& contact) { return inkIn(view, QRectF(contact.x() - 1.5, contact.y() - 1.0, 1.4, 2.0), ink); };
		const int timerNcLeft = leftInk(QPointF(50, 35));
		const int coilNcLeft = leftInk(QPointF(58, 40));
		TEST_ASSERT_M(timerNcLeft >= coilNcLeft + 10, "T1 NC " + std::to_string(timerNcLeft) + " vs K2 NC " + std::to_string(coilNcLeft));
	}

	// T-191: the latch: SVG and PNG exported from the File tab while K1 holds itself in a simulation equal the ones
	// exported in edit mode (the rest position), and the simulation keeps its time and state.
	TEST_FUNCTION(t191ExportAtRestWhileRunning)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(openExample(window, QStringLiteral("latch"), 1));
		ExportTools* tools = window.findChild<ExportTools*>(QStringLiteral("exportTools"));
		TEST_ASSERT(tools != nullptr);
		if (!tools)
			return;
		QString answer;
		tools->setFilePrompt([&answer](const QString&, const QString&) { return answer; });
		const auto exportAs = [&](const QString& name, const char* command) {
			answer = dir.filePath(name);
			UnitTest::Gui::triggerAction(window.actionHub().action(QString::fromLatin1(command)));
			QApplication::processEvents();
			return answer;
		};
		const QByteArray svgAtRest = contentOf(exportAs(QStringLiteral("rest.svg"), "file.exportSvg"));
		const QImage pngAtRest(exportAs(QStringLiteral("rest.png"), "file.exportPng"));
		TEST_ASSERT(svgAtRest.contains("<svg") && !pngAtRest.isNull());

		TEST_ASSERT(start(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(hold(window, view, locate(window, QStringLiteral("S2")).instance, 0.1));
		TEST_ASSERT(runFor(window, 0.1));
		TEST_ASSERT(flag(window, QStringLiteral("K1.output")));
		const double time = now(window);

		const QByteArray svgLive = contentOf(exportAs(QStringLiteral("live.svg"), "file.exportSvg"));
		const QImage pngLive(exportAs(QStringLiteral("live.png"), "file.exportPng"));
		TEST_ASSERT(!svgLive.isEmpty() && svgLive == svgAtRest);
		TEST_ASSERT(!pngLive.isNull() && pngLive == pngAtRest);
		TEST_COMPARE(now(window), time);
		TEST_ASSERT(flag(window, QStringLiteral("K1.output")));
		TEST_ASSERT(stop(window));
	}

	// The M5 done-when from a clean start (T-174): File > Open Example > stardelta-doc with its seven Scope lanes; Q0
	// and F1 switched on by clicks on the Power sheet, S1 pressed on the Control sheet; Run Until 4 s: delta. M1 clicked
	// and its load set to 1.5 in Properties; Run Until 215 s: Q0 tripped thermally (not yet at 195 s), Q1, Q3 and K1
	// dropped, the fault lamp P4 lit, Messages lists the trip. The Scope (shown from the ribbon) reads star, delta and
	// the trip; its Export button writes the SVG. Q0 cooled (Run Until 250 s), a click switches it on again.
	TEST_FUNCTION(doneWhenOverloadTripsQ0InScope)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		ScopePanel& scope = window.scopePanel();
		TEST_COMPARE(scope.signalNames(), kSavedLanes);

		const Located q0 = locate(window, QStringLiteral("Q0"), Keys::kProtection);
		const Located f1 = locate(window, QStringLiteral("F1"), Keys::kProtection);
		const Located s1 = locate(window, QStringLiteral("S1"), Keys::kContact);
		const Located m1 = locate(window, QStringLiteral("M1"), Keys::kMotor3);
		TEST_ASSERT(q0.instance && f1.instance && s1.instance && m1.instance);
		TEST_ASSERT(start(window));

		SheetView* power = showSheetId(window, q0.sheet);
		TEST_ASSERT(power != nullptr);
		if (!power)
			return;
		TEST_ASSERT(operate(window, *power, q0.instance));
		SheetView* view = showSheetId(window, f1.sheet);
		TEST_ASSERT(view && operate(window, *view, f1.instance));
		TEST_ASSERT(flag(window, QStringLiteral("Q0.closed")) && flag(window, QStringLiteral("F1.closed")));
		view = showSheetId(window, s1.sheet);
		TEST_ASSERT(view && hold(window, *view, s1.instance, 0.1));
		TEST_ASSERT(runUntil(window, 1.0));
		TEST_COMPARE(read(window, QStringLiteral("M1.mode")).toString(), QString("star"));
		TEST_ASSERT(runUntil(window, 4.0));
		TEST_COMPARE(read(window, QStringLiteral("M1.mode")).toString(), QString("delta"));
		TEST_ASSERT(flag(window, QStringLiteral("Q0.closed")) && !flag(window, QStringLiteral("P4.on")));

		// M1's load to 1.5 in Properties.
		view = showSheetId(window, m1.sheet);
		TEST_ASSERT(view && selectByClick(window, *view, m1.instance));
		QDoubleSpinBox* load = waitFind<QDoubleSpinBox>(QStringLiteral("properties.parameter.load"));
		TEST_ASSERT(load && load->isEnabled());
		if (load)
			load->setValue(1.5);
		QApplication::processEvents();

		TEST_ASSERT(runUntil(window, 195.0));
		TEST_ASSERT(!flag(window, QStringLiteral("Q0.tripped")) && flag(window, QStringLiteral("Q3.output")));
		TEST_ASSERT(runUntil(window, 215.0));
		TEST_ASSERT(flag(window, QStringLiteral("Q0.tripped")) && !flag(window, QStringLiteral("Q0.closed")));
		TEST_COMPARE(read(window, QStringLiteral("Q0.cause")).toString(), QString("thermal"));
		for (const char* signal : { "Q1.output", "Q3.output", "K1.output", "M1.on" })
			TEST_ASSERT_M(!flag(window, QString::fromLatin1(signal)), signal);
		TEST_ASSERT(flag(window, QStringLiteral("P4.on")));
		TEST_ASSERT(waitUntil([]() { return messageRows(QStringLiteral("runtime.protectionTripped")) >= 1; }));

		// The Scope from the ribbon: star, delta, the trip; Export writes the SVG.
		TEST_ASSERT(LatchSliceTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.simulation")));
		QToolButton* scopeButton = UnitTest::Gui::find<QToolButton>("ribbon.simulation.view.panel.scope");
		TEST_ASSERT(scopeButton != nullptr && UnitTest::Gui::click(scopeButton));
		TEST_ASSERT(waitUntil([&scope]() { return scope.isVisible(); }));
		scope.refresh();
		const TraceRenderer* renderer = scope.renderer();
		const int mode = int(scope.signalNames().indexOf(QStringLiteral("M1.mode")));
		const int tripped = int(scope.signalNames().indexOf(QStringLiteral("Q0.tripped")));
		TEST_ASSERT(renderer != nullptr && mode >= 0 && tripped >= 0);
		if (renderer && mode >= 0 && tripped >= 0)
		{
			TEST_COMPARE(renderer->valueText(mode, 2.0), QString("star"));
			TEST_COMPARE(renderer->valueText(mode, 100.0), QString("delta"));
			TEST_ASSERT(renderer->valueText(tripped, 100.0) != renderer->valueText(tripped, 214.0));
		}
		const QString svg = dir.filePath(QStringLiteral("sd-timing.svg"));
		scope.setFilePrompt([&svg](const QString&) { return svg; });
		QToolButton* exportButton = UnitTest::Gui::find<QToolButton>("scope.exportButton");
		TEST_ASSERT(exportButton && exportButton->isEnabled() && UnitTest::Gui::click(exportButton));
		const QByteArray bytes = contentOf(svg);
		TEST_ASSERT(bytes.contains("<svg") && bytes.contains("Q0.tripped") && bytes.contains("delta"));

		// Reset by hand once cooled.
		TEST_ASSERT(runUntil(window, 250.0));
		power = showSheetId(window, q0.sheet);
		TEST_ASSERT(power && operate(window, *power, q0.instance));
		TEST_ASSERT(flag(window, QStringLiteral("Q0.closed")) && !flag(window, QStringLiteral("Q0.tripped")));
		TEST_ASSERT(stop(window));
	}

	// The M5 done-when, control-circuit short (T-174 fixture stardelta-short): Q0 and F1 switched on by clicks, the
	// test switch S9 closed by a click shorts L+ to M: F1 (C 2 A) trips magnetically, P1 goes dark, Q0 stays closed. S9
	// opened again, a click switches F1 on.
	TEST_FUNCTION(doneWhenControlShortTripsF1)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(openFixture(window, fixture("stardelta-short.csim")));
		const Located q0 = locate(window, QStringLiteral("Q0"), Keys::kProtection);
		const Located f1 = locate(window, QStringLiteral("F1"), Keys::kProtection);
		const Located s9 = locate(window, QStringLiteral("S9"), Keys::kContact);
		TEST_ASSERT(q0.instance && f1.instance && s9.instance);
		TEST_ASSERT(start(window));
		SheetView* view = showSheetId(window, q0.sheet);
		TEST_ASSERT(view && operate(window, *view, q0.instance));
		view = showSheetId(window, f1.sheet);
		TEST_ASSERT(view && operate(window, *view, f1.instance));
		TEST_ASSERT(runFor(window, 0.3));
		TEST_ASSERT(flag(window, QStringLiteral("F1.closed")) && flag(window, QStringLiteral("P1.on")));

		view = showSheetId(window, s9.sheet);
		TEST_ASSERT(view && operate(window, *view, s9.instance));
		TEST_ASSERT(runFor(window, 0.1));
		TEST_ASSERT(flag(window, QStringLiteral("S9.closed")));
		TEST_ASSERT(flag(window, QStringLiteral("F1.tripped")) && !flag(window, QStringLiteral("F1.closed")));
		TEST_COMPARE(read(window, QStringLiteral("F1.cause")).toString(), QString("magnetic"));
		TEST_ASSERT(!flag(window, QStringLiteral("P1.on")));
		TEST_ASSERT(flag(window, QStringLiteral("Q0.closed")) && !flag(window, QStringLiteral("Q0.tripped")));

		TEST_ASSERT(view && operate(window, *view, s9.instance));
		TEST_ASSERT(!flag(window, QStringLiteral("S9.closed")));
		view = showSheetId(window, f1.sheet);
		TEST_ASSERT(view && operate(window, *view, f1.instance));
		TEST_ASSERT(runFor(window, 0.1));
		TEST_ASSERT(flag(window, QStringLiteral("F1.closed")) && !flag(window, QStringLiteral("F1.tripped")));
		TEST_ASSERT(flag(window, QStringLiteral("P1.on")));
		TEST_ASSERT(stop(window));
	}

	// I-048 (was the gap "RCD test button cannot be pressed in a running simulation without binding a key first"): the
	// RCD's test button has no default binding, yet the operate context menu lists it by its label next to "Switch on
	// and off by hand"; choosing it is a short press (0.2 s of simulated time) that trips the switched-on RCD, without a
	// document change; the action is released afterwards. The menu is deleted before the test goes on.
	TEST_FUNCTION(gapRcdTestButtonWithoutBinding)
	{
		TEST_START;
		using namespace M5AcceptanceTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(blank(window));
		ProjectSession& session = window.session();
		// As in t171RcdTripsAndResets, without the fault button: mains 1~ X1 (30,32), the RCD (38,32) on L and N.
		const Id mains = place(session, kMains1, 30, 32);
		const Id rcd = place(session, kRcd2, 38, 32);
		TEST_ASSERT(mains && rcd);
		TEST_ASSERT(wires(window, { { QPoint(32, 30), QPoint(38, 30) }, { QPoint(32, 32), QPoint(34, 32), QPoint(34, 26), QPoint(40, 26), QPoint(40, 30) } }));
		window.sheetView().fit();
		const QString f = NewPartsUiTestHelpers::tagOf(window, rcd);
		const Definition* part = session.context().project.definition(QUuid::fromString(kRcd2));
		TEST_ASSERT(part != nullptr);
		if (!part)
			return;
		const auto test = std::find_if(part->actions.begin(), part->actions.end(), [](const ActionDecl& action) { return action.key == QLatin1String("test"); });
		TEST_ASSERT(test != part->actions.end() && test->defaultBinding.empty());	// still unbound: the menu is the way
		if (test == part->actions.end())
			return;

		TEST_ASSERT(start(window));
		SheetView& view = window.sheetView();
		TEST_ASSERT(runFor(window, 0.05));
		TEST_ASSERT(operate(window, view, rcd));
		TEST_ASSERT(flag(window, f + ".closed") && !flag(window, f + ".tripped"));
		const int before = steps(window);
		const bool clean = session.isClean();

		OperateTool* tool = dynamic_cast<OperateTool*>(&view.tool());
		const Instance* placed = rootBlock(window) ? rootBlock(window)->instance(rcd) : nullptr;
		TEST_ASSERT(tool != nullptr && placed != nullptr);
		if (!tool || !placed)
			return;
		QMenu* menu = tool->contextMenu(view, view.toViewport(instanceBounds(session.context().project, *placed).center()));
		TEST_ASSERT(menu != nullptr);
		QAction* press = ScopeUiTestHelpers::actionNamed(menu, QStringLiteral("operate.menu.action.test"));
		TEST_ASSERT(press != nullptr);
		TEST_ASSERT(ScopeUiTestHelpers::actionNamed(menu, QStringLiteral("operate.menu.action.switchManual")) != nullptr);
		TEST_ASSERT(ScopeUiTestHelpers::actionNamed(menu, QStringLiteral("operate.menu.scope")) != nullptr);
		if (press)
		{
			TEST_COMPARE(press->text(), localized(test->label, uiLanguage()));
			press->trigger();
		}
		delete menu;
		QApplication::processEvents();

		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.05));
		TEST_ASSERT(flag(window, f + ".test"));	// still held
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.25));
		TEST_ASSERT(flag(window, f + ".tripped") && !flag(window, f + ".closed"));
		TEST_ASSERT(!flag(window, f + ".test"));	// released after the short press
		TEST_COMPARE(steps(window), before);		// no document change
		TEST_COMPARE(session.isClean(), clean);
		TEST_ASSERT(stop(window));
	}
};

TEST_INSTANTIATE(TST_m5Acceptance);
