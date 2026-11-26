// @file TST_timeControlUi.h
// @brief Time control in the GUI (T-182; D7): Run Until t = 1 s stops at 1.000 s, a refused signal stays in the
// dialog; Pause When on a protection trip stops at the trip step and the status bar names it; the Pause When menu adds
// and removes conditions; F10 single-steps and Ctrl+Space pauses and resumes a threaded run. Dialogs are closed
// before each test ends; the runs are unthreaded except the Ctrl+Space one, which waits with waitFor (no sleeps).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "KeyRouting.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QToolButton>

namespace TimeControlUiTestHelpers
{
	using namespace CircuitSimulator;

	// Opens the latch example in a shown window; unthreaded unless `threaded`.
	inline bool openLatch(MainWindow& window, bool threaded = false)
	{
		window.session().setThreaded(threaded);
		return ForeignInputGuardTestHelpers::showExposed(window) && window.openProject(QStringLiteral(":/examples/latch.csim"));
	}

	// A wire that shorts G1, so its breaker trips (as in TST_simulationUi::resetTrippedSource).
	inline bool addShort(ProjectSession& session)
	{
		return session.run(QStringLiteral("edit.addWire"),
						   { { "points", QVariantList{ QVariantList{ 30, 4 }, QVariantList{ 34, 4 }, QVariantList{ 34, 20 }, QVariantList{ 30, 20 } } } }).ok;
	}

	inline double now(ProjectSession& session)
	{
		return session.context().runner ? session.context().runner->frame()->time : -1.0;
	}

	inline QAction* menuAction(QMenu* menu, const QString& name)
	{
		if (!menu)
			return nullptr;
		for (QAction* action : menu->actions())
			if (action->objectName() == name)
				return action;
		return nullptr;
	}

	inline QDialog* openDialog(const QString& name)
	{
		QApplication::processEvents();
		QDialog* dialog = UnitTest::Gui::find<QDialog>(name);
		return dialog && dialog->isVisible() ? dialog : nullptr;
	}

	// Closes a dialog that is still open (a failed assertion), so no test leaves one behind.
	inline void closeDialog(const QString& name)
	{
		if (QDialog* dialog = openDialog(name))
			dialog->reject();
		QApplication::processEvents();
	}
}

