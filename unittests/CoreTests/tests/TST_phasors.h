// @file TST_phasors.h
// @brief The phasor diagram (T-177, D9): a 3~ source draws three voltage phasors against N at 0, -120 and 120 degrees
// with L1 of the first AC source at 0; the motor on it draws three currents; the current of an RL series circuit lags
// by atan(X/R); a net shows its potential and the currents into its pins; a DC circuit shows nothing (the empty
// state); the SVG and PNG exports; niceScale and the angle range. I-045: a net is the ideal net of the solve, across
// sheets through page references and through closed contacts (stardelta-doc: L+ behind F1).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "render/PhasorRenderer.h"
#include "tests/TST_measurements.h"
#include "tests/TST_starDeltaDoc.h"
#include <QImage>
#include <cmath>

namespace PhasorTestHelpers
{
	using namespace CircuitSimulator;

	inline const Phasor* named(const PhasorRenderer& renderer, const QString& name)
	{
		for (const Phasor& phasor : renderer.phasors())
			if (phasor.name == name)
				return &phasor;
		return nullptr;
	}

	inline std::vector<const Phasor*> shown(const PhasorRenderer& renderer, Phasor::Kind kind)
	{
		std::vector<const Phasor*> result;
		for (const Phasor& phasor : renderer.phasors())
			if (phasor.shown && phasor.kind == kind)
				result.push_back(&phasor);
		return result;
	}
}

class TST_phasors : public UnitTest::Test
{
	TEST_CLASS(TST_phasors)
public:
	TST_phasors()
		: Test("TST_phasors")
	{
		ADD_TEST(TST_phasors::threePhaseSource);
		ADD_TEST(TST_phasors::rlCurrentLags);
		ADD_TEST(TST_phasors::netSelection);
		ADD_TEST(TST_phasors::idealNetAcrossSheets);
		ADD_TEST(TST_phasors::dcShowsNothing);
		ADD_TEST(TST_phasors::svgExport);
		ADD_TEST(TST_phasors::scalesAndAngles);
	}

private:
	// Mains 3~ X1 (400/230 V) feeding the motor M1: X1 draws L1, L2, L3 against its N at 0, -120 and 120 degrees
	// (230.9 V each; N and PE are left out); M1 draws its three line currents (PE carries none), lagging their
	// voltages by acos(0.85) in star equivalent.
	TEST_FUNCTION(threePhaseSource)
	{
		TEST_START;
		using namespace PhasorTestHelpers;
		using namespace MeasurementTestHelpers;

		const Project project = powerProject(loadOrEmpty(kLibraryPath), false);
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		PhasorRenderer renderer;
		TEST_ASSERT(renderer.selectPart(*simulation.frame(), project, project.root, SimulationTestHelpers::partOf(project, "X1.p")));
		TEST_COMPARE(renderer.title(), QString("X1"));
		TEST_ASSERT(renderer.againstNeutral());
		const std::vector<const Phasor*> voltages = shown(renderer, Phasor::Kind::Voltage);
		TEST_COMPARE(voltages.size(), std::size_t(3));
		const double expected[] = { 0.0, -120.0, 120.0 };
		const char* names[] = { "X1.L1", "X1.L2", "X1.L3" };
		for (std::size_t k = 0; k < voltages.size() && k < 3; ++k)
		{
			TEST_COMPARE(voltages[k]->name, QString(names[k]));
			TEST_COMPARE_F(PhasorRenderer::degrees(voltages[k]->value), expected[k], 0.1);
			TEST_COMPARE_F(std::abs(voltages[k]->value), 400 / kSqrt3, 1e-6);
		}
		TEST_ASSERT(named(renderer, "X1.N") && !named(renderer, "X1.N")->shown);
		TEST_ASSERT(named(renderer, "X1.PE") && !named(renderer, "X1.PE")->shown);
		TEST_COMPARE_F(renderer.voltageScale(), 500.0, 1e-9);
		TEST_ASSERT(renderer.hasValues());

		// The motor: three currents of 2.2 A, each lagging its winding's voltage by acos(0.85).
		TEST_ASSERT(renderer.selectPart(*simulation.frame(), project, project.root, SimulationTestHelpers::partOf(project, "M1.p")));
		const std::vector<const Phasor*> currents = shown(renderer, Phasor::Kind::Current);
		TEST_COMPARE(currents.size(), std::size_t(3));
		TEST_COMPARE(shown(renderer, Phasor::Kind::Voltage).size(), std::size_t(3));
		const double lag = std::acos(0.85) * 180 / std::acos(-1.0);
		for (std::size_t k = 0; k < currents.size() && k < 3; ++k)
		{
			TEST_COMPARE_F(std::abs(currents[k]->value), 2.2, 1e-6);
			double difference = PhasorRenderer::degrees(currents[k]->value) - expected[k];
			difference = std::remainder(difference, 360.0);
			TEST_COMPARE_F(difference, -lag, 0.1);
		}
		TEST_COMPARE_F(renderer.currentScale(), 5.0, 1e-9);
	}

