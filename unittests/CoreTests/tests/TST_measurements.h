// @file TST_measurements.h
// @brief P/Q/S and measurement quantities (T-176, D-060 Q8): an RL load takes P = I^2 R and Q = I^2 X with
// S^2 = P^2 + Q^2 and the source reads -P; a balanced 3~ motor takes P = sqrt(3) U I cos phi; a DC lamp has u, i and
// P = U I; the notation keeps `M1.U` the terminal (case-insensitive, terminals first) and resolves `.p .q .s .pf .u .i`
// after it, with round trips and the ambiguous device; a measurement can be traced and stops sim.advance; query.power
// lists the parts and the sources' total; the power fixture round-trips and its stimulus file expects M1.pf = 0.85
// through the CLI; measurementText formats with SI prefixes and the locale's decimal comma.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_impedance.h"
#include <QFile>
#include <cmath>
#include <complex>

namespace MeasurementTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	const QUuid kPowerRoot = QUuid(QStringLiteral("{b1760000-0000-4000-8000-000000000176}"));
	const double kSqrt3 = std::sqrt(3.0);

	inline QString powerGoldenPath() { return QStringLiteral(CS_FIXTURES_DIR "/power/power.csim"); }
	inline QString powerStimuliPath() { return QStringLiteral(CS_FIXTURES_DIR "/power/power.stim.json"); }

	// Mains 3~ X1 (400 V) at (0,10) wired straight to the motor M1 (rated 400 V, 2.2 A, cos phi 0.85) at (12,20); with
	// `rl`, mains 1~ X2 (230 V) at (30,10) feeds R1 (100 ohm) and L1 (0.1 H, 1 ohm) in series.
	inline Project powerProject(const Project& library, bool rl = true, const QUuid& root = QUuid::createUuid())
	{
		std::vector<PartAt> parts = { { "grid3", 0, 10, "X1" }, { "motor3", 12, 20, "M1" } };
		std::vector<WireAt> wires = { { 2, 6, 10, 6 }, { 10, 6, 10, 18 }, { 2, 8, 12, 8 }, { 12, 8, 12, 18 }, { 2, 10, 14, 10 }, { 14, 10, 14, 18 } };
		if (rl)
			ImpedanceTestHelpers::addSeries(parts, wires, { "grid1", 0, 10, "X2" }, 2, 2, 10,
											{ { "resistor", 0, 0, "R1", { { Keys::kResistance, 100.0 } } }, { "inductor", 0, 0, "L1" } }, 30);
		return buildCircuit(library, parts, wires, root);
	}

	inline SignalLookup lookup(const Project& project, const char* text)
	{
		return signalFromText(project, project.root, QString::fromLatin1(text));
	}

	inline double value(const Simulation& simulation, const Project& project, const char* notation)
	{
		return SimulationTestHelpers::number(simulation, project, notation);
	}

	inline bool relative(double actual, double expected, double tolerance = 1e-9)
	{
		return std::abs(actual - expected) <= tolerance * std::abs(expected);
	}
}

