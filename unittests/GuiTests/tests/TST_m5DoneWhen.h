// @file TST_m5DoneWhen.h
// @brief The M5 done-when through the GUI (T-174; M5 plan: "the star-delta example with motor protection: an
// overload trips Q0 and the Scope shows star, delta and the trip").
// (a) File > Open Example opens stardelta-doc with its seven saved Scope lanes; the run switches on F1 and Q0, S1
// starts in star, K1 changes over to delta; sim.setParameter raises M1.load to 1.5 and sim.advance runs on: Q0 trips
// thermally about 200 s later, Q1, Q3 and K1 drop and the fault lamp P4 lights. The Scope's lanes read star, delta
// and the trip; scope.export writes the SVG with them.
// (b) The saved Scope: lanes changed in the panel are written by file.save and restored on open; an example without a
// saved Scope opens with no lanes; adding, removing and reordering a lane makes the document modified without an undo
// step and a save makes it clean (I-041). Unthreaded; no dialog opens (file and export paths are given).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m4Helpers.h"
#include "render/TraceRenderer.h"
#include "ui/ScopePanel.h"
#include <QApplication>
#include <QFile>
#include <QTemporaryDir>

namespace M5DoneWhenTestHelpers
{
	using namespace CircuitSimulator;

	const QStringList kSavedLanes = { "S1.closed", "Q1.output", "Q2.output", "Q3.output", "K1.output", "M1.mode", "Q0.tripped" };	// T-231: M1.current dropped (analog)

	inline QVariant read(ProjectSession& session, const char* signal)
	{
		return session.run(QStringLiteral("query.signal"), { { "signal", signal } }).data;
	}

	inline int laneOf(const ScopePanel& scope, const QString& name)
	{
		return int(scope.signalNames().indexOf(name));
	}
}

