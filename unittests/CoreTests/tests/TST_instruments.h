// @file TST_instruments.h
// @brief Measuring instruments and the value-text symbol rule (T-178, D-060 Q9): a voltmeter (10 Mohm) loads a
// 10 kohm divider by no more than 0.1 %; an ammeter in series reads the series current; a wattmeter 1~ reads the
// active power of its load (Measurements::partPower); a multimeter reads 470 ohm within 0.5 % on a de-energized
// resistor, shows no value and raises runtime.ohmmeterLive with voltage present, and reports continuity below 50 ohm;
// valueRuleText formats with SI prefixes and the no-value dash; the text target round-trips through the file and a
// reader that does not know a rule's target keeps it raw (as readers before T-178 keep "text").
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_idealWires.h"
#include "tests/TST_impedance.h"
#include "tests/TST_file.h"
#include "tests/TST_tunable.h"
#include <QFile>
#include <cmath>

namespace InstrumentTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	inline std::optional<SignalValue> signal(const Simulation& simulation, const Project& project, const char* notation)
	{
		return simulation.frame()->value(project, project.root, QString::fromLatin1(notation));
	}

	inline bool raised(const Frame& frame, const char* code)
	{
		return std::any_of(frame.active.begin(), frame.active.end(), [code](const Diagnostic& diagnostic) { return diagnostic.code == QLatin1String(code); });
	}

	inline bool relative(double actual, double expected, double tolerance)
	{
		return std::abs(actual - expected) <= tolerance * std::abs(expected);
	}

	// The value-text rule of a part's IEC symbol (the first text shape with one), else nullptr.
	inline const SymbolRule* valueRule(const Definition& part, const SymbolShape** shape = nullptr)
	{
		const Symbol* symbol = symbolOf(part);
		if (!symbol)
			return nullptr;
		for (const SymbolShape& candidate : symbol->shapes)
			for (const SymbolRule& rule : candidate.rules)
				if (rule.kind == SymbolRule::Kind::Proportional && rule.target == SymbolRule::Target::Text)
				{
					if (shape)
						*shape = &candidate;
					return &rule;
				}
		return nullptr;
	}

	// The text the part's value-text rule shows for the simulation's current signals of `tag`.
	inline QString shown(const Simulation& simulation, const Project& project, const char* tag)
	{
		const Definition* part = nullptr;
		for (const auto& [id, definition] : project.definitions())
			if (definition.kind() == Definition::Kind::Part && valueRule(definition))
				for (const Sheet& sheet : project.definition(project.root)->sheets())
					for (const Instance& instance : sheet.instances())
						if (instance.definition == id)
							part = &definition;
		const SymbolRule* rule = part ? valueRule(*part) : nullptr;
		if (!rule)
			return QStringLiteral("<no rule>");
		const QString prefix = QString::fromLatin1(tag) + QLatin1Char('.');
		const AnimationState::Signals other = [&](const QString& name) { return simulation.frame()->value(project, project.root, prefix + name); };
		return valueRuleText(rule->format, other(rule->signal), other);
	}
}