class TST_measurements : public UnitTest::Test
{
	TEST_CLASS(TST_measurements)
public:
	TST_measurements()
		: Test("TST_measurements")
	{
		ADD_TEST(TST_measurements::rlLoadPower);
		ADD_TEST(TST_measurements::motorPower);
		ADD_TEST(TST_measurements::dcLamp);
		ADD_TEST(TST_measurements::terminalStaysTerminal);
		ADD_TEST(TST_measurements::traceAndCondition);
		ADD_TEST(TST_measurements::queryPower);
		ADD_TEST(TST_measurements::powerGolden);
		ADD_TEST(TST_measurements::stimulusFileExpectation);
		ADD_TEST(TST_measurements::textFormat);
	}

private:
	// R1 (100 ohm) and L1 (0.1 H, 1 ohm) in series on 230 V, 50 Hz: R1 takes P = I^2 R, Q = 0; L1 takes P = I^2 R_L and
	// Q = I^2 omega L; S^2 = P^2 + Q^2 for each; the mains reads minus the sum of both; u and i of L1.
	TEST_FUNCTION(rlLoadPower)
	{
		TEST_START;
		using namespace MeasurementTestHelpers;
		using namespace ImpedanceTestHelpers;

		const Project project = onMains(loadOrEmpty(kLibraryPath),
			{ { "resistor", 0, 0, "R1", { { Keys::kResistance, 100.0 } } }, { "inductor", 0, 0, "L1" } });
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		const double x = kTwoPi * 50 * 0.1;
		const double current = 230 / std::abs(Complex(101, x));
		const double i2 = current * current;

		TEST_ASSERT(relative(value(simulation, project, "R1.p"), i2 * 100));
		TEST_COMPARE_F(value(simulation, project, "R1.q"), 0.0, 1e-9);
		TEST_ASSERT(relative(value(simulation, project, "R1.s"), i2 * 100));
		TEST_COMPARE_F(value(simulation, project, "R1.pf"), 1.0, 1e-12);
		TEST_ASSERT(relative(value(simulation, project, "L1.p"), i2 * 1));
		TEST_ASSERT(relative(value(simulation, project, "L1.q"), i2 * x));
		for (const char* part : { "R1", "L1", "X1" })
		{
			const std::string p = std::string(part) + ".p", q = std::string(part) + ".q", s = std::string(part) + ".s";
			const double sp = value(simulation, project, p.c_str()), sq = value(simulation, project, q.c_str()), ss = value(simulation, project, s.c_str());
			TEST_ASSERT_M(relative(ss * ss, sp * sp + sq * sq), part);
		}
		TEST_ASSERT(relative(value(simulation, project, "L1.pf"), 1 / std::hypot(1.0, x)));

		// The source reads -P (and -Q: it delivers the reactive power), cos phi signed by Q.
		TEST_ASSERT(relative(value(simulation, project, "X1.p"), -i2 * 101));
		TEST_ASSERT(relative(value(simulation, project, "X1.q"), -i2 * x));
		TEST_ASSERT(relative(value(simulation, project, "X1.pf"), -101 / std::hypot(101.0, x)));
		const PartPower total = sourceTotal(*simulation.frame());
		TEST_ASSERT(relative(total.p, -i2 * 101) && relative(total.q, -i2 * x) && total.ac);

		// Two-pin quantities: u is the RMS across L1, i its current.
		TEST_ASSERT(relative(value(simulation, project, "L1.u"), current * std::abs(Complex(1, x))));
		TEST_ASSERT(relative(value(simulation, project, "L1.i"), current));
		TEST_ASSERT(relative(*partVoltage(*simulation.frame(), SimulationTestHelpers::partOf(project, "R1.p")), current * 100));
		TEST_ASSERT(relative(*partCurrent(*simulation.frame(), SimulationTestHelpers::partOf(project, "R1.p")), current));
	}

	// The motor on 400 V: P = sqrt(3) U I cos phi with U line to line and I the line current; cos phi 0.85 lagging
	// (Q > 0); the mains reads -P; the source total is the mains.
	TEST_FUNCTION(motorPower)
	{
		TEST_START;
		using namespace MeasurementTestHelpers;
		using namespace IdealWireTestHelpers;

		const Project project = powerProject(loadOrEmpty(kLibraryPath), false);
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		TEST_ASSERT(SimulationTestHelpers::flag(simulation, project, "M1.on"));
		const double line = std::abs(potentialAt(simulation, project, "M1.U").ac - potentialAt(simulation, project, "M1.V").ac);
		const double current = std::abs(pinCurrent(simulation, project, "M1.U").ac);
		TEST_COMPARE_F(line, 400.0, 1e-9);
		TEST_COMPARE_F(current, 2.2, 1e-9);
		const double p = kSqrt3 * line * current * 0.85;
		TEST_ASSERT(relative(value(simulation, project, "M1.p"), p));
		TEST_ASSERT(relative(value(simulation, project, "M1.s"), kSqrt3 * line * current));
		TEST_ASSERT(relative(value(simulation, project, "M1.q"), kSqrt3 * line * current * std::sin(std::acos(0.85))));
		TEST_ASSERT(relative(value(simulation, project, "M1.pf"), 0.85));
		TEST_ASSERT(relative(value(simulation, project, "M1.i"), 2.2));
		TEST_ASSERT(relative(value(simulation, project, "X1.p"), -p));
		TEST_ASSERT(relative(value(simulation, project, "X1.pf"), -0.85));
		TEST_ASSERT(relative(sourceTotal(*simulation.frame()).p, -p));
		const std::optional<PartPower> power = partPower(*simulation.frame(), SimulationTestHelpers::partOf(project, "M1.p"));
		TEST_ASSERT(power && power->ac && relative(power->p, p));
	}

