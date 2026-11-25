// @file TST_tunableUi.h
// @brief Changing values while running (T-181). (a) stardelta-doc: the motor load raised in Properties while running
// makes Q0 trip about 200 s later, with no document change and no undo step. (b) Q0's current setting Ir through
// Properties stays within 17-22 A; a non-tunable row (M1 rated current) is read-only and says why. (c) A potentiometer
// in series with a lamp: the mouse wheel over it steps its position (the status bar shows the value), the lamp current
// follows, and its Properties row sets the position. (d) A key pair bound in Properties steps the position up and down.
// (e) T-193: the start value row in edit mode sets where the simulation starts, one undo step.
// Unthreaded; no sleeps; no dialog opens.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m4Helpers.h"
#include "tests/TST_propertiesPanel.h"
#include "tests/TST_simulationUi.h"
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QKeySequenceEdit>
#include <QPushButton>
#include <QWheelEvent>

namespace TunableUiTestHelpers
{
	using namespace CircuitSimulator;

	const QString kSupply = QStringLiteral("4b09b051-b238-513a-9539-39ffd9d43662");
	const QString kLamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");
	const QString kPotentiometer = QStringLiteral("ff866c99-ebce-58c1-9f17-30ce6c85e26b");
	constexpr Id kMotor = 29;	// M1 of stardelta-doc
	constexpr Id kProtection = 138;	// Q0 of stardelta-doc (17-22 A)

	inline QVariant read(ProjectSession& session, const QString& signal)
	{
		return session.run(QStringLiteral("query.signal"), { { "signal", signal } }).data;
	}

	inline bool advance(ProjectSession& session, double seconds)
	{
		const bool ok = session.run(QStringLiteral("sim.advance"), { { "seconds", seconds } }).ok;
		QApplication::processEvents();
		return ok;
	}

	inline QVariantList points(std::initializer_list<QPoint> at)
	{
		QVariantList list;
		for (const QPoint& p : at)
			list.append(QVariant(QVariantList{ p.x(), p.y() }));
		return list;
	}

	inline Id place(ProjectSession& session, const QString& definition, int x, int y)
	{
		return session.run(QStringLiteral("edit.place"), { { "definition", definition }, { "x", x }, { "y", y } }).data.toULongLong();
	}

	// The tag of `instance`'s device ("R1").
	inline QString tagOf(MainWindow& window, Id instance)
	{
		const Definition* block = PropertiesPanelTestHelpers::rootBlock(window);
		const Instance* placed = block ? block->instance(instance) : nullptr;
		const Device* device = placed ? block->device(placed->device()) : nullptr;
		return device ? device->tag : QString();
	}

	// A new project: the DC supply G1, the potentiometer R1 (1 to L+, the wiper 2 to the lamp) and the lamp P1 back to
	// M; the Properties panel shown. Returns the potentiometer's id; 0 on failure.
	inline Id potentiometerCircuit(MainWindow& window)
	{
		ProjectSession& session = window.session();
		if (!window.actionHub().run(QStringLiteral("file.new")).ok)
			return 0;
		const Id supply = place(session, kSupply, 10, 10);	// L+ (10,8), M (10,12)
		const Id potentiometer = place(session, kPotentiometer, 20, 10);	// 1 (20,8), 2 (22,10), 3 (20,12)
		const Id lamp = place(session, kLamp, 30, 14);	// X1 (30,12), X2 (30,16)
		if (!supply || !potentiometer || !lamp)
			return 0;
		for (const QVariantList& wire : { points({ QPoint(10, 8), QPoint(20, 8) }), points({ QPoint(22, 10), QPoint(30, 10), QPoint(30, 12) }),
										  points({ QPoint(30, 16), QPoint(10, 16), QPoint(10, 12) }) })
			if (!session.run(QStringLiteral("edit.addWire"), { { "points", wire } }).ok)
				return 0;
		if (!session.run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok)
			return 0;
		QApplication::processEvents();
		return potentiometer;
	}

	// Wheel notches at a viewport point of the sheet view.
	inline void wheelAt(SheetView& view, const QPointF& position, int notches)
	{
		QWheelEvent event(position, view.mapToGlobal(position), QPoint(), QPoint(0, notches * 120), Qt::NoButton, Qt::NoModifier,
						  Qt::NoScrollPhase, false);
		QApplication::sendEvent(&view, &event);
	}

