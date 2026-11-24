// @file TST_phasorUi.h
// @brief The Phasors panel (T-177, D9): dock.phasor tabbed with Properties and hidden at start, View > Panels >
// Phasors and the Simulation ribbon's Measuring group; with the power fixture running, selecting M1 shows its three
// currents and three voltages, deselecting clears them, a wire shows its net; phasor.export writes the SVG; a hidden
// panel does not render per frame; stopping shows the empty state. Unthreaded; no sleeps; no dialog opens.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m4Helpers.h"
#include "ui/PhasorPanel.h"
#include <QApplication>
#include <QDockWidget>
#include <QFile>
#include <QTemporaryDir>
#include <QToolButton>

namespace PhasorUiTestHelpers
{
	using namespace CircuitSimulator;

	inline QString powerFixture() { return QStringLiteral(CS_FIXTURES_DIR "/power/power.csim"); }

	// The instance id of the part a notation names in the root.
	inline Id instanceOf(ProjectSession& session, const char* notation)
	{
		const Project& project = session.context().project;
		return signalFromText(project, project.root, QString::fromLatin1(notation)).ref.instance;
	}
}

class TST_phasorUi : public UnitTest::Test
{
	TEST_CLASS(TST_phasorUi)
public:
	TST_phasorUi()
		: Test("TST_phasorUi")
	{
		ADD_TEST(TST_phasorUi::dockAndRibbon);
		ADD_TEST(TST_phasorUi::selectMotorShowsCurrents);
	}

private:
	TEST_FUNCTION(dockAndRibbon)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.phasor"));
		TEST_ASSERT(dock != nullptr && dock->isHidden());
		TEST_ASSERT(window.findChild<PhasorPanel*>(QStringLiteral("phasor")) == &window.phasorPanel());
		for (const char* name : { "ribbon.view.panel.phasor", "ribbon.simulation.view.panel.phasor", "ribbon.phasor.export", "phasor.exportButton" })
			TEST_ASSERT_M(UnitTest::Gui::find<QToolButton>(QString::fromLatin1(name)) != nullptr, name);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>(QStringLiteral("phasor.diagram")) != nullptr);
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("phasor.export"))->isEnabled());	// simulation only
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.phasor"), { { "visible", true } }).ok);
		TEST_ASSERT(dock && dock->isVisible());
		// A tab of the Properties panel's place (the tab group lists only shown docks).
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		QApplication::processEvents();
		TEST_ASSERT(window.tabifiedDockWidgets(window.findChild<QDockWidget*>(QStringLiteral("dock.properties"))).contains(dock));
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.phasor"), { { "visible", true } }).ok);	// in front again
		window.phasorPanel().refresh();
		TEST_ASSERT(!window.phasorPanel().renderer().hasValues());	// not simulating: "No AC values"
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.phasor"), { { "visible", false } }).ok);
		TEST_ASSERT(dock && dock->isHidden());
	}

	// The power fixture (mains 3~ X1 and motor M1; mains 1~ X2 with R1 and L1): M1 selected while simulating shows
	// three currents (PE carries none) and three voltages against N; deselecting clears it; a wire of the RL loop shows
	// its potential and currents; phasor.export writes an SVG with M1's phasors; while hidden the panel does not render;
	// sim.stop leaves the empty state.
	TEST_FUNCTION(selectMotorShowsCurrents)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PhasorUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", powerFixture() } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("view.panel.phasor"), { { "visible", true } }).ok);
		PhasorPanel& panel = window.phasorPanel();
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.05 } }).ok);
		QApplication::processEvents();
		TEST_ASSERT(window.actionHub().action(QStringLiteral("phasor.export"))->isEnabled());

		const Id motor = instanceOf(session, "M1.p");
		TEST_ASSERT(motor != 0);
		session.setSelection({ motor });
		TEST_ASSERT_M(M4TestHelpers::waitUntil([&]() { return panel.shownCount(Phasor::Kind::Current) == 3; }),
					  std::to_string(panel.shownCount(Phasor::Kind::Current)));
		TEST_COMPARE(panel.shownCount(Phasor::Kind::Voltage), 3);
		TEST_COMPARE(panel.renderer().title(), QString("M1"));
		TEST_ASSERT(!panel.diagram().image().isNull());

		// The export: an SVG with M1's phasors.
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString svg = dir.filePath(QStringLiteral("m1-phasors.svg"));
		TEST_ASSERT(session.run(QStringLiteral("phasor.export"), { { "file", svg } }).ok);
		QFile written(svg);
		TEST_ASSERT(written.open(QIODevice::ReadOnly));
		const QByteArray content = written.readAll();
		TEST_ASSERT(content.contains("<svg") && content.contains("M1.U.i") && content.contains("M1.W"));
		written.close();
		TEST_ASSERT(!session.run(QStringLiteral("phasor.export"), { { "file", dir.filePath(QStringLiteral("m1.csv")) } }).ok);

		// Deselecting clears it.
		session.setSelection({});
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return panel.shownCount(Phasor::Kind::Current) == 0 && panel.renderer().phasors().empty(); }));
		TEST_ASSERT(!panel.renderer().hasValues());

		// A wire of the motor's feed: the net's potential and the two currents on it.
		const Definition* root = session.context().project.definition(session.context().project.root);
		Id wire = 0;
		if (root && !root->sheets().empty() && !root->sheets().front().wires().empty())
			wire = root->sheets().front().wires().front().id();
		TEST_ASSERT(wire != 0);
		session.setSelection({ wire });
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return panel.shownCount(Phasor::Kind::Voltage) == 1 && panel.shownCount(Phasor::Kind::Current) >= 2; }));
		TEST_ASSERT(panel.renderer().title().startsWith(QStringLiteral("Net ")));

		// Hidden: frames do not render.
		session.setSelection({ motor });
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return panel.shownCount(Phasor::Kind::Current) == 3; }));
		TEST_ASSERT(session.run(QStringLiteral("view.panel.phasor"), { { "visible", false } }).ok);
		QApplication::processEvents();
		const int renders = panel.renderCount();
		for (int k = 0; k < 5; ++k)
		{
			TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.02 } }).ok);
			QApplication::processEvents();
		}
		M4TestHelpers::waitUntil([]() { return false; }, 100);	// let the repaint timer run out
		TEST_COMPARE(panel.renderCount(), renders);
		TEST_ASSERT(session.run(QStringLiteral("view.panel.phasor"), { { "visible", true } }).ok);
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() { return panel.renderCount() > renders; }));

		// Stopped: the empty state.
		session.run(QStringLiteral("sim.stop"));
		TEST_ASSERT(M4TestHelpers::waitUntil([&]() {
			panel.refresh();
			return !panel.renderer().hasValues();
		}));
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_phasorUi);