class TST_instruments : public UnitTest::Test
{
	TEST_CLASS(TST_instruments)
public:
	TST_instruments()
		: Test("TST_instruments")
	{
		ADD_TEST(TST_instruments::libraryParts);
		ADD_TEST(TST_instruments::voltmeterLoadsDivider);
		ADD_TEST(TST_instruments::ammeterReadsSeriesCurrent);
		ADD_TEST(TST_instruments::wattmeterReadsLoadPower);
		ADD_TEST(TST_instruments::ohmmeterReadsResistor);
		ADD_TEST(TST_instruments::ohmmeterOnLiveCircuit);
		ADD_TEST(TST_instruments::continuityBelowLimit);
		ADD_TEST(TST_instruments::valueText);
		ADD_TEST(TST_instruments::textRuleRoundTrip);
		ADD_TEST(TST_instruments::unknownTargetKeptRaw);
	}

private:
	// The four instruments: category measuring, behaviour Instrument, tag letter P, a value-text rule on `value`.
	TEST_FUNCTION(libraryParts)
	{
		TEST_START;
		using namespace InstrumentTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const std::pair<const char*, const char*> formats[] = { { "voltmeter", "{value} V" }, { "ammeter", "{value} A" },
																 { "wattmeter", "{value} W" }, { "multimeter", "{value} {unit}" } };
		for (const auto& [type, format] : formats)
		{
			const Definition* part = library.definition(stableId(type));
			TEST_ASSERT_M(part != nullptr, type);
			if (!part)
				continue;
			TEST_COMPARE(part->behaviour, Keys::kInstrument);
			TEST_COMPARE(part->category, QString("measuring"));
			TEST_COMPARE(part->tagLetter, QString("P"));
			const SymbolShape* shape = nullptr;
			const SymbolRule* rule = valueRule(*part, &shape);
			TEST_ASSERT_M(rule && shape, type);
			if (!rule || !shape)
				continue;
			TEST_COMPARE(rule->signal, Keys::kValue);
			TEST_COMPARE(rule->format, QString::fromUtf8(format));
			TEST_COMPARE(shape->text, noValueText());	// what a reader before T-178 shows
			TEST_COMPARE(shownText(*shape, nullptr), noValueText());
		}
		const Definition* multimeter = library.definition(stableId("multimeter"));
		TEST_ASSERT(multimeter && multimeter->pins().size() == 3);
		const Definition* wattmeter = library.definition(stableId("wattmeter"));
		TEST_ASSERT(wattmeter && wattmeter->pins().size() == 4);
	}

	// G1 24 V on R1 and R2 (10 kohm each); the voltmeter P1 across R2 reads the voltage across R2, which its 10 Mohm
	// pulls down by less than 0.1 % from the unloaded 12 V; it shows "12.0 V".
	TEST_FUNCTION(voltmeterLoadsDivider)
	{
		TEST_START;
		using namespace InstrumentTestHelpers;
		using namespace ImpedanceTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const std::map<QString, ParameterValue> tenK = { { Keys::kResistance, 10000.0 } };
		std::vector<PartAt> parts;
		std::vector<WireAt> wires;
		addSeries(parts, wires, { "supply", 0, 10, "G1" }, 0, 0, 12, { { "resistor", 0, 0, "R1", tenK }, { "resistor", 0, 0, "R2", tenK } });
		const Project unloaded = buildCircuit(library, parts, wires);
		parts.push_back({ "voltmeter", 12, 16, "P1" });
		wires.push_back({ 6, 14, 12, 14 });
		wires.push_back({ 6, 18, 12, 18 });
		const Project project = buildCircuit(library, parts, wires);

		Simulation reference(SimulationTestHelpers::compiled(unloaded));
		reference.advance(0.01);
		const double open = IdealWireTestHelpers::across(reference, unloaded, "R2.1", "R2.2");
		TEST_ASSERT(relative(open, 12.0, 1e-3));
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		const double reading = SimulationTestHelpers::number(simulation, project, "P1.value");
		TEST_ASSERT(relative(reading, IdealWireTestHelpers::across(simulation, project, "R2.1", "R2.2"), 1e-9));
		TEST_ASSERT_M(reading < open && relative(reading, open, 1e-3), std::to_string(reading));
		const double parallel = 1 / (1 / 10000.0 + 1 / 10e6);
		TEST_ASSERT(relative(reading / open, (parallel / (10000 + parallel)) / 0.5, 1e-6));
		TEST_COMPARE(shown(simulation, project, "P1"), QString("12.0 V"));
		const std::optional<SignalValue> unit = signal(simulation, project, "P1.unit");
		TEST_ASSERT(unit && std::get_if<QString>(&*unit) && *std::get_if<QString>(&*unit) == "V");
	}

	// G1 24 V, R1 100 ohm and the ammeter P1 in series: P1 reads the current through R1 (0.24 A, positive from + to -)
	// and is an ideal connection (no voltage across it).
	TEST_FUNCTION(ammeterReadsSeriesCurrent)
	{
		TEST_START;
		using namespace InstrumentTestHelpers;
		using namespace ImpedanceTestHelpers;

		const Project project = onSupply(loadOrEmpty(kLibraryPath),
			{ { "resistor", 0, 0, "R1", { { Keys::kResistance, 100.0 } } }, { "ammeter", 0, 0, "P1" } });
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		const double reading = SimulationTestHelpers::number(simulation, project, "P1.value");
		const std::optional<double> current = partCurrent(*simulation.frame(), SimulationTestHelpers::partOf(project, "R1.1"));
		TEST_ASSERT(current.has_value());
		if (!current)
			return;
		TEST_ASSERT_M(reading > 0 && relative(reading, *current, 1e-9), std::to_string(reading));
		TEST_ASSERT(relative(reading, 0.24, 1e-3));
		TEST_ASSERT(relative(IdealWireTestHelpers::across(simulation, project, "R1.1", "R1.2"), 24.0, 1e-9));	// no drop on P1
		TEST_COMPARE(shown(simulation, project, "P1"), QString("240 mA"));
	}