	// Runs star-delta up to delta at about 5 s (as TST_m5DoneWhen).
	inline bool runToDelta(ProjectSession& session)
	{
		bool ok = session.run(QStringLiteral("sim.start")).ok;
		for (const char* target : { "F1.switchManual", "Q0.switchManual" })
		{
			ok = ok && session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true }, { "time", 0.0 } }).ok;
			ok = ok && session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", false }, { "time", 0.01 } }).ok;
		}
		ok = ok && session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", true }, { "time", 0.1 } }).ok;
		ok = ok && session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", false }, { "time", 0.2 } }).ok;
		ok = ok && session.run(QStringLiteral("sim.advance"), { { "signal", "M1.mode" }, { "value", "delta" }, { "to", 5.0 } }).ok;
		ok = ok && session.run(QStringLiteral("sim.advance"), { { "to", 4.0 } }).ok;
		QApplication::processEvents();
		return ok && read(session, "M1.mode").toString() == QLatin1String("delta");
	}

	// The amount of the last applied SetParameter stimulus of `key`; NaN when there is none.
	inline double lastSet(ProjectSession& session, const QString& key)
	{
		const std::vector<Stimulus> log = session.context().runner ? session.context().runner->stimulusLog() : std::vector<Stimulus>();
		for (auto it = log.rbegin(); it != log.rend(); ++it)
			if (it->kind == Stimulus::Kind::SetParameter && it->action == key)
				return it->amount;
		return std::numeric_limits<double>::quiet_NaN();
	}
}