	// R1 (100 ohm) and L1 (0.1 H, 1 ohm) in series on mains 1~ 230 V, 50 Hz: the current into L1 lags the mains voltage
	// (at 0 degrees) by atan(X / R) with R = 101 ohm, X = omega L; its magnitude is 230 / |Z|. L1's pin 2 is on N, so
	// only pin 1 has a voltage; the current out of pin 2 is opposite.
	TEST_FUNCTION(rlCurrentLags)
	{
		TEST_START;
		using namespace PhasorTestHelpers;
		using namespace MeasurementTestHelpers;
		using namespace ImpedanceTestHelpers;

		const Project project = onMains(loadOrEmpty(kLibraryPath),
			{ { "resistor", 0, 0, "R1", { { Keys::kResistance, 100.0 } } }, { "inductor", 0, 0, "L1" } });
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		PhasorRenderer renderer;
		TEST_ASSERT(renderer.selectPart(*simulation.frame(), project, project.root, SimulationTestHelpers::partOf(project, "L1.p")));
		const double x = kTwoPi * 50 * 0.1;
		const double angle = -std::atan(x / 101) * 180 / std::acos(-1.0);
		const Phasor* current = named(renderer, "L1.1.i");
		TEST_ASSERT(current && current->shown);
		if (current)
		{
			TEST_COMPARE_F(PhasorRenderer::degrees(current->value), angle, 0.1);
			TEST_COMPARE_F(PhasorRenderer::degrees(current->value), angle, 1e-6);
			TEST_COMPARE_F(std::abs(current->value), 230 / std::abs(Complex(101, x)), 1e-9);
		}
		const Phasor* back = named(renderer, "L1.2.i");
		TEST_ASSERT(back && back->shown && std::abs(back->value + current->value) < 1e-9);
		TEST_COMPARE(shown(renderer, Phasor::Kind::Voltage).size(), std::size_t(1));
		const Phasor* voltage = named(renderer, "L1.1");
		TEST_ASSERT(voltage && voltage->shown);
		// The voltage across L1 leads its current by atan(omega L / R_L).
		if (voltage && current)
			TEST_COMPARE_F(std::remainder(PhasorRenderer::degrees(voltage->value) - PhasorRenderer::degrees(current->value), 360.0),
						   std::atan(x / 1) * 180 / std::acos(-1.0), 1e-6);
		// The source's own current: the current into L leaves at its terminal, so it is opposite to the loop current.
		const Complex loop = current ? current->value : Complex();	// the next selection replaces the phasors
		TEST_ASSERT(renderer.selectPart(*simulation.frame(), project, project.root, SimulationTestHelpers::partOf(project, "X1.p")));
		const Phasor* source = named(renderer, "X1.L.i");
		TEST_ASSERT(source && source->shown);
		if (source)
			TEST_COMPARE_F(std::abs(source->value + loop), 0.0, 1e-9);
	}

	// The net of M1.U (wired straight to X1.L1): its potential (the L1 phasor, against the reference) and the currents
	// into X1.L1 and M1.U, opposite; the title names the net.
	TEST_FUNCTION(netSelection)
	{
		TEST_START;
		using namespace PhasorTestHelpers;
		using namespace MeasurementTestHelpers;

		const Project project = powerProject(loadOrEmpty(kLibraryPath), false);
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const SignalRef pin = SimulationTestHelpers::refOf(project, "M1.U");
		InstancePath motor = pin.path;
		motor.push_back(pin.instance);
		const int node = frame->model->node(motor, pin.pin);
		TEST_ASSERT(node >= 0);
		PhasorRenderer renderer;
		TEST_ASSERT(renderer.selectNet(*frame, project, project.root, node));
		TEST_ASSERT(renderer.title().startsWith(QStringLiteral("Net ")));
		const std::vector<const Phasor*> voltages = shown(renderer, Phasor::Kind::Voltage);
		TEST_COMPARE(voltages.size(), std::size_t(1));
		if (!voltages.empty())
		{
			TEST_COMPARE_F(PhasorRenderer::degrees(voltages[0]->value), 0.0, 0.1);
			TEST_COMPARE_F(std::abs(voltages[0]->value), 400 / kSqrt3, 1e-3);
		}
		const std::vector<const Phasor*> currents = shown(renderer, Phasor::Kind::Current);
		TEST_COMPARE(currents.size(), std::size_t(2));
		TEST_ASSERT(named(renderer, "X1.L1.i") && named(renderer, "M1.U.i"));
		if (currents.size() == 2)
			TEST_COMPARE_F(std::abs(currents[0]->value + currents[1]->value), 0.0, 1e-9);
		TEST_ASSERT(!renderer.selectNet(*frame, project, project.root, -1));
		TEST_ASSERT(renderer.phasors().empty() && !renderer.hasValues());
	}