class TST_timeControlUi : public UnitTest::Test
{
	TEST_CLASS(TST_timeControlUi)
public:
	TST_timeControlUi()
		: Test("TST_timeControlUi")
	{
		ADD_TEST(TST_timeControlUi::runUntilOneSecond);
		ADD_TEST(TST_timeControlUi::pauseWhenProtectionTrip);
		ADD_TEST(TST_timeControlUi::pauseWhenMenu);
		ADD_TEST(TST_timeControlUi::speedChoices);
		ADD_TEST(TST_timeControlUi::shortcuts);
	}

private:
	// Simulation ▸ Run ▸ Run Until with t = 1 s stops at 1.000 s; an unknown signal is refused in the dialog.
	TEST_FUNCTION(runUntilOneSecond)
	{
		TEST_START;
		using namespace TimeControlUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(UnitTest::Gui::find<QToolButton>("ribbon.dialog.runUntil") != nullptr);
		QAction* runUntil = window.actionHub().action(QStringLiteral("dialog.runUntil"));
		TEST_ASSERT(runUntil && !runUntil->isEnabled());	// edit mode
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(window.simulationControls().chooseSpeed(SimulationRunner::asFastAsPossible));
		TEST_ASSERT(runUntil && runUntil->isEnabled());
		if (!runUntil)
			return;

		runUntil->trigger();
		QDialog* dialog = openDialog(QStringLiteral("dialog.runUntil"));
		TEST_ASSERT(dialog != nullptr);
		QDoubleSpinBox* time = UnitTest::Gui::find<QDoubleSpinBox>("dialog.runUntil.time");
		QPushButton* ok = UnitTest::Gui::find<QPushButton>("dialog.runUntil.ok");
		TEST_ASSERT(time && ok && time->isEnabled());
		if (!dialog || !time || !ok)
		{
			closeDialog(QStringLiteral("dialog.runUntil"));
			return;
		}
		TEST_COMPARE_F(time->value(), 1.0, 1e-9);	// now (0 s) + 1 s
		time->setValue(1.0);
		TEST_ASSERT(UnitTest::Gui::click(ok));
		QApplication::processEvents();
		TEST_COMPARE_F(now(session), 1.0, 1e-9);
		TEST_ASSERT(openDialog(QStringLiteral("dialog.runUntil")) == nullptr);
		QLabel* timeField = UnitTest::Gui::find<QLabel>("statusBar.time");
		TEST_ASSERT(timeField && timeField->text().contains(QStringLiteral("1.000")));

		// By signal: a name that does not exist stays in the dialog with the reason.
		runUntil->trigger();
		dialog = openDialog(QStringLiteral("dialog.runUntil"));
		QRadioButton* bySignal = UnitTest::Gui::find<QRadioButton>("dialog.runUntil.bySignal");
		QLineEdit* signal = UnitTest::Gui::find<QLineEdit>("dialog.runUntil.signal");
		ok = UnitTest::Gui::find<QPushButton>("dialog.runUntil.ok");
		TEST_ASSERT(dialog && bySignal && signal && ok);
		if (dialog && bySignal && signal && ok)
		{
			bySignal->setChecked(true);
			TEST_ASSERT(signal->isEnabled());
			signal->setText(QStringLiteral("Z9.output"));
			TEST_ASSERT(UnitTest::Gui::click(ok));
			QApplication::processEvents();
			TEST_ASSERT(openDialog(QStringLiteral("dialog.runUntil")) == dialog);
			QLabel* message = UnitTest::Gui::find<QLabel>("dialog.runUntil.message");
			TEST_ASSERT(message && message->isVisible() && !message->text().isEmpty());
			TEST_COMPARE_F(now(session), 1.0, 1e-9);
		}
		closeDialog(QStringLiteral("dialog.runUntil"));
		TEST_ASSERT(openDialog(QStringLiteral("dialog.runUntil")) == nullptr);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Pause When ▸ On a protection trip: the run stops at the step where G1 trips, as sim.advance to G1.tripped does;
	// the status bar says why.
	TEST_FUNCTION(pauseWhenProtectionTrip)
	{
		TEST_START;
		using namespace TimeControlUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(addShort(session));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		const CommandResult tripped = session.run(QStringLiteral("sim.advance"), { { "seconds", 1.0 }, { "signal", "G1.tripped" }, { "value", true } });
		TEST_ASSERT(tripped.ok);
		const double tripTime = tripped.data.toDouble();
		TEST_ASSERT(tripTime > 0.0 && tripTime < 0.1);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);

		for (const char* name : { "ribbon.sim.pauseWhen", "ribbon.sim.speed" })	// a click opens the menu
		{
			QToolButton* button = window.findChild<QToolButton*>(QString::fromLatin1(name));
			TEST_ASSERT_M(button && button->popupMode() == QToolButton::InstantPopup, name);
		}
		QMenu* menu = window.simulationControls().pauseWhenMenu();
		TEST_ASSERT(menu && menu->objectName() == QLatin1String("menu.sim.pauseWhen"));
		QAction* trip = menuAction(menu, QStringLiteral("sim.pauseWhen.protectionTrip"));
		TEST_ASSERT(trip && trip->isCheckable() && !trip->isChecked());
		if (!trip)
			return;
		trip->trigger();	// set in edit mode, it applies to the next run
		TEST_COMPARE(session.context().pauseWhen.size(), std::size_t(1));

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		const CommandResult advanced = session.run(QStringLiteral("sim.advance"), { { "seconds", 1.0 } });
		QApplication::processEvents();
		TEST_ASSERT(advanced.ok);
		TEST_COMPARE_F(advanced.data.toDouble(), tripTime, 1e-9);
		TEST_COMPARE_F(now(session), tripTime, 1e-9);
		QLabel* mode = UnitTest::Gui::find<QLabel>("statusBar.mode");
		TEST_ASSERT_M(mode && mode->text().contains(QStringLiteral("G1")), mode ? mode->text().toStdString() : "no mode field");

		// Unchecked, the next run goes through.
		trip = menuAction(menu, QStringLiteral("sim.pauseWhen.protectionTrip"));
		TEST_ASSERT(trip && trip->isChecked());
		if (trip)
			trip->trigger();
		QApplication::processEvents();
		TEST_ASSERT(session.context().pauseWhen.empty());
		TEST_ASSERT(mode && !mode->text().contains(QStringLiteral("G1")));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 1.0 } }).ok);
		TEST_COMPARE_F(now(session), 1.0, 1e-9);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Add Condition... adds a signal condition through its dialog; unchecking its entry and Clear All remove them.
	TEST_FUNCTION(pauseWhenMenu)
	{
		TEST_START;
		using namespace TimeControlUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		QMenu* menu = window.simulationControls().pauseWhenMenu();
		QAction* add = menuAction(menu, QStringLiteral("sim.pauseWhen.add"));
		TEST_ASSERT(add && add->isEnabled());
		TEST_ASSERT(menuAction(menu, QStringLiteral("sim.pauseWhen.clear")) && !menuAction(menu, QStringLiteral("sim.pauseWhen.clear"))->isEnabled());
		if (!add)
			return;
		add->trigger();
		QDialog* dialog = openDialog(QStringLiteral("dialog.pauseWhen"));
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
			TEST_ASSERT(openDialog(QStringLiteral("dialog.pauseWhen")) == nullptr);
		}
		closeDialog(QStringLiteral("dialog.pauseWhen"));
		TEST_COMPARE(session.context().pauseWhen.size(), std::size_t(1));
		QAction* entry = menuAction(menu, QStringLiteral("sim.pauseWhen.condition.0"));
		TEST_ASSERT(entry && entry->isChecked() && entry->text().contains(QStringLiteral("K1.output")));

		// It pauses the run where K1 pulls in (S2 pressed at 0.1 s).
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S2.switchManual" }, { "value", true }, { "time", 0.1 } }).ok);
		const CommandResult advanced = session.run(QStringLiteral("sim.advance"), { { "seconds", 1.0 } });
		QApplication::processEvents();
		TEST_ASSERT(advanced.ok && advanced.data.toDouble() > 0.1 && advanced.data.toDouble() < 0.2);
		QLabel* mode = UnitTest::Gui::find<QLabel>("statusBar.mode");
		TEST_ASSERT_M(mode && mode->text().contains(QStringLiteral("K1.output = true")), mode ? mode->text().toStdString() : "no mode field");

		entry = menuAction(menu, QStringLiteral("sim.pauseWhen.condition.0"));
		if (entry)
			entry->trigger();	// unchecked: removed
		QApplication::processEvents();
		TEST_ASSERT(session.context().pauseWhen.empty());
		TEST_ASSERT(menuAction(menu, QStringLiteral("sim.pauseWhen.condition.0")) == nullptr);

		TEST_ASSERT(session.run(QStringLiteral("sim.pauseWhen"), { { "protectionTrip", true } }).ok);
		QAction* clear = menuAction(menu, QStringLiteral("sim.pauseWhen.clear"));
		TEST_ASSERT(clear && clear->isEnabled());
		if (clear)
			clear->trigger();
		QApplication::processEvents();
		TEST_ASSERT(session.context().pauseWhen.empty());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// The speed menu has 0.01x and 0.05x and As fast as possible (sim.speed 0).
	TEST_FUNCTION(speedChoices)
	{
		TEST_START;
		using namespace TimeControlUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window));
		SimulationControls& controls = window.simulationControls();
		for (double factor : { 0.01, 0.05, 0.1, 10.0 })
			TEST_ASSERT_M(controls.speedChoice(factor) != nullptr, std::to_string(factor));
		QAction* fastest = controls.speedChoice(SimulationRunner::asFastAsPossible);
		TEST_ASSERT(fastest && fastest->objectName() == QLatin1String("sim.speed.0"));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		if (fastest)
			fastest->trigger();
		TEST_COMPARE_F(session.context().runner->speed(), 0.0, 1e-12);
		QAction* speed = window.actionHub().action(QStringLiteral("sim.speed"));
		TEST_ASSERT(speed && fastest && speed->text().contains(fastest->text(), Qt::CaseInsensitive));
		TEST_ASSERT(controls.chooseSpeed(0.05));
		TEST_COMPARE_F(session.context().runner->speed(), 0.05, 1e-12);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// F10 single-steps a paused run; Ctrl+Space pauses and resumes a threaded run. Both are command shortcuts
	// (AppSettingsStore) and clash with nothing.
	TEST_FUNCTION(shortcuts)
	{
		TEST_START;
		using namespace TimeControlUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		TEST_ASSERT(openLatch(window, true));
		ActionHub& hub = window.actionHub();
		TEST_COMPARE(hub.action(QStringLiteral("sim.step"))->shortcut(), QKeySequence(Qt::Key_F10));
		TEST_COMPARE(hub.action(QStringLiteral("sim.pause"))->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Space));
		TEST_COMPARE(AppSettingsStore::instance().shortcut(QStringLiteral("sim.step")), QKeySequence(Qt::Key_F10));
		TEST_ASSERT_M(AppSettingsStore::instance().findClash().isEmpty(), AppSettingsStore::instance().findClash().toStdString());
		SheetView& view = window.sheetView();

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);	// threaded, at 1x
		SimulationRunner* runner = session.context().runner.get();
		TEST_ASSERT(runner && runner->threaded() && runner->running());
		if (!runner)
			return;
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_Space)));
		TEST_ASSERT(!runner->running());	// sim.pause waits until it stopped
		const double paused = runner->frame()->time;
		TEST_ASSERT(hub.action(QStringLiteral("sim.pause"))->isChecked());

		const double stepSeconds = session.context().project.settings.simulationStepMs / 1000.0;
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::Key_F10)));	// sim.step waits too
		TEST_COMPARE_F(runner->frame()->time, paused + stepSeconds, 1e-9);

		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_Space)));
		TEST_ASSERT(runner->running());
		TEST_ASSERT(!hub.action(QStringLiteral("sim.step"))->isEnabled());	// no single step while running
		TEST_ASSERT(UnitTest::Gui::waitFor([&session, paused]() { return now(session) > paused + 0.01; }, 10000));
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::CTRL | Qt::Key_Space)));
		TEST_ASSERT(!runner->running());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_timeControlUi);