class TST_tunableUi : public UnitTest::Test
{
	TEST_CLASS(TST_tunableUi)
public:
	TST_tunableUi()
		: Test("TST_tunableUi")
	{
		ADD_TEST(TST_tunableUi::motorLoadTripsLater);
		ADD_TEST(TST_tunableUi::currentSettingAndReadOnlyRow);
		ADD_TEST(TST_tunableUi::wheelOverPotentiometer);
		ADD_TEST(TST_tunableUi::keyPairBinding);
		ADD_TEST(TST_tunableUi::startValueRow);
	}

private:
	TEST_FUNCTION(motorLoadTripsLater)
	{
		TEST_START;
		using namespace TunableUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		const int steps = session.undoStack().count();
		const bool clean = session.isClean();
		TEST_ASSERT(runToDelta(session));
		TEST_ASSERT(read(session, "Q0.closed").toBool());

		// M1's load in Properties: a spin box (0 to 1.5); 1.5 runs sim.setParameter.
		QDoubleSpinBox* load = PropertiesPanelTestHelpers::selectAndFind<QDoubleSpinBox>(window, kMotor, QStringLiteral("properties.parameter.load"));
		TEST_ASSERT(load != nullptr);
		if (!load)
			return;
		TEST_ASSERT(load->isEnabled());
		TEST_COMPARE_F(load->value(), 1.0, 1e-9);
		TEST_COMPARE_F(load->maximum(), 1.5, 1e-9);
		load->setValue(1.5);
		QApplication::processEvents();
		TEST_ASSERT(advance(session, 0.01));	// applied at the next step
		TEST_COMPARE_F(lastSet(session, QStringLiteral("load")), 1.5, 1e-9);

		// Q0 trips thermally about 200 s later.
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "to", 195.0 } }).ok);
		TEST_ASSERT(!read(session, "Q0.tripped").toBool());
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "signal", "Q0.tripped" }, { "value", true }, { "to", 215.0 } }).ok);
		const double tripAt = session.context().runner ? session.context().runner->frame()->time : -1.0;
		TEST_ASSERT_M(tripAt > 199.0 && tripAt < 210.0, std::to_string(tripAt));
		TEST_ASSERT(read(session, "Q0.tripped").toBool());

		// No document change, no undo step; the spin box still shows the value set.
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_COMPARE(session.isClean(), clean);
		load = UnitTest::Gui::find<QDoubleSpinBox>("properties.parameter.load");
		TEST_ASSERT(load && std::abs(load->value() - 1.5) < 1e-9);
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();
	}

	TEST_FUNCTION(currentSettingAndReadOnlyRow)
	{
		TEST_START;
		using namespace TunableUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(M4TestHelpers::openStarDeltaDoc(window));
		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();

		// Q0's Ir: within 17-22 A; 17 is set, 25 is held at 22.
		QWidget* field = PropertiesPanelTestHelpers::selectAndFind<QWidget>(window, kProtection, QStringLiteral("properties.parameter.currentSetting"));
		TEST_ASSERT(field != nullptr && field->isEnabled());
		QDoubleSpinBox* ir = qobject_cast<QDoubleSpinBox*>(field);
		TEST_ASSERT_M(ir != nullptr, "a spin box");
		if (!ir)
			return;
		TEST_COMPARE_F(ir->minimum(), 17.0, 1e-9);
		TEST_COMPARE_F(ir->maximum(), 22.0, 1e-9);
		TEST_COMPARE_F(ir->value(), 21.5, 1e-9);
		ir->setValue(17.0);
		QApplication::processEvents();
		TEST_ASSERT(advance(session, 0.01));
		TEST_COMPARE_F(lastSet(session, QStringLiteral("currentSetting")), 17.0, 1e-9);
		ir->setValue(25.0);
		QApplication::processEvents();
		TEST_COMPARE_F(ir->value(), 22.0, 1e-9);
		TEST_ASSERT(advance(session, 0.01));
		TEST_COMPARE_F(lastSet(session, QStringLiteral("currentSetting")), 22.0, 1e-9);
		TEST_ASSERT(advance(session, 0.1));

		// M1's rated current is not tunable: read-only, with the reason in its tooltip.
		QWidget* rated = PropertiesPanelTestHelpers::selectAndFind<QWidget>(window, kMotor, QStringLiteral("properties.parameter.ratedCurrent"));
		TEST_ASSERT(rated != nullptr);
		if (rated)
		{
			TEST_ASSERT(!rated->isEnabled());
			TEST_ASSERT_M(rated->toolTip().contains(QStringLiteral("Not tunable")), rated->toolTip().toStdString());
		}
		QWidget* load = UnitTest::Gui::find<QWidget>("properties.parameter.load");
		TEST_ASSERT(load && load->isEnabled());
		TEST_COMPARE(session.undoStack().count(), steps);
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();
	}

	TEST_FUNCTION(wheelOverPotentiometer)
	{
		TEST_START;
		using namespace TunableUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ProjectSession& session = window.session();
		session.setThreaded(false);
		const Id potentiometer = potentiometerCircuit(window);
		TEST_ASSERT(potentiometer != 0);
		const QString r = tagOf(window, potentiometer);
		TEST_ASSERT(!r.isEmpty());
		const QString position = r + QStringLiteral(".position");
		const QString lampCurrent = QStringLiteral("P1.X1.i");
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(advance(session, 0.1));
		const int steps = session.undoStack().count();
		const double start = read(session, position).toDouble();
		const double before = read(session, lampCurrent).toDouble();
		TEST_ASSERT_M(std::abs(before) > 1e-9, std::to_string(before));

		// One notch up over R1: one step up, the value in the status bar; the lamp current changes.
		SheetView& view = window.sheetView();
		const std::optional<QPointF> at = view.viewportPosition(r);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		wheelAt(view, *at, 1);
		TEST_ASSERT_M(window.status().currentMessage().contains(QStringLiteral("%")), window.status().currentMessage().toStdString());
		TEST_ASSERT(advance(session, 0.1));
		TEST_COMPARE_F(read(session, position).toDouble(), start + 1.0, 1e-9);
		const double after = read(session, lampCurrent).toDouble();
		TEST_ASSERT_M(std::abs(after - before) > 1e-9, std::to_string(before) + " -> " + std::to_string(after));

		// Two notches down: two steps down (held at the minimum).
		wheelAt(view, *at, -2);
		TEST_ASSERT(advance(session, 0.1));
		TEST_COMPARE_F(read(session, position).toDouble(), std::max(0.0, start - 1.0), 1e-9);

		// The Properties row of the action sets the position.
		QDoubleSpinBox* row = PropertiesPanelTestHelpers::selectAndFind<QDoubleSpinBox>(window, potentiometer, QStringLiteral("properties.analog.position"));
		TEST_ASSERT(row != nullptr && row->isEnabled());
		if (row)
		{
			TEST_COMPARE_F(row->maximum(), 100.0, 1e-9);
			row->setValue(40.0);
			QApplication::processEvents();
			TEST_ASSERT(advance(session, 0.1));
			TEST_COMPARE_F(read(session, position).toDouble(), 40.0, 1e-9);
		}
		TEST_COMPARE(session.undoStack().count(), steps);
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();
	}

	TEST_FUNCTION(keyPairBinding)
	{
		TEST_START;
		using namespace TunableUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ProjectSession& session = window.session();
		session.setThreaded(false);
		const Id potentiometer = potentiometerCircuit(window);
		TEST_ASSERT(potentiometer != 0);
		const QString position = tagOf(window, potentiometer) + QStringLiteral(".position");

		// Properties: "Add key pair", F7 raises and F8 lowers; one edit once both keys are set.
		const int steps = session.undoStack().count();
		QPushButton* add = PropertiesPanelTestHelpers::selectAndFind<QPushButton>(window, potentiometer, QStringLiteral("properties.action.position.add"));
		TEST_ASSERT(add != nullptr && UnitTest::Gui::click(add));
		QKeySequenceEdit* up = PropertiesPanelTestHelpers::waitFind<QKeySequenceEdit>(QStringLiteral("properties.action.position.1.key"));
		TEST_ASSERT(up != nullptr && UnitTest::Gui::keyClick(up, Qt::Key_F7));
		const auto bound = [&]() {
			const Definition* block = PropertiesPanelTestHelpers::rootBlock(window);
			const Instance* instance = block ? block->instance(potentiometer) : nullptr;
			const auto found = instance ? instance->actions.find(QStringLiteral("position")) : decltype(instance->actions.end())();
			return instance && found != instance->actions.end() && found->second.size() == 2 && found->second.at(1).keyDown == QLatin1String("F8")
				   && found->second.at(1).key == QLatin1String("F7");
		};
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			QKeySequenceEdit* found = UnitTest::Gui::find<QKeySequenceEdit>("properties.action.position.1.keyDown");
			return found && found->isVisible() && UnitTest::Gui::find<QKeySequenceEdit>("properties.action.position.1.key")->keySequence() == QKeySequence(Qt::Key_F7);
		}));
		TEST_ASSERT(!bound());	// the pair is not complete yet
		QKeySequenceEdit* down = UnitTest::Gui::find<QKeySequenceEdit>("properties.action.position.1.keyDown");
		TEST_ASSERT(down != nullptr && UnitTest::Gui::keyClick(down, Qt::Key_F8));
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			return bound();
		}));
		TEST_COMPARE(session.undoStack().count(), steps + 1);

		// Running, with the sheet focused: F7 twice and F8 once, one step each.
		window.session().setSelection({});
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(advance(session, 0.1));
		const double start = read(session, position).toDouble();
		SheetView& view = window.sheetView();
		view.setFocus();
		SimulationUiTestHelpers::keyPress(window, view, Qt::Key_F7);
		SimulationUiTestHelpers::keyRelease(view, Qt::Key_F7);
		SimulationUiTestHelpers::keyPress(window, view, Qt::Key_F7);
		SimulationUiTestHelpers::keyRelease(view, Qt::Key_F7);
		TEST_ASSERT(advance(session, 0.1));
		TEST_COMPARE_F(read(session, position).toDouble(), start + 2.0, 1e-9);
		SimulationUiTestHelpers::keyPress(window, view, Qt::Key_F8);
		SimulationUiTestHelpers::keyRelease(view, Qt::Key_F8);
		TEST_ASSERT(advance(session, 0.1));
		TEST_COMPARE_F(read(session, position).toDouble(), start + 1.0, 1e-9);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();
	}

	// T-193: in edit mode the potentiometer's Properties row "Wiper position at start" (0 to 100 %, step 1) sets the
	// start value in one undo step (edit.setAnalogValue); the simulation starts there; while running the row is
	// disabled; undo returns to the minimum.
	TEST_FUNCTION(startValueRow)
	{
		TEST_START;
		using namespace TunableUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ProjectSession& session = window.session();
		session.setThreaded(false);
		const Id potentiometer = potentiometerCircuit(window);
		TEST_ASSERT(potentiometer != 0);
		const QString position = tagOf(window, potentiometer) + QStringLiteral(".position");
		const auto startValue = [&]() {
			const Definition* block = PropertiesPanelTestHelpers::rootBlock(window);
			const Instance* instance = block ? block->instance(potentiometer) : nullptr;
			const auto found = instance ? instance->analogValues.find(QStringLiteral("position")) : decltype(instance->analogValues.end())();
			return instance && found != instance->analogValues.end() ? found->second : -1.0;
		};

		const int steps = session.undoStack().count();
		QDoubleSpinBox* row = PropertiesPanelTestHelpers::selectAndFind<QDoubleSpinBox>(window, potentiometer, QStringLiteral("properties.analogStart.position"));
		TEST_ASSERT(row != nullptr && row->isEnabled());
		if (!row)
			return;
		TEST_COMPARE_F(row->minimum(), 0.0, 1e-9);
		TEST_COMPARE_F(row->maximum(), 100.0, 1e-9);
		TEST_COMPARE_F(row->singleStep(), 1.0, 1e-9);
		TEST_COMPARE_F(row->value(), 0.0, 1e-9);
		row->setValue(30.0);
		QApplication::processEvents();
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE_F(startValue(), 30.0, 1e-9);

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(advance(session, 0.1));
		TEST_COMPARE_F(read(session, position).toDouble(), 30.0, 1e-9);
		QDoubleSpinBox* running = UnitTest::Gui::find<QDoubleSpinBox>("properties.analogStart.position");
		TEST_ASSERT(!running || !running->isEnabled());
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		QApplication::processEvents();
		TEST_COMPARE_F(startValue(), -1.0, 0);
		TEST_COMPARE(session.undoStack().count(), steps + 1);	// redo-able
	}
};

TEST_INSTANTIATE(TST_tunableUi);