	// DC: the lamp (24 V, 3 W) on the supply: u is signed (24 V), i = 0.125 A, P = 3 W, Q = 0, cos phi 1; the supply -3 W.
	TEST_FUNCTION(dcLamp)
	{
		TEST_START;
		using namespace MeasurementTestHelpers;
		using namespace ImpedanceTestHelpers;

		const Project project = onSupply(loadOrEmpty(kLibraryPath), { { "lamp", 0, 0, "H1" } });
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		TEST_ASSERT(relative(value(simulation, project, "H1.u"), 24.0));
		TEST_ASSERT(relative(value(simulation, project, "H1.i"), 0.125));
		TEST_ASSERT(relative(value(simulation, project, "H1.p"), 3.0));
		TEST_COMPARE_F(value(simulation, project, "H1.q"), 0.0, 0);
		TEST_COMPARE_F(value(simulation, project, "H1.pf"), 1.0, 0);
		TEST_ASSERT(relative(value(simulation, project, "G1.p"), -3.0));
		const std::optional<PartPower> power = partPower(*simulation.frame(), SimulationTestHelpers::partOf(project, "H1.p"));
		TEST_ASSERT(power && !power->ac);
	}

	// Lookup order: terminal, command, signal, then the quantity. `M1.U` and `M1.u` are terminal U (names match
	// case-insensitively, the terminal wins); `M1.p`, `m1.PF` and `M1.U.p` are quantities of M1; `M1.U.u` and `M1.U.i`
	// stay the terminal's potential and current. `.u` needs two pins; a device with two parts with pins is ambiguous
	// (`K1.p`), its terminal names the part (`K1.A1.p`). The shortest notation resolves back.
	TEST_FUNCTION(terminalStaysTerminal)
	{
		TEST_START;
		using namespace MeasurementTestHelpers;
		using Kind = SignalRef::Kind;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project project = powerProject(library, false);
		const SignalLookup terminal = lookup(project, "M1.U");
		TEST_ASSERT(terminal.ok() && terminal.ref.kind == Kind::Potential && terminal.ref.pin != 0);
		const SignalLookup lower = lookup(project, "M1.u");
		TEST_ASSERT(lower.ok() && lower.ref == terminal.ref);
		TEST_ASSERT(lookup(project, "M1.U.u").ref == terminal.ref);
		const SignalLookup current = lookup(project, "M1.U.i");
		TEST_ASSERT(current.ok() && current.ref.kind == Kind::Current && current.ref.pin == terminal.ref.pin);

		const SignalLookup p = lookup(project, "M1.p");
		TEST_ASSERT(p.ok() && p.ref.kind == Kind::Measure && p.ref.name == "p" && p.ref.instance == terminal.ref.instance && p.ref.pin == 0);
		TEST_ASSERT(lookup(project, "M1.U.p").ref == p.ref);
		const SignalLookup pf = lookup(project, "-m1.PF");
		TEST_ASSERT(pf.ok() && pf.ref.kind == Kind::Measure && pf.ref.name == "pf");
		for (const char* name : { "M1.q", "M1.s", "M1.i", "X1.p", "X1.s" })
			TEST_ASSERT_M(lookup(project, name).ok() && lookup(project, name).ref.kind == Kind::Measure, name);
		TEST_COMPARE(signalToText(project, project.root, p.ref), QString("M1.p"));
		TEST_COMPARE(signalToText(project, project.root, lookup(project, "M1.i").ref), QString("M1.i"));

		// u needs exactly two pins; after a terminal only p q s pf are quantities.
		TEST_COMPARE(lookup(project, "X1.u").diagnostics.front().code, QString("notation.unknownName"));
		TEST_COMPARE(lookup(project, "X1.L1.x").diagnostics.front().code, QString("notation.unknownName"));

		// A frame reads the terminal as a potential (230.94 V), the quantity as power.
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		TEST_COMPARE_F(value(simulation, project, "M1.U"), 400 / kSqrt3, 1e-9);
		TEST_COMPARE_F(value(simulation, project, "M1.u"), 400 / kSqrt3, 1e-9);

		// A contactor K1: coil A1-A2 and a NO contact share the tag.
		const Project contactor = buildCircuit(library, { { "coil", 10, 10, "K1" }, { "no", 20, 10, "K1" }, { "lamp", 30, 10, "H1" } }, {});
		const SignalLookup ambiguous = lookup(contactor, "K1.p");
		TEST_ASSERT(!ambiguous.ok() && ambiguous.diagnostics.front().code == "notation.ambiguousName");
		TEST_COMPARE(ambiguous.diagnostics.front().locations.size(), std::size_t(2));
		const SignalLookup coil = lookup(contactor, "K1.A1.p");
		TEST_ASSERT(coil.ok() && coil.ref.kind == Kind::Measure && coil.ref.instance == lookup(contactor, "K1.on").ref.instance);
		TEST_COMPARE(signalToText(contactor, contactor.root, coil.ref), QString("K1.A1.p"));
		const SignalLookup lamp = lookup(contactor, "H1.u");
		TEST_ASSERT(lamp.ok() && lamp.ref.kind == Kind::Measure && lamp.ref.name == "u");
		TEST_COMPARE(signalToText(contactor, contactor.root, lamp.ref), QString("H1.u"));
	}