class TST_m5DoneWhen : public UnitTest::Test
{
	TEST_CLASS(TST_m5DoneWhen)
public:
	TST_m5DoneWhen()
		: Test("TST_m5DoneWhen")
	{
		ADD_TEST(TST_m5DoneWhen::overloadTripsQ0InScope);
		ADD_TEST(TST_m5DoneWhen::scopeSavedAndRestored);
	}

private:
	TEST_FUNCTION(overloadTripsQ0InScope)
	{
		TEST_START;
		using namespace M4TestHelpers;
		using namespace M5DoneWhenTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(openStarDeltaDoc(window));
		ScopePanel& scope = window.scopePanel();
		TEST_COMPARE(scope.signalNames(), kSavedLanes);

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		for (const char* target : { "F1.switchManual", "Q0.switchManual" })
		{
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", true }, { "time", 0.0 } }).ok);
			TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", target }, { "value", false }, { "time", 0.01 } }).ok);
		}
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", true }, { "time", 0.1 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "value", false }, { "time", 0.2 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "to", 1.0 } }).ok);
		TEST_COMPARE(read(session, "M1.mode").toString(), QString("star"));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "signal", "M1.mode" }, { "value", "delta" }, { "to", 5.0 } }).ok);
		TEST_COMPARE(read(session, "M1.mode").toString(), QString("delta"));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "to", 4.0 } }).ok);
		TEST_ASSERT(read(session, "Q0.closed").toBool() && !read(session, "P4.on").toBool());

		// The overload: 1.5 x the rated current; Q0 (class 10) trips thermally about 200 s later.
		TEST_ASSERT(session.run(QStringLiteral("sim.setParameter"), { { "target", "M1" }, { "key", "load" }, { "value", 1.5 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "to", 195.0 } }).ok);
		TEST_ASSERT(!read(session, "Q0.tripped").toBool() && read(session, "Q3.output").toBool());
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "signal", "Q0.tripped" }, { "value", true }, { "to", 215.0 } }).ok);
		const double tripAt = session.context().runner ? session.context().runner->frame()->time : -1.0;
		TEST_ASSERT_M(tripAt > 199.0 && tripAt < 210.0, std::to_string(tripAt));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "to", 215.0 } }).ok);
		TEST_ASSERT(read(session, "Q0.tripped").toBool() && !read(session, "Q0.closed").toBool());
		TEST_COMPARE(read(session, "Q0.cause").toString(), QString("thermal"));
		for (const char* signal : { "Q1.output", "Q3.output", "K1.output", "M1.on" })
			TEST_ASSERT_M(!read(session, signal).toBool(), signal);
		TEST_ASSERT(read(session, "P4.on").toBool());

		// The Scope (window "All") reads star, then delta, then the trip.
		QApplication::processEvents();
		scope.refresh();
		const TraceRenderer* renderer = scope.renderer();
		TEST_ASSERT(renderer != nullptr && renderer->lanes().size() == std::size_t(kSavedLanes.size()));
		TEST_ASSERT(scope.layout().to > 200.0);
		const int mode = laneOf(scope, QStringLiteral("M1.mode"));
		const int tripped = laneOf(scope, QStringLiteral("Q0.tripped"));
		if (renderer && mode >= 0 && tripped >= 0)
		{
			TEST_COMPARE(renderer->valueText(mode, 2.0), QString("star"));
			TEST_COMPARE(renderer->valueText(mode, 100.0), QString("delta"));
			TEST_ASSERT(renderer->valueText(tripped, 100.0) != renderer->valueText(tripped, 214.0));
			TEST_ASSERT(renderer->valueText(tripped, tripAt - 0.5) != renderer->valueText(tripped, tripAt + 0.5));	// the trip edge
		}
		const QString svg = dir.filePath(QStringLiteral("sd.svg"));
		TEST_ASSERT(session.run(QStringLiteral("scope.export"), { { "file", svg } }).ok);
		QFile written(svg);
		TEST_ASSERT(written.open(QIODevice::ReadOnly));
		const QByteArray bytes = written.readAll();
		TEST_ASSERT(bytes.contains("<svg") && bytes.contains("Q0.tripped") && bytes.contains("delta"));	// the 3 s star band is too narrow for its label
		session.run(QStringLiteral("sim.stop"));
		QApplication::processEvents();
	}

	TEST_FUNCTION(scopeSavedAndRestored)
	{
		TEST_START;
		using namespace M4TestHelpers;
		using namespace M5DoneWhenTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(openStarDeltaDoc(window));
		ScopePanel& scope = window.scopePanel();
		TEST_COMPARE(scope.signalNames(), kSavedLanes);

		// Change the lanes and the window, save, open again: restored. I-041: each lane change makes the document
		// modified without an undo step; a save makes it clean again.
		TEST_ASSERT(session.isClean());
		const int steps = session.undoStack().count();
		const QString path = dir.filePath(QStringLiteral("saved.csim"));
		TEST_ASSERT(session.run(QStringLiteral("scope.add"), { { "signal", "P4.on" } }).ok);
		TEST_ASSERT(!session.isClean());
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", path } }).ok);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(session.run(QStringLiteral("scope.remove"), { { "signal", "S1.closed" } }).ok);
		TEST_ASSERT(!session.isClean());
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", path } }).ok);
		TEST_ASSERT(session.isClean());
		scope.moveLane(0, 1);	// reordering too
		TEST_ASSERT(!session.isClean());
		scope.moveLane(1, 0);
		scope.setTimeWindow(30.0);
		QStringList expected = kSavedLanes.mid(1);
		expected.append(QStringLiteral("P4.on"));
		TEST_COMPARE(scope.signalNames(), expected);
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", path } }).ok);
		TEST_ASSERT(session.isClean());
		QFile file(path);
		TEST_ASSERT(file.open(QIODevice::ReadOnly) && file.readAll().contains("\"scope\""));
		file.close();

		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/stardelta.csim")));
		QApplication::processEvents();
		TEST_ASSERT(scope.signalNames().isEmpty());	// no saved Scope: no lanes
		TEST_ASSERT(window.openProject(path));
		QApplication::processEvents();
		TEST_COMPARE(scope.signalNames(), expected);
		TEST_COMPARE(scope.timeWindow(), 30.0);
	}
};

TEST_INSTANTIATE(TST_m5DoneWhen);