	// Mains X1 230 V, the wattmeter P1 (current path in series, voltage path U+ on the feed and U- on the return)
	// and R1 (100 ohm) and L1 (0.1 H, 1 ohm) in series: P1 reads the active power the two take (partPower).
	TEST_FUNCTION(wattmeterReadsLoadPower)
	{
		TEST_START;
		using namespace InstrumentTestHelpers;
		using namespace ImpedanceTestHelpers;

		std::vector<PartAt> parts;
		std::vector<WireAt> wires;
		addSeries(parts, wires, { "grid1", 0, 10, "X1" }, 2, 2, 10,
				  { { "wattmeter", 0, 0, "P1" }, { "resistor", 0, 0, "R1", { { Keys::kResistance, 100.0 } } }, { "inductor", 0, 0, "L1" } });
		// P1 at (6,10): U+ (4,9) to the feed wire (2,8)-(6,8), U- (4,11) to the return pin of X1 at (2,10).
		wires.push_back({ 4, 9, 4, 8 });
		wires.push_back({ 4, 11, 2, 11 });
		wires.push_back({ 2, 11, 2, 10 });
		const Project project = buildCircuit(loadOrEmpty(kLibraryPath), parts, wires);
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.01);
		const std::optional<PartPower> r = partPower(*simulation.frame(), SimulationTestHelpers::partOf(project, "R1.1"));
		const std::optional<PartPower> l = partPower(*simulation.frame(), SimulationTestHelpers::partOf(project, "L1.1"));
		TEST_ASSERT(r && l);
		if (!r || !l)
			return;
		const double reading = SimulationTestHelpers::number(simulation, project, "P1.value");
		const double x = kTwoPi * 50 * 0.1;
		const double current = 230 / std::abs(Complex(101, x));
		TEST_ASSERT_M(relative(reading, r->p + l->p, 1e-9), std::to_string(reading) + " vs " + std::to_string(r->p + l->p));
		TEST_ASSERT(relative(reading, current * current * 101, 1e-6));
	}

	// The multimeter P1 in mode resistance across R1 (470 ohm) without a source: 470 ohm within 0.5 %, "470 Ω".
	TEST_FUNCTION(ohmmeterReadsResistor)
	{
		TEST_START;
		using namespace InstrumentTestHelpers;

		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "resistor", 4, 10, "R1", { { Keys::kResistance, 470.0 } } }, { "multimeter", 10, 10, "P1", { { Keys::kMode, 3.0 } } } },
			{ { 4, 8, 10, 8 }, { 4, 12, 10, 12 } });
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.05);
		const double reading = SimulationTestHelpers::number(simulation, project, "P1.value");
		TEST_ASSERT_M(relative(reading, 470.0, 5e-3), std::to_string(reading));
		TEST_ASSERT(!raised(*simulation.frame(), "runtime.ohmmeterLive"));
		TEST_ASSERT(!SimulationTestHelpers::flag(simulation, project, "P1.continuity"));
		TEST_COMPARE(shown(simulation, project, "P1"), QString::fromUtf8("470 Ω"));

		// Without anything on its terminals it reads over range.
		const Project open = buildCircuit(loadOrEmpty(kLibraryPath), { { "multimeter", 10, 10, "P1", { { Keys::kMode, 3.0 } } } }, {});
		Simulation openSimulation(SimulationTestHelpers::compiled(open));
		openSimulation.advance(0.05);
		TEST_COMPARE(shown(openSimulation, open, "P1"), QString("OL"));
	}

	// G1 24 V on R1 (470 ohm) with the multimeter P1 across R1 in mode resistance: no value (the dash) and
	// runtime.ohmmeterLive; switched to V DC it reads 24 V and the condition clears.
	TEST_FUNCTION(ohmmeterOnLiveCircuit)
	{
		TEST_START;
		using namespace InstrumentTestHelpers;
		using namespace ImpedanceTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		std::vector<PartAt> parts;
		std::vector<WireAt> wires;
		addSeries(parts, wires, { "supply", 0, 10, "G1" }, 0, 0, 12, { { "resistor", 0, 0, "R1", { { Keys::kResistance, 470.0 } } } });
		parts.push_back({ "multimeter", 12, 10, "P1", { { Keys::kMode, 3.0 } } });
		wires.push_back({ 6, 8, 12, 8 });
		wires.push_back({ 6, 12, 12, 12 });
		const Project project = buildCircuit(library, parts, wires);
		Simulation simulation(SimulationTestHelpers::compiled(project));
		simulation.advance(0.05);
		const std::optional<SignalValue> value = signal(simulation, project, "P1.value");
		TEST_ASSERT(value && std::get_if<QString>(&*value) && std::get_if<QString>(&*value)->isEmpty());
		TEST_COMPARE(shown(simulation, project, "P1"), noValueText());
		TEST_ASSERT(raised(*simulation.frame(), "runtime.ohmmeterLive"));

		simulation.post(TunableTestHelpers::parameterStimulus(project, "P1.value", Keys::kMode, 0.0, simulation.time()));
		simulation.advance(0.05);
		TEST_ASSERT(relative(SimulationTestHelpers::number(simulation, project, "P1.value"), 24.0, 1e-3));
		TEST_ASSERT(!raised(*simulation.frame(), "runtime.ohmmeterLive"));
		TEST_COMPARE(shown(simulation, project, "P1"), QString("24.0 V"));
	}

	// Mode continuity: true on 22 ohm, false on 100 ohm.
	TEST_FUNCTION(continuityBelowLimit)
	{
		TEST_START;
		using namespace InstrumentTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const double ohm : { 22.0, 49.0, 51.0, 100.0 })
		{
			const Project project = buildCircuit(library,
				{ { "resistor", 4, 10, "R1", { { Keys::kResistance, ohm } } }, { "multimeter", 10, 10, "P1", { { Keys::kMode, 4.0 } } } },
				{ { 4, 8, 10, 8 }, { 4, 12, 10, 12 } });
			Simulation simulation(SimulationTestHelpers::compiled(project));
			simulation.advance(0.05);
			TEST_ASSERT_M(SimulationTestHelpers::flag(simulation, project, "P1.continuity") == (ohm < 50), std::to_string(ohm));
			const double reading = SimulationTestHelpers::number(simulation, project, "P1.value");
			TEST_ASSERT_M(relative(reading, ohm, 1e-4), std::to_string(ohm) + " reads " + std::to_string(reading));
		}
	}

	TEST_FUNCTION(valueText)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const QString dash = QString(QChar(0x2014));
		TEST_COMPARE(noValueText(), dash);
		TEST_COMPARE(valueRuleText("{value} V", SignalValue(24.0)), QString("24.0 V"));
		TEST_COMPARE(valueRuleText("{value} V", SignalValue(0.012345)), QString("12.3 mV"));
		TEST_COMPARE(valueRuleText("{value} V", SignalValue(-0.5)), QString("-500 mV"));
		TEST_COMPARE(valueRuleText("{value} A", SignalValue(1234.0)), QString("1.23 kA"));
		TEST_COMPARE(valueRuleText("{value} W", SignalValue(999.6)), QString("1.00 kW"));
		TEST_COMPARE(valueRuleText("{value} V", SignalValue(9.996)), QString("10.0 V"));
		TEST_COMPARE(valueRuleText("{value:4} V", SignalValue(230.0)), QString("230.0 V"));
		TEST_COMPARE(valueRuleText("{value}", SignalValue(4.7e6)), QString("4.70M"));
		TEST_COMPARE(valueRuleText("{value} V", SignalValue(0.0)), QString("0.00 V"));
		TEST_COMPARE(valueRuleText("{value} V", SignalValue(std::nan(""))), dash);
		TEST_COMPARE(valueRuleText("{value} V", std::nullopt), dash);
		TEST_COMPARE(valueRuleText("{value} V", SignalValue(QString())), dash);
		TEST_COMPARE(valueRuleText("{value} V", SignalValue(QStringLiteral("OL"))), QString("OL"));
		TEST_COMPARE(valueRuleText("{value}", SignalValue(true)), QString("1.00"));
		const AnimationState::Signals unit = [](const QString& name) -> std::optional<SignalValue> {
			if (name == "unit")
				return SignalValue(QString::fromUtf8("Ω"));
			return std::nullopt;
		};
		TEST_COMPARE(valueRuleText("{value} {unit}", SignalValue(470.0), unit), QString::fromUtf8("470 Ω"));
		TEST_COMPARE(valueRuleText("{value} {unit}", SignalValue(4700.0), unit), QString::fromUtf8("4.70 kΩ"));
		TEST_COMPARE(valueRuleText("U = {value} V ({missing})", SignalValue(1.5), unit), QString("U = 1.50 V ()"));
	}

	// A text rule is written with its format and read back equal; the library keeps its bytes.
	TEST_FUNCTION(textRuleRoundTrip)
	{
		TEST_START;
		using namespace InstrumentTestHelpers;

		Project library;
		Diagnostic error;
		TEST_ASSERT(loadProject(kLibraryPath, library, error));
		Definition* part = library.definition(stableId("voltmeter"));
		TEST_ASSERT(part && symbolOf(*part));
		if (!part || !symbolOf(*part))
			return;
		Symbol& symbol = part->symbols.at("IEC");
		SymbolShape shape;
		shape.type = SymbolShape::Type::Text;
		shape.position = QPointF(1.5, 1.5);
		shape.text = noValueText();
		SymbolRule rule;
		rule.kind = SymbolRule::Kind::Proportional;
		rule.target = SymbolRule::Target::Text;
		rule.signal = Keys::kValue;
		rule.base = 1.0;
		rule.factor = 1000.0;
		rule.format = QStringLiteral("{value:4} mV");
		shape.rules.push_back(rule);
		symbol.shapes.push_back(shape);

		const QByteArray written = writeProject(library);
		TEST_ASSERT(written.contains("\"format\": \"{value:4} mV\""));
		Project reloaded;
		TEST_ASSERT(readProject(written, reloaded, error));
		const Definition* again = reloaded.definition(stableId("voltmeter"));
		TEST_ASSERT(again && symbolOf(*again) && symbolOf(*again)->shapes.back() == shape);
		TEST_ASSERT(writeProject(reloaded) == written);
	}

	// A reader that does not know a rule's target (as readers before T-178 do not know "text") keeps the rule raw
	// and writes it back byte for byte; a text rule that is not proportional is kept raw the same way.
	TEST_FUNCTION(unknownTargetKeptRaw)
	{
		TEST_START;
		using namespace InstrumentTestHelpers;

		QFile file(kLibraryPath);
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		const QByteArray original = FileTestHelpers::withCurrentVersion(file.readAll());
		for (const QByteArray& replaced : { QByteArray("\"target\": \"caption\""), QByteArray("\"target\": \"text\"") })
		{
			QByteArray data = original;
			data.replace("\"target\": \"text\"", replaced);
			if (replaced.contains("\"text\""))
				data.replace("\"kind\": \"proportional\",\n                                    \"signal\": \"value\"",
							 "\"kind\": \"rate\",\n                                    \"signal\": \"value\"");
			TEST_ASSERT(data != original);
			Project project;
			Diagnostic error;
			TEST_ASSERT_M(readProject(data, project, error), (error.code + " " + error.arguments.join(' ')).toStdString());
			const Definition* part = project.definition(stableId("ammeter"));
			TEST_ASSERT(part && !valueRule(*part));
			bool raw = false;
			if (part && symbolOf(*part))
				for (const SymbolShape& shape : symbolOf(*part)->shapes)
					for (const SymbolRule& rule : shape.rules)
						raw = raw || (rule.kind == SymbolRule::Kind::Unknown && rule.raw.value("format").toString() == "{value} A");
			TEST_ASSERT(raw);
			const QByteArray written = writeProject(project);
			TEST_ASSERT_M(written == data, FileTestHelpers::firstDifference(written, data));
		}
	}
};

TEST_INSTANTIATE(TST_instruments);
