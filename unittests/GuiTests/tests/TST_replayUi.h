// @file TST_replayUi.h
// @brief Replay in the GUI (T-204): Simulation > Recording has Replay... and Save as Test Script...; replaying
// latch.stim.json in a threaded run at 10x shows "replaying (n of m)" in the status bar and ends with one Messages
// entry "Test passed" per expectation (no failure); Save as Test Script writes the run as a .test.js. The commands run
// with paths (no file dialog); the run is stopped before the test ends.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m4Helpers.h"
#include <QApplication>
#include <QFile>
#include <QLabel>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QToolButton>

namespace ReplayUiTestHelpers
{
	using namespace CircuitSimulator;

	// The Messages rows with `code`.
	inline int rowsWith(const QString& code)
	{
		QTableWidget* rows = UnitTest::Gui::find<QTableWidget>("messages.table");
		int found = 0;
		for (int row = 0; rows && row < rows->rowCount(); ++row)
		{
			const QTableWidgetItem* item = rows->item(row, 0);
			if (item && item->data(Qt::UserRole).toString() == code)
				++found;
		}
		return found;
	}
}

class TST_replayUi : public UnitTest::Test
{
	TEST_CLASS(TST_replayUi)
public:
	TST_replayUi()
		: Test("TST_replayUi")
	{
		ADD_TEST(TST_replayUi::replayLatchAtTenTimes);
	}

private:
	TEST_FUNCTION(replayLatchAtTenTimes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReplayUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(true);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		TEST_ASSERT(UnitTest::Gui::find<QToolButton>("ribbon.sim.replay") != nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QToolButton>("ribbon.dialog.saveTestScript") != nullptr);
		QLabel* status = UnitTest::Gui::find<QLabel>("statusBar.replay");
		TEST_ASSERT(status && !status->isVisible());
		if (!status)
			return;

		SimulationControls& controls = window.simulationControls();
		TEST_ASSERT(controls.chooseSpeed(10));
		const CommandResult replayed = controls.replay(QStringLiteral(":/examples/latch.stim.json"));
		TEST_ASSERT_M(replayed.ok, replayed.ok ? "" : replayed.diagnostics.front().code.toStdString());
		TEST_ASSERT(session.context().simulating() && session.context().runner->threaded());
		TEST_COMPARE_F(session.context().runner->speed(), 10.0, 1e-12);

		// While it goes on the status bar counts: 4 stimuli + 10 expectations.
		bool seen = false;
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() {
			if (status->isVisible() && status->text().startsWith(QStringLiteral("replaying (")) && status->text().endsWith(QStringLiteral(" of 14)")))
				seen = true;
			return seen || !session.run(QStringLiteral("query.replay")).data.toMap().value("active").toBool();
		}, 20000));
		TEST_ASSERT_M(seen, status->text().toStdString());

		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return rowsWith(QStringLiteral("test.passed")) == 10; }, 30000));
		const QVariantMap done = session.run(QStringLiteral("query.replay")).data.toMap();
		TEST_COMPARE(done.value("passed").toInt(), 10);
		TEST_COMPARE(done.value("failed").toInt(), 0);
		TEST_COMPARE(rowsWith(QStringLiteral("test.failed")), 0);
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return !status->isVisible(); }, 5000));

		// Save as Test Script with a path (no dialog).
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("latch-replay.test.js");
		TEST_ASSERT(controls.saveTestScript(path).ok);
		QFile file(path);
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		const QString script = QString::fromUtf8(file.readAll());
		TEST_ASSERT_M(script.contains("test.name('latch-replay');") && script.contains("press('S2.switchManual', "), script.toStdString());
		file.close();

		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
		TEST_ASSERT(!status->isVisible());
		TEST_COMPARE(rowsWith(QStringLiteral("test.passed")), 10);	// the results stay after the run
	}
};

TEST_INSTANTIATE(TST_replayUi);