	// I-045 (D-053) on stardelta-doc: F1 (MCB, Power) feeds the page reference L+ from G1. With F1 open the net of G1's
	// L+ pin holds one pin of F1 and nothing of Control; the net of F1's other pin reaches Q0's auxiliary contact 13-14 on
	// the Control sheet through the page reference. Switched on, the closed F1 joins both: netChanged sees it and the
	// net holds G1, both F1 pins and the contact on Control.
	TEST_FUNCTION(idealNetAcrossSheets)
	{
		TEST_START;
		using namespace CircuitSimulator;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", StarDeltaDocTestHelpers::kPath } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok);
		const Project& project = session.context().project;
		std::shared_ptr<const Frame> frame = session.context().runner ? session.context().runner->frame() : nullptr;
		TEST_ASSERT(frame && frame->model && frame->electrical);
		if (!frame || !frame->model)
			return;
		const RuntimeModel& model = *frame->model;
		constexpr Id kG1 = 47, kF1 = 142, kQ0Aux = 146;	// G1 and F1 on Power, Q0's 13-14 on Control
		PhasorRenderer renderer;
		// The pins of `instance` on the selected net.
		const auto on = [&](Id instance) {
			int count = 0;
			for (const Phasor& phasor : renderer.phasors())
				if (phasor.kind == Phasor::Kind::Current && model.components[std::size_t(phasor.component)].path == InstancePath{ instance })
					++count;
			return count;
		};
		const int supply = model.node({ kG1 }, 1);
		TEST_ASSERT(supply >= 0);
		TEST_ASSERT(renderer.selectNet(*frame, project, project.root, supply));
		TEST_COMPARE(on(kF1), 1);
		TEST_COMPARE(on(kQ0Aux), 0);
		TEST_ASSERT(!renderer.netChanged(*frame));
		int out = -1;
		for (Id pin : { Id(1), Id(2) })
		{
			const int node = model.node({ kF1 }, pin);
			if (node >= 0 && renderer.selectNet(*frame, project, project.root, node) && on(kG1) == 0)
				out = node;
		}
		TEST_ASSERT(out >= 0);
		TEST_ASSERT(renderer.selectNet(*frame, project, project.root, out));
		TEST_COMPARE(on(kF1), 1);
		TEST_ASSERT_M(on(kQ0Aux) >= 1, renderer.title().toStdString());	// across the sheets
		TEST_COMPARE(on(kG1), 0);

		TEST_ASSERT(StarDeltaDocTestHelpers::switchOnProtection(session));
		frame = session.context().runner->frame();
		TEST_ASSERT(frame && frame->model.get() == &model);
		if (!frame || frame->model.get() != &model)
			return;
		TEST_ASSERT(renderer.netChanged(*frame));
		TEST_ASSERT(renderer.selectNet(*frame, project, project.root, out));
		TEST_COMPARE(on(kF1), 2);	// the closed contact joins its pins
		TEST_ASSERT(on(kG1) >= 1);
		TEST_ASSERT(on(kQ0Aux) >= 1);
		TEST_ASSERT(!renderer.netChanged(*frame));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// The DC lamp on the supply: no phasor has an AC value, so nothing is shown and the diagram is the empty state.
	// A frame of another run shows nothing either.
	TEST_FUNCTION(dcShowsNothing)
	{
		TEST_START;
		using namespace PhasorTestHelpers;
		using namespace MeasurementTestHelpers;
		using namespace ImpedanceTestHelpers;

		const Project project = onSupply(loadOrEmpty(kLibraryPath), { { "lamp", 0, 0, "H1" } });
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		PhasorRenderer renderer(Theme::Kind::Print);
		TEST_ASSERT(renderer.selectPart(*simulation.frame(), project, project.root, SimulationTestHelpers::partOf(project, "H1.p")));
		TEST_ASSERT(!renderer.phasors().empty());
		TEST_ASSERT(!renderer.hasValues());
		TEST_COMPARE(renderer.shownCount(Phasor::Kind::Voltage), 0);
		renderer.setHint(QStringLiteral("H1 carries no AC voltage or current."));
		const QByteArray svg = renderer.svg(QSize(400, 300), QStringLiteral("empty"));
		TEST_ASSERT(svg.contains("No AC values") && svg.contains("H1 carries no AC"));

		const Project mains = powerProject(loadOrEmpty(kLibraryPath), false);
		Simulation other(SimulationTestHelpers::compiled(mains));
		other.advance(0.01);
		TEST_ASSERT(renderer.selectPart(*other.frame(), mains, mains.root, SimulationTestHelpers::partOf(mains, "M1.p")));
		TEST_ASSERT(renderer.hasValues());
		renderer.update(*simulation.frame());	// another model
		TEST_ASSERT(!renderer.hasValues());
	}

	// SVG smoke test: the export of the 3~ source is an SVG of the export size with the names, the header and the
	// angles; the PNG is an image of that size; another suffix gives nothing.
	TEST_FUNCTION(svgExport)
	{
		TEST_START;
		using namespace MeasurementTestHelpers;

		const Project project = powerProject(loadOrEmpty(kLibraryPath), false);
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		PhasorRenderer renderer(Theme::Kind::Dark);
		TEST_ASSERT(renderer.selectPart(*simulation.frame(), project, project.root, SimulationTestHelpers::partOf(project, "M1.p")));
		TEST_ASSERT(isPhasorFile(QStringLiteral("a.SVG")) && isPhasorFile(QStringLiteral("a.png")) && !isPhasorFile(QStringLiteral("a.csv")));
		const QByteArray svg = phasorFileBytes(QStringLiteral("m1-phasors.svg"), renderer);
		TEST_ASSERT(svg.startsWith("<?xml") && svg.contains("<svg"));
		TEST_ASSERT(svg.contains(QStringLiteral("viewBox=\"0 0 %1 %2\"").arg(PhasorRenderer::kExportWidth).arg(PhasorRenderer::kExportHeight).toUtf8()));
		const QString text = QString::fromUtf8(svg);
		for (const char* expected : { "M1.U", "M1.V", "M1.W", "M1.U.i", "Magnitude", "Angle", "Voltages against N" })
			TEST_ASSERT_M(text.contains(QString::fromLatin1(expected)), expected);
		TEST_ASSERT(text.contains(measurementText(2.2, QStringLiteral("A"))));
		TEST_ASSERT(text.contains(QLocale().toString(-120.0, 'f', 1) + QChar(0x00B0)));
		TEST_ASSERT(renderer.theme() == Theme::Kind::Dark);	// the export used a copy in Print
		const QByteArray png = phasorFileBytes(QStringLiteral("m1-phasors.png"), renderer);
		const QImage image = QImage::fromData(png, "PNG");
		TEST_COMPARE(image.size(), QSize(PhasorRenderer::kExportWidth, PhasorRenderer::kExportHeight));
		TEST_ASSERT(phasorFileBytes(QStringLiteral("m1-phasors.csv"), renderer).isEmpty());
		// A narrow, tall size puts the table below the diagram; it still draws.
		TEST_ASSERT(!renderer.image(QSize(240, 600)).isNull());
	}

	TEST_FUNCTION(scalesAndAngles)
	{
		TEST_START;
		using namespace CircuitSimulator;
		TEST_COMPARE_F(PhasorRenderer::niceScale(230.94), 500.0, 0);
		TEST_COMPARE_F(PhasorRenderer::niceScale(400.0), 500.0, 0);
		TEST_COMPARE_F(PhasorRenderer::niceScale(500.0), 500.0, 0);
		TEST_COMPARE_F(PhasorRenderer::niceScale(1.0), 1.0, 0);
		TEST_COMPARE_F(PhasorRenderer::niceScale(1.2), 2.0, 0);
		TEST_COMPARE_F(PhasorRenderer::niceScale(0.03), 0.05, 1e-15);
		TEST_COMPARE_F(PhasorRenderer::niceScale(0.0), 1.0, 0);
		TEST_COMPARE_F(PhasorRenderer::degrees({ -1.0, -0.0 }), 180.0, 1e-12);
		TEST_COMPARE_F(PhasorRenderer::degrees({ 0.0, -1.0 }), -90.0, 1e-12);
		TEST_COMPARE_F(PhasorRenderer::degrees({}), 0.0, 0);
	}
};

TEST_INSTANTIATE(TST_phasors);