	// A measurement is an added trace like a potential: sampled every step, the trace at the frame time is the frame's
	// value; sim.advance stops on it; trace.add and trace.list take it.
	TEST_FUNCTION(traceAndCondition)
	{
		TEST_START;
		using namespace MeasurementTestHelpers;

		const Project project = powerProject(loadOrEmpty(kLibraryPath), false);
		Simulation simulation(SimulationTestHelpers::compiled(project));
		const SignalRef p = lookup(project, "M1.p").ref;
		TEST_ASSERT(simulation.frame()->trace(p) == nullptr);
		TEST_ASSERT(simulation.addTrace(p));
		SignalRef u = p;
		u.name = MeasureNames::kU;
		TEST_ASSERT(!simulation.addTrace(u));	// three pins: no two-pin voltage
		simulation.advance(0.01);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const Trace* trace = frame->trace(p);
		TEST_ASSERT(trace != nullptr);
		if (trace)
			TEST_ASSERT(trace->valueAt(frame->time) == frame->value(p));
		TEST_ASSERT(simulation.removeTrace(p));

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", powerGoldenPath() } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_COMPARE(registry.run(QStringLiteral("trace.add"), context, { { "signal", "m1.P" } }).data.toString(), QString("M1.p"));
		bool listed = false;
		for (const QVariant& entry : registry.run(QStringLiteral("trace.list"), context).data.toList())
			listed = listed || (entry.toMap().value("signal").toString() == "M1.p" && entry.toMap().value("added").toBool());
		TEST_ASSERT(listed);
		const CommandResult advanced = registry.run(QStringLiteral("sim.advance"), context,
			{ { "signal", "M1.pf" }, { "value", 0.85 }, { "tolerance", 1e-6 }, { "to", 1.0 } });
		TEST_ASSERT(advanced.ok && advanced.data.toDouble() < 0.01);
		TEST_ASSERT(relative(registry.run(QStringLiteral("query.signal"), context, { { "signal", "M1.pf" } }).data.toDouble(), 0.85));
	}

