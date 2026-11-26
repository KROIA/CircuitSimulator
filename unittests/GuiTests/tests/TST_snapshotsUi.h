// @file TST_snapshotsUi.h
// @brief Snapshots in the window (T-183): the Simulation ribbon's Take Snapshot names the snapshot after the time and
// lists it in Restore's menu; holding the start button S2 of the latch pulls K1 in; restoring from the menu brings
// the time and the switch back (S2 open, K1 off). Unthreaded; no sleeps; the window exposed first; no dialogs.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_latchSlice.h"
#include "tests/TST_selectTool.h"
#include <QApplication>
#include <QMenu>
#include <QToolButton>

namespace SnapshotsUiTestHelpers
{
	// Entry `index` of the Restore menu as it is now (the menu is rebuilt after every command; replaced entries are
	// deleted later, so they are looked up among the menu's actions, not its children).
	inline QAction* entryOf(QMenu* menu, int index)
	{
		const QString name = QStringLiteral("sim.restore.%1").arg(index);
		for (QAction* action : menu->actions())
			if (action->objectName() == name)
				return action;
		return nullptr;
	}
}

class TST_snapshotsUi : public UnitTest::Test
{
	TEST_CLASS(TST_snapshotsUi)
public:
	TST_snapshotsUi()
		: Test("TST_snapshotsUi")
	{
		ADD_TEST(TST_snapshotsUi::takeChangeRestore);
	}

private:
	TEST_FUNCTION(takeChangeRestore)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SnapshotsUiTestHelpers;
		using LatchSliceTestHelpers::advance;
		using LatchSliceTestHelpers::flag;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SelectToolTestHelpers::openLatch(window));
		ProjectSession& session = window.session();
		QToolButton* take = UnitTest::Gui::find<QToolButton>("ribbon.sim.snapshot");
		QToolButton* restore = UnitTest::Gui::find<QToolButton>("ribbon.sim.restore");
		QMenu* menu = UnitTest::Gui::find<QMenu>("menu.sim.restore");
		TEST_ASSERT(take && restore && menu);
		if (!take || !restore || !menu)
			return;
		TEST_ASSERT(!take->isEnabled());	// editing

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		TEST_ASSERT(advance(session, 0.2));
		TEST_ASSERT(take->isEnabled());
		TEST_ASSERT(!restore->isEnabled());	// no snapshot yet
		TEST_ASSERT(menu->actions().isEmpty());
		take->click();
		QApplication::processEvents();
		TEST_COMPARE(menu->actions().size(), qsizetype(1));
		TEST_ASSERT(restore->isEnabled());
		QAction* entry = entryOf(menu, 0);
		TEST_ASSERT(entry != nullptr);
		if (!entry)
			return;
		TEST_COMPARE(entry->text(), QString("t = 0.200 s"));

		// Hold S2: K1 pulls in and latches.
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S2.switchManual" }, { "kind", "set" }, { "value", true } }).ok);
		TEST_ASSERT(advance(session, 0.3));
		TEST_ASSERT(flag(session, QStringLiteral("S2.closed")) && flag(session, QStringLiteral("K1.output")));

		// Restore from the menu: the time, the switch and the coil are back.
		// The menu is rebuilt after every command: the entry of now.
		entry = entryOf(menu, 0);
		TEST_ASSERT(entry != nullptr);
		if (!entry)
			return;
		entry->trigger();
		QApplication::processEvents();
		TEST_ASSERT(session.context().runner != nullptr);
		if (session.context().runner)
			TEST_COMPARE_F(session.context().runner->frame()->time, 0.2, 1e-9);
		TEST_ASSERT(!flag(session, QStringLiteral("S2.closed")));
		TEST_ASSERT(!flag(session, QStringLiteral("K1.output")));
		TEST_ASSERT(advance(session, 0.1));
		TEST_ASSERT(!flag(session, QStringLiteral("K1.output")));
		TEST_COMPARE(menu->actions().size(), qsizetype(1));	// restoring keeps the snapshot

		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
		TEST_ASSERT(menu->actions().isEmpty());
	}
};

TEST_INSTANTIATE(TST_snapshotsUi);