	// query.power: one part by notation (M1, #id), every part that takes or delivers power with the sources' total;
	// unknown and ambiguous names are the notation errors.
	TEST_FUNCTION(queryPower)
	{
		TEST_START;
		using namespace MeasurementTestHelpers;
		using namespace CommandTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", powerGoldenPath() } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.01 } }).ok);

		const double p = kSqrt3 * 400 * 2.2 * 0.85;
		const QVariantMap motor = registry.run(QStringLiteral("query.power"), context, { { "instance", "M1" } }).data.toMap();
		TEST_COMPARE(motor.value("part").toString(), QString("M1"));
		TEST_ASSERT(relative(motor.value("p").toDouble(), p) && relative(motor.value("pf").toDouble(), 0.85) && relative(motor.value("i").toDouble(), 2.2));
		TEST_ASSERT(!motor.contains("u"));
		const QVariantMap inductor = registry.run(QStringLiteral("query.power"), context, { { "instance", "L1" } }).data.toMap();
		TEST_ASSERT(inductor.contains("u") && inductor.value("q").toDouble() > 0);
		const qulonglong id = partWithTag(registry, context, QStringLiteral("M1"));
		const QVariantMap byNumber = registry.run(QStringLiteral("query.power"), context, { { "instance", QStringLiteral("#%1").arg(id) } }).data.toMap();
		TEST_ASSERT(relative(byNumber.value("p").toDouble(), p));

		const QVariantMap table = registry.run(QStringLiteral("query.power"), context).data.toMap();
		QStringList names;
		double sum = 0;
		for (const QVariant& row : table.value("parts").toList())
		{
			names.append(row.toMap().value("part").toString());
			if (!row.toMap().value("part").toString().startsWith('X'))
				sum += row.toMap().value("p").toDouble();
		}
		names.sort();
		TEST_COMPARE(names.join(','), QString("L1,M1,R1,X1,X2"));
		TEST_ASSERT(relative(table.value("sources").toMap().value("p").toDouble(), -sum));

		TEST_COMPARE(firstCode(registry.run(QStringLiteral("query.power"), context, { { "instance", "Z9" } })), QString("notation.unknownName"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("query.power"), context, { { "instance", "X1.L1" } })), QString());	// the part owning terminal L1
	}

	// The power fixture round-trips byte for byte.
	TEST_FUNCTION(powerGolden)
	{
		TEST_START;
		using namespace MeasurementTestHelpers;

		const Project project = powerProject(loadOrEmpty(kLibraryPath), true, kPowerRoot);
		const QByteArray written = FileTestHelpers::withCurrentVersion(writeProject(project));
		QFile golden(powerGoldenPath());
		TEST_ASSERT(golden.open(QIODevice::ReadOnly));
		const QByteArray expected = FileTestHelpers::withCurrentVersion(golden.readAll());	// I-055: "writtenBy" ignored
		TEST_ASSERT_M(written == expected, FileTestHelpers::firstDifference(written, expected));
		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, read, error), LibraryTestHelpers::describe(error));
		TEST_ASSERT(writeProject(read) == expected);
	}

	// The stimulus file of the fixture expects M1.pf = 0.85, M1.p, the terminal M1.U and the mains' -P through the CLI;
	// --signals prints a measurement.
	TEST_FUNCTION(stimulusFileExpectation)
	{
		TEST_START;
		using namespace MeasurementTestHelpers;
		using namespace CommandTestHelpers;

		CliOptions options;
		options.project = powerGoldenPath();
		options.stimuli = powerStimuliPath();
		options.watch = { QStringLiteral("M1.pf"), QStringLiteral("R1.u") };
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.endsWith(QStringLiteral("result pass\n")) && !output.contains(QStringLiteral("FAIL")), output.toStdString());
		TEST_COMPARE(int(output.count(QStringLiteral(": pass"))), 6);
		TEST_ASSERT_M(output.contains(QStringLiteral("expect 0.010 M1.pf 0.85: pass")), output.toStdString());
		TEST_ASSERT_M(output.contains(QStringLiteral("signal M1.pf 0.85\n")), output.toStdString());
	}

	TEST_FUNCTION(textFormat)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const QLocale english(QLocale::English, QLocale::UnitedStates);
		const QLocale german(QLocale::German, QLocale::Germany);
		TEST_COMPARE(measurementText(1295.574, QStringLiteral("W"), english), QString("1.296 kW"));
		TEST_COMPARE(measurementText(1295.574, QStringLiteral("W"), german), QString("1,296 kW"));
		TEST_COMPARE(measurementText(-3, QStringLiteral("W"), english), QString("-3 W"));
		TEST_COMPARE(measurementText(0.0152, QStringLiteral("var"), english), QString("15.2 mvar"));
		TEST_COMPARE(measurementText(999.99, QStringLiteral("VA"), english), QString("1 kVA"));
		TEST_COMPARE(measurementText(2.5e6, QStringLiteral("W"), english), QString("2.5 MW"));
		TEST_COMPARE(measurementText(1e-8, QStringLiteral("W"), english), QString("0 W"));
		TEST_COMPARE(measurementText(0.85, QString(), german), QString("0,85"));
		TEST_COMPARE(measurementUnit(QStringLiteral("PF")), QString());
		TEST_COMPARE(measurementUnit(QStringLiteral("q")), QString("var"));
		TEST_COMPARE(measurementName(QStringLiteral("Pf")), QString("pf"));
		TEST_COMPARE(measurementName(QStringLiteral("on")), QString());
	}
};

TEST_INSTANTIATE(TST_measurements);
