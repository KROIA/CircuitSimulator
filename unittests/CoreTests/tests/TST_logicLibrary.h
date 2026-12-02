// @file TST_logicLibrary.h
// @brief Tests of the second standard library, logic-basics.csim (T-198): its parts and metadata, load and save byte for
// byte, every gate's truth table from the library parts (the electrical/logic bridges of T-200 in TST_bridges, the IEC
// blocks of T-199 in TST_logicBlocks), the constants, the logic switch and button, the indicator and
// the numeric displays, the pins the variants keep, the clock's period and duty to within one step, the clock with
// enable, file.updateDefinitions from the logic library and the Insert-tab listing. No sleeps, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_busCompile.h"
#include "tests/TST_compile.h"
#include "tests/TST_library.h"
#include "tests/TST_logicEngine.h"
#include "tests/TST_simulation.h"
#include "ui/PlaceTool.h"
#include <cmath>

namespace LogicLibraryTestHelpers
{
	using namespace CircuitSimulator;

	const QString kLogicLibraryPath = QStringLiteral(":/library/logic-basics.csim");

	// The part types of the library by category, in Insert-tab order; the variants follow their base part. The gates
	// have no input-count variants since T-234 (an instance sets its own count).
	inline const std::vector<std::pair<const char*, std::vector<const char*>>>& logicCategories()
	{
		static const std::vector<std::pair<const char*, std::vector<const char*>>> categories = {
			{ "logic.gates", { "logic_and2", "logic_or2", "logic_xor2", "logic_not", "logic_nand2", "logic_nor2" } },
			{ "logic.operate", { "logic_switch", "logic_button", "logic_const_bit", "logic_const_int", "logic_const_real", "logic_clock",
								 "logic_clock_en", "logic_indicator", "logic_display_int", "logic_display_real" } },
			{ "logic.io", { "logic_di", "logic_do", "logic_relay", "logic_ai", "logic_ao" } },	// T-200
			{ "logic.blocks", { "logic_ton", "logic_tof", "logic_tp", "logic_ctu", "logic_ctd", "logic_sr", "logic_rs", "logic_r_trig", "logic_f_trig",
								"logic_gt_int", "logic_ge_int", "logic_eq_int", "logic_ne_int", "logic_le_int", "logic_lt_int",
								"logic_gt_real", "logic_ge_real", "logic_eq_real", "logic_ne_real", "logic_le_real", "logic_lt_real",
								"logic_add_int", "logic_sub_int", "logic_mul_int", "logic_div_int",
								"logic_add_real", "logic_sub_real", "logic_mul_real", "logic_div_real",
								"logic_bool_to_int", "logic_int_to_real", "logic_real_to_int" } },	// T-199
		};
		return categories;
	}

	inline Project logicLibrary()
	{
		return LibraryTestHelpers::loadOrEmpty(kLogicLibraryPath);
	}

	using LibraryTestHelpers::PartAt;
	using LibraryTestHelpers::WireAt;

	inline std::string valueOf(const Simulation& simulation, const Project& project, const QString& notation)
	{
		return LogicEngineTestHelpers::valueText(*simulation.frame(), project, notation);
	}

	inline std::string valueOf(const Simulation& simulation, const Project& project, const char* notation)
	{
		return valueOf(simulation, project, QString::fromLatin1(notation));
	}

	// The gate type, its kind and its number of inputs (an AND, OR, NAND or NOR with 3 or 4 sets Instance::inputs).
	struct GateType
	{
		const char* type;
		QString kind;
		int inputs;
	};

	inline std::vector<GateType> gateTypes()
	{
		std::vector<GateType> gates;
		const std::pair<const char*, QString> families[] = { { "and", Keys::kAnd }, { "or", Keys::kOr }, { "nand", Keys::kNand }, { "nor", Keys::kNor } };
		static std::vector<std::string> names;	// keeps the type strings alive
		names.reserve(4);
		for (const auto& [family, kind] : families)
		{
			names.push_back(std::string("logic_") + family + "2");
			for (int inputs = 2; inputs <= 4; ++inputs)
				gates.push_back({ names.back().c_str(), kind, inputs });
		}
		gates.push_back({ "logic_xor2", Keys::kXor, 2 });
		gates.push_back({ "logic_not", Keys::kNot, 1 });
		return gates;
	}
}

class TST_logicLibrary : public UnitTest::Test
{
	TEST_CLASS(TST_logicLibrary)
public:
	TST_logicLibrary()
		: Test("TST_logicLibrary")
	{
		ADD_TEST(TST_logicLibrary::libraryLoads);
		ADD_TEST(TST_logicLibrary::libraryLoadSaveIsByteIdentical);
		ADD_TEST(TST_logicLibrary::metadata);
		ADD_TEST(TST_logicLibrary::gateTruthTables);
		ADD_TEST(TST_logicLibrary::variantsKeepPins);
		ADD_TEST(TST_logicLibrary::constants);
		ADD_TEST(TST_logicLibrary::switchAndButton);
		ADD_TEST(TST_logicLibrary::displays);
		ADD_TEST(TST_logicLibrary::clockPeriodAndDuty);
		ADD_TEST(TST_logicLibrary::clockWithEnable);
		ADD_TEST(TST_logicLibrary::updateDefinitions);
		ADD_TEST(TST_logicLibrary::insertTabListing);
		ADD_TEST(TST_logicLibrary::potentialTypesAcrossDefinitions);
	}

private:
	// A root with an integer constant on the potential "D" and a block A1 whose sheet has the potential "D" on a part of
	// `innerType` ("logic_switch": bit, "logic_const_int": int).
	static CircuitSimulator::Project potentialFixture(const char* innerType, CircuitSimulator::Id& rootLabel, CircuitSimulator::Id& innerLabel,
													  QUuid& innerId)
	{
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = LogicLibraryTestHelpers::logicLibrary();
		Project project = buildCircuit(library, { { "logic_const_int", 0, 10, "" } }, { { 3, 10, 6, 10 } });
		if (const Definition* part = library.definition(stableId(innerType)))
			project.addDefinition(*part);
		Definition inner(Definition::Kind::Block);
		inner.name = { { "en", "Inner" } };
		const Id innerSheet = inner.addSheet("Main");
		Instance part;
		part.definition = stableId(innerType);
		part.position = QPoint(0, 10);
		const Id partId = inner.addInstance(innerSheet, part);
		inner.setDevice(partId, inner.addDevice(QStringLiteral("S1")));
		inner.addWire(innerSheet, { {}, { QPoint(3, 10), QPoint(6, 10) } });
		Label label;
		label.kind = Label::Kind::Potential;
		label.name = QStringLiteral("D");
		label.position = QPoint(6, 10);
		innerLabel = inner.addLabel(innerSheet, label);
		innerId = inner.id();
		project.addDefinition(inner);
		Definition& root = *project.definition(project.root);
		const Id rootSheet = root.sheets().front().id();
		rootLabel = root.addLabel(rootSheet, label);
		Instance block;
		block.definition = inner.id();
		block.position = QPoint(30, 30);
		const Id blockId = root.addInstance(rootSheet, block);
		root.setDevice(blockId, root.addDevice(QStringLiteral("A1")));
		return project;
	}

	// A potential name joins logic nets across definitions (T-198, open point of T-196): nets of one signal type join
	// without a finding; an integer net and a bit net of one name are compile.logicTypeMismatch, once, at both labels.
	TEST_FUNCTION(potentialTypesAcrossDefinitions)
	{
		TEST_START;
		using namespace CircuitSimulator;

		Id rootLabel = 0;
		Id innerLabel = 0;
		QUuid innerId;
		{
			const Project project = potentialFixture("logic_const_int", rootLabel, innerLabel, innerId);
			const CompileResult result = compile(project, project.root);
			TEST_ASSERT_M(result.model != nullptr, CompileTestHelpers::codes(result));
			TEST_COMPARE(int(BusCompileTestHelpers::withCode(result, "compile.logicTypeMismatch").size()), 0);
		}
		const Project project = potentialFixture("logic_switch", rootLabel, innerLabel, innerId);
		const CompileResult result = compile(project, project.root);
		TEST_ASSERT(result.model == nullptr);
		const std::vector<Diagnostic> found = BusCompileTestHelpers::withCode(result, "compile.logicTypeMismatch");
		TEST_COMPARE(int(found.size()), 1);
		if (found.size() != 1)
			return;
		TEST_COMPARE(found.front().arguments, QStringList({ "D", "int", "A1:D", "bit" }));
		TEST_COMPARE(int(found.front().locations.size()), 2);
		if (found.front().locations.size() == 2)
		{
			TEST_ASSERT(found.front().locations[0].element == rootLabel);
			TEST_ASSERT(found.front().locations[1].element == innerLabel && found.front().locations[1].definition == innerId);
		}
	}

	// The library holds 53 parts: 6 gates (T-234: no input-count variants), 10 operating and display parts (the clock
	// with enable a variant of the clock), 5 electrical/logic bridges (T-200) and 32 IEC function blocks (T-199), every one compiles: each behaviour is
	// simulated and pin rule satisfied. Only a bridge has electrical pins; it has one logic pin, the last.
	TEST_FUNCTION(libraryLoads)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		Project library;
		Diagnostic error;
		TEST_ASSERT_M(loadProject(kLogicLibraryPath, library, error), describe(error));
		TEST_COMPARE(library.definitions().size(), std::size_t(53));
		TEST_COMPARE(library.properties.title, QString("Logic basics"));
		const QStringList behaviours = { Keys::kGate,	   Keys::kClock,   Keys::kConstant, Keys::kLogicSwitch, Keys::kIndicator,	Keys::kDisplay, Keys::kBridge,
										 Keys::kTimer,	   Keys::kCounter, Keys::kFlipFlop, Keys::kEdge,		Keys::kCompare,		Keys::kArithmetic, Keys::kConvert };
		std::string problems;
		for (const auto& [id, part] : library.definitions())
		{
			const std::string name = localized(part.name, "en").toStdString();
			if (part.kind() != Definition::Kind::Part || !behaviours.contains(part.behaviour))
				problems += "\n  behaviour of " + name;
			if (!implementedBehaviours().contains(part.behaviour))
				problems += "\n  not simulated: " + name;
			const std::optional<PinRule> rule = behaviourPinRule(part);
			if (!rule || !rule->allows(int(part.pins().size())))
				problems += "\n  pin count of " + name;
			const bool bridge = part.behaviour == Keys::kBridge;
			int logicPins = 0;
			for (const PinDecl& pin : part.pins())
			{
				const bool logic = pin.domain == Keys::kLogic;
				logicPins += logic ? 1 : 0;
				if ((!logic && !(bridge && pin.domain == Keys::kElectrical)) || pin.designation != pin.name)
					problems += "\n  pin " + pin.name.toStdString() + " of " + name;
			}
			if (bridge && (logicPins != 1 || part.pins().empty() || part.pins().back().domain != Keys::kLogic))
				problems += "\n  logic pin of " + name;
		}
		TEST_ASSERT_M(problems.empty(), "logic library:" + problems);
		// One instance of each part compiles on its own.
		for (const auto& [category, types] : logicCategories())
			for (const char* type : types)
			{
				const Definition* part = library.definition(stableId(type));
				const QString tag = part && !part->tagLetter.isEmpty() ? part->tagLetter + "1" : QString();
				const Project project = buildCircuit(library, { { type, 10, 10, tag } }, {});
				TEST_ASSERT_M(SimulationTestHelpers::compiled(project) != nullptr, std::string("compile ") + type);
			}
	}

	TEST_FUNCTION(libraryLoadSaveIsByteIdentical)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		const QByteArray expected = withCurrentVersion(readAll(kLogicLibraryPath));
		Project library;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, library, error), describe(error));
		const QByteArray written = writeProject(library);
		TEST_ASSERT_M(written == expected, firstDifference(written, expected));
	}

	// Names and descriptions in both languages, the categories and their names, the device tag letters (IEC 81346-2:
	// gates, bridges and IEC blocks K, switch and button S, indicator and displays P, clocks G, constants none), revision 1 (the
	// constants revision 2 with a note in both languages: their device tag moved above the box, I-057; the AND, OR, NAND
	// and NOR revision 2: 2 to 8 inputs, T-234), the variants.
	TEST_FUNCTION(metadata)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		const Project library = logicLibrary();
		const auto both = [](const LocalizedText& text) { return !localized(text, "en").isEmpty() && !localized(text, "de").isEmpty(); };
		std::string problems;
		std::size_t parts = 0;
		for (const auto& [category, types] : logicCategories())
		{
			LocalizedText categoryName;
			for (const char* type : types)
			{
				++parts;
				const Definition* part = library.definition(stableId(type));
				if (!part)
				{
					problems += std::string("\n  missing ") + type;
					continue;
				}
				if (part->category != category || !both(part->categoryName) || (!categoryName.empty() && part->categoryName != categoryName))
					problems += std::string("\n  category of ") + type;
				categoryName = part->categoryName;
				if (!both(part->name) || !both(part->description))
					problems += std::string("\n  name or description of ") + type;
				// The relay output revision 2 too: its contact mirror below left of the terminals (T-224).
				const bool constant = part->behaviour == Keys::kConstant;
				const bool second = constant || std::string(type) == "logic_relay" || takesInputCount(*part);
				if (part->revision != (second ? 2 : 1))
					problems += std::string("\n  revision of ") + type;
				if (second && (part->changeNotes.size() != 1 || part->changeNotes.front().revision != 2 || !both(part->changeNotes.front().text)))
					problems += std::string("\n  change note of ") + type;
				for (const ParameterDecl& parameter : part->parameters)
					if (!both(parameter.label))
						problems += std::string("\n  label of ") + type + "." + parameter.key.toStdString();
				for (const ActionDecl& action : part->actions)
					if (!both(action.label))
						problems += std::string("\n  label of ") + type + "." + action.key.toStdString();
				const QStringList processing = { Keys::kGate,	 Keys::kBridge, Keys::kTimer,	   Keys::kCounter,
												 Keys::kFlipFlop, Keys::kEdge,	 Keys::kCompare, Keys::kArithmetic, Keys::kConvert };
				const QString letter = processing.contains(part->behaviour) ? "K"
									   : part->behaviour == Keys::kLogicSwitch ? "S"
									   : part->behaviour == Keys::kIndicator || part->behaviour == Keys::kDisplay ? "P"
									   : part->behaviour == Keys::kClock ? "G"
																		  : "";
				if (part->tagLetter != letter)
					problems += std::string("\n  tag letter of ") + type;
			}
		}
		TEST_COMPARE(parts, library.definitions().size());
		TEST_ASSERT_M(problems.empty(), "logic library metadata:" + problems);
		TEST_COMPARE(localized(library.definition(stableId("logic_and2"))->name, "de"), QString("UND"));
		TEST_COMPARE(localized(library.definition(stableId("logic_and2"))->categoryName, "en"), QString("Gates"));
		TEST_COMPARE(localized(library.definition(stableId("logic_switch"))->categoryName, "de"), QString("Bedienen und Anzeigen"));
		// Variants: the clock with enable of the clock. The AND, OR, NAND and NOR take an input count (T-234) and have no
		// variants; XOR and NOT take none.
		for (const char* family : { "and", "or", "nand", "nor" })
		{
			const Definition* base = library.definition(stableId((std::string("logic_") + family + "2").c_str()));
			TEST_ASSERT(base->variantOf.isNull() && takesInputCount(*base) && ownInputs(*base) == 2);
			for (int inputs = 3; inputs <= 4; ++inputs)
				TEST_ASSERT(library.definition(stableId((std::string("logic_") + family + std::to_string(inputs)).c_str())) == nullptr);
		}
		TEST_ASSERT(!takesInputCount(*library.definition(stableId("logic_xor2"))) && !takesInputCount(*library.definition(stableId("logic_not"))));
		TEST_ASSERT(library.definition(stableId("logic_clock_en"))->variantOf == stableId("logic_clock"));
		// Toggle and hold.
		const auto modeOf = [&](const char* type) {
			const std::vector<ActionDecl>& actions = library.definition(stableId(type))->actions;
			const bool one = actions.size() == 1 && actions.front().key == Keys::kSwitchManual && actions.front().defaultBinding.size() == 1;
			return one ? actions.front().defaultBinding.front().mode : ActionSource::Mode::Toggle;
		};
		TEST_ASSERT(modeOf("logic_switch") == ActionSource::Mode::Toggle);
		TEST_ASSERT(modeOf("logic_button") == ActionSource::Mode::Hold);
	}

	// Every gate of the library with every combination of 0 and 1 at its inputs (constant bits wired to the inputs).
	TEST_FUNCTION(gateTruthTables)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		const Project library = logicLibrary();
		struct Row
		{
			QString tag;
			QString kind;
			std::vector<char> inputs;
		};
		std::vector<Row> rows;
		std::vector<PartAt> parts;
		std::vector<WireAt> wires;
		int y = 10;
		for (const GateType& gate : gateTypes())
			for (int bits = 0; bits < (1 << gate.inputs); ++bits)
			{
				Row row{ QStringLiteral("K%1").arg(rows.size() + 1), gate.kind, {} };
				parts.push_back({ gate.type, 30, y, row.tag, {}, gate.inputs > 2 ? gate.inputs : 0 });
				for (int k = 1; k <= gate.inputs; ++k)
				{
					const bool one = bits & (1 << (k - 1));
					row.inputs.push_back(one ? '1' : '0');
					const int inputY = y + (gate.inputs == 1 ? 0 : 2 * k - 3);	// top-aligned inputs
					parts.push_back({ "logic_const_bit", 10, inputY, "", { { Keys::kValue, one ? 1.0 : 0.0 } } });
					wires.push_back({ 13, inputY, 27, inputY });
				}
				rows.push_back(row);
				y += 10;
			}
		const Project project = buildCircuit(library, parts, wires);
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_COMPARE(rows.size(), std::size_t(4 * (4 + 8 + 16) + 4 + 2));
		for (const Row& row : rows)
		{
			const std::string got = valueOf(simulation, project, row.tag + ".OUT");
			const std::string want = LogicEngineTestHelpers::expected(row.kind, row.inputs);
			TEST_ASSERT_M(got == want, row.kind.toStdString() + "(" + std::string(row.inputs.begin(), row.inputs.end()) + ") = " + got + ", want " + want);
		}
	}

	// A variant keeps the pins of its base part (id, name, designation, position): a wire on IN1, IN2 or OUT stays on its
	// pin when the input count changes; the added inputs follow on the pitch of 2.
	TEST_FUNCTION(variantsKeepPins)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		const Project library = logicLibrary();
		std::string problems;
		for (const auto& [id, part] : library.definitions())
		{
			if (part.variantOf.isNull())
				continue;
			const Definition* base = library.definition(part.variantOf);
			if (!base || base->behaviour != part.behaviour || base->parameters.size() != part.parameters.size())
			{
				problems += "\n  base of " + localized(part.name, "en").toStdString();
				continue;
			}
			for (const PinDecl& pin : base->pins())
			{
				const PinDecl* kept = part.pin(pin.id());
				if (!kept || kept->name != pin.name || kept->designation != pin.designation || kept->position != pin.position
					|| kept->signalType != pin.signalType)
					problems += "\n  pin " + pin.name.toStdString() + " of " + localized(part.name, "en").toStdString();
			}
		}
		TEST_ASSERT_M(problems.empty(), "variants:" + problems);
		// The AND with four inputs (T-234): inputs at y -1, 1, 3, 5 (IN1 to IN4 top to bottom, top-aligned), OUT at (3, 0).
		const Definition and4 = withInputs(*library.definition(stableId("logic_and2")), 4);
		std::vector<int> ys;
		for (const char* name : { "IN1", "IN2", "IN3", "IN4" })
			for (const PinDecl& pin : and4.pins())
				if (pin.name == name)
					ys.push_back(pin.position.y());
		TEST_ASSERT(ys == (std::vector<int>{ -1, 1, 3, 5 }));
	}

	// Constants: the bit is 1 for a value other than 0; the integer rounds; the real is the value. Their value is tunable.
	TEST_FUNCTION(constants)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		const Project library = logicLibrary();
		// The constants drive gates (bit) and displays (int, real) so the notation reaches their nets.
		const Project project = buildCircuit(library,
			{ { "logic_const_bit", 10, 10, "" }, { "logic_and2", 20, 11, "K1" }, { "logic_const_bit", 10, 12, "", { { Keys::kValue, 0.0 } } },
			  { "logic_const_int", 10, 20, "", { { Keys::kValue, 2.6 } } }, { "logic_display_int", 20, 20, "P1" },
			  { "logic_const_int", 10, 24, "", { { Keys::kValue, -7.4 } } }, { "logic_display_int", 20, 24, "P2" },
			  { "logic_const_real", 10, 28, "", { { Keys::kValue, 3.14159 } } }, { "logic_display_real", 20, 28, "P3" } },
			{ { 13, 10, 17, 10 }, { 13, 12, 17, 12 }, { 13, 20, 17, 20 }, { 13, 24, 17, 24 }, { 13, 28, 17, 28 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_COMPARE(valueOf(simulation, project, "K1.IN1"), std::string("1"));
		TEST_COMPARE(valueOf(simulation, project, "K1.IN2"), std::string("0"));
		TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("0"));
		TEST_COMPARE(SimulationTestHelpers::number(simulation, project, "P1.IN"), 3.0);
		TEST_COMPARE(SimulationTestHelpers::number(simulation, project, "P2.IN"), -7.0);
		TEST_ASSERT(std::abs(SimulationTestHelpers::number(simulation, project, "P3.IN") - 3.14159) < 1e-12);
		// Tuned while running: the second bit constant to 1.
		Stimulus tune;
		tune.time = simulation.time();
		InstancePath constant;
		const Definition& root = *project.definition(project.root);
		for (const Instance& instance : root.sheets().front().instances())
			if (instance.definition == stableId("logic_const_bit") && instance.position == QPoint(10, 12))
				constant = { instance.id() };
		tune.target = constant;
		tune.action = Keys::kValue;
		tune.kind = Stimulus::Kind::SetParameter;
		tune.amount = 1.0;
		simulation.post(tune);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_COMPARE(valueOf(simulation, project, "K1.OUT"), std::string("1"));
	}

	// The logic switch toggles with each click, starting from its initial state; the button is 1 while held; the
	// indicator's signal `on` follows its input.
	TEST_FUNCTION(switchAndButton)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;
		using SimulationTestHelpers::flag;
		using SimulationTestHelpers::post;

		const Project library = logicLibrary();
		const Project project = buildCircuit(library,
			{ { "logic_switch", 10, 10, "S1" }, { "logic_indicator", 20, 10, "P1" },
			  { "logic_switch", 10, 16, "S2", { { Keys::kInitialState, true } } }, { "logic_indicator", 20, 16, "P2" },
			  { "logic_button", 10, 22, "S3" }, { "logic_indicator", 20, 22, "P3" } },
			{ { 13, 10, 18, 10 }, { 13, 16, 18, 16 }, { 13, 22, 18, 22 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_COMPARE(valueOf(simulation, project, "S1.OUT"), std::string("0"));
		TEST_ASSERT(!flag(simulation, project, "P1.on"));
		TEST_COMPARE(valueOf(simulation, project, "S2.OUT"), std::string("1"));
		TEST_ASSERT(flag(simulation, project, "P2.on"));
		TEST_ASSERT(!flag(simulation, project, "P3.on"));

		// Clicks: toggles.
		post(simulation, project, "S1.OUT", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		post(simulation, project, "S2.OUT", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		post(simulation, project, "S3.OUT", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_COMPARE(valueOf(simulation, project, "S1.OUT"), std::string("1"));
		TEST_ASSERT(flag(simulation, project, "P1.on"));
		TEST_ASSERT(flag(simulation, project, "S1.on"));
		TEST_COMPARE(valueOf(simulation, project, "S2.OUT"), std::string("0"));
		TEST_ASSERT(!flag(simulation, project, "P2.on"));
		TEST_ASSERT(flag(simulation, project, "P3.on"));
		// Held: stays 1 over further steps.
		LogicEngineTestHelpers::stepOnce(simulation);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_ASSERT(flag(simulation, project, "P3.on"));
		TEST_ASSERT(flag(simulation, project, "P1.on"));
		// Released, clicked again.
		post(simulation, project, "S1.OUT", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		post(simulation, project, "S3.OUT", Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_ASSERT(!flag(simulation, project, "P1.on"));
		TEST_ASSERT(!flag(simulation, project, "P3.on"));
		TEST_COMPARE(valueOf(simulation, project, "S3.OUT"), std::string("0"));
	}

	// The numeric displays show their input with the set decimals and unit; an open input reads 0 (D-065 Q1), two
	// drivers with different values give X.
	TEST_FUNCTION(displays)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		const Project library = logicLibrary();
		const Project project = buildCircuit(library,
			{ { "logic_const_int", 10, 10, "", { { Keys::kValue, 42.0 } } }, { "logic_display_int", 20, 10, "P1" },
			  { "logic_const_real", 10, 14, "", { { Keys::kValue, 3.14159 } } }, { "logic_display_real", 20, 14, "P2", { { Keys::kUnit, QString("V") } } },
			  { "logic_const_real", 10, 18, "", { { Keys::kValue, 2.7 } } }, { "logic_display_real", 20, 18, "P3", { { Keys::kDecimals, 0.0 } } },
			  { "logic_display_int", 20, 22, "P4" }, { "logic_const_int", 10, 26, "", { { Keys::kValue, 1.0 } } },
			  { "logic_const_int", 10, 30, "", { { Keys::kValue, 2.0 } } }, { "logic_display_int", 20, 26, "P5" } },
			{ { 13, 10, 17, 10 }, { 13, 14, 17, 14 }, { 13, 18, 17, 18 }, { 13, 26, 15, 26 }, { 15, 26, 17, 26 }, { 13, 30, 15, 30 }, { 15, 30, 15, 26 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_COMPARE(valueOf(simulation, project, "P1.value"), std::string("42"));
		TEST_COMPARE(valueOf(simulation, project, "P2.value"), std::string("3.14 V"));
		TEST_COMPARE(valueOf(simulation, project, "P3.value"), std::string("3"));	// rounded to 0 decimals
		TEST_COMPARE(valueOf(simulation, project, "P4.value"), std::string("0"));
		TEST_COMPARE(valueOf(simulation, project, "P5.value"), std::string("X"));
	}

	// The clock from the library: a period of 10 steps with duty 0.3 is 3 steps high, 7 low, every period; the counts are
	// within one step of duty x period for a duty that is not a whole number of steps.
	TEST_FUNCTION(clockPeriodAndDuty)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		const Project library = logicLibrary();
		const Project project = buildCircuit(library,
			{ { "logic_clock", 10, 10, "G1", { { Keys::kPeriod, 0.010 }, { Keys::kDuty, 0.3 } } },
			  { "logic_clock", 10, 20, "G2", { { Keys::kPeriod, 0.007 }, { Keys::kDuty, 0.45 } } },
			  { "logic_indicator", 20, 10, "P1" } },
			{ { 13, 10, 18, 10 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		std::string first;
		std::string second;
		for (int k = 0; k < 70; ++k)
		{
			LogicEngineTestHelpers::stepOnce(simulation);
			first += valueOf(simulation, project, "G1.OUT");
			second += valueOf(simulation, project, "G2.OUT");
		}
		// G1 (1 ms steps): 1110000000 seven times; the indicator follows.
		std::string want;
		for (int k = 0; k < 7; ++k)
			want += "1110000000";
		TEST_COMPARE(first, want);
		TEST_ASSERT(SimulationTestHelpers::flag(simulation, project, "P1.on") == (first.back() == '1'));
		// G2: 7 steps a period, 0.45 x 7 = 3.15 high steps -> 3 (within one step), every period.
		for (int period = 0; period < 10; ++period)
		{
			const std::string one = second.substr(std::size_t(period) * 7, 7);
			const auto high = std::count(one.begin(), one.end(), '1');
			TEST_ASSERT_M(std::abs(double(high) - 0.45 * 7) <= 1.0, one);
			TEST_ASSERT_M(one.front() == '1' && one.back() == '0', one);
		}
	}

	// The clock with enable runs while EN is 1 (a logic switch); at 0 its output is 0.
	TEST_FUNCTION(clockWithEnable)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		const Project library = logicLibrary();
		const Project project = buildCircuit(library,
			{ { "logic_switch", 0, 10, "S1" }, { "logic_clock_en", 10, 10, "G1", { { Keys::kPeriod, 0.004 }, { Keys::kDuty, 0.5 } } } },
			{ { 3, 10, 7, 10 } });
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		std::string pattern;
		for (int k = 0; k < 4; ++k)
		{
			LogicEngineTestHelpers::stepOnce(simulation);
			pattern += valueOf(simulation, project, "G1.OUT");
		}
		SimulationTestHelpers::post(simulation, project, "S1.OUT", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		for (int k = 0; k < 8; ++k)
		{
			LogicEngineTestHelpers::stepOnce(simulation);
			pattern += valueOf(simulation, project, "G1.OUT");
		}
		TEST_COMPARE(pattern.substr(0, 4), std::string("0000"));
		const std::string running = pattern.substr(4);
		TEST_ASSERT_M(running.find("1100") != std::string::npos && std::count(running.begin(), running.end(), '1') == 4, pattern);
	}

	// file.updateDefinitions takes the logic library like the electrical one: an outdated copy of a gate is replaced.
	TEST_FUNCTION(updateDefinitions)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		const Project library = logicLibrary();
		context.project = buildCircuit(library, { { "logic_and2", 10, 10, "K1" }, { "logic_switch", 0, 9, "S1" } }, { { 3, 9, 7, 9 } });
		context.block = context.project.root;
		Definition* gate = context.project.definition(stableId("logic_and2"));
		TEST_ASSERT(gate != nullptr);
		if (!gate)
			return;
		gate->description = { { "en", "old" } };
		const CommandResult result = registry.run(QStringLiteral("file.updateDefinitions"), context, { { "library", kLogicLibraryPath } });
		TEST_ASSERT(result.ok);
		TEST_ASSERT(result.data.toStringList() == QStringList{ stableId("logic_and2").toString(QUuid::WithoutBraces) });
		TEST_ASSERT(*context.project.definition(stableId("logic_and2")) == *library.definition(stableId("logic_and2")));
		TEST_ASSERT(registry.run(QStringLiteral("file.updateDefinitions"), context, { { "library", kLogicLibraryPath } }).data.toStringList().isEmpty());
	}

	// The Insert tab lists every part of the logic library, the logic variants included, gates first, in the library's
	// category names; the electrical library's listing is unchanged (no variants).
	TEST_FUNCTION(insertTabListing)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using namespace LogicLibraryTestHelpers;

		const Project library = logicLibrary();
		std::vector<QUuid> want;
		for (const auto& [category, types] : logicCategories())
			for (const char* type : types)
				want.push_back(stableId(type));
		std::vector<QUuid> got;
		for (const Definition* part : PlaceTool::sortedParts(library))
			got.push_back(part->id());
		TEST_ASSERT(got == want);
		TEST_COMPARE(PlaceTool::categoryName(*library.definition(stableId("logic_or2")), "en"), QString("Gates"));
		TEST_COMPARE(PlaceTool::categoryName(*library.definition(stableId("logic_display_real")), "de"), QString("Bedienen und Anzeigen"));
		const Project electrical = loadOrEmpty(kLibraryPath);
		for (const Definition* part : PlaceTool::sortedParts(electrical))
			TEST_ASSERT(part->variantOf.isNull());
	}
};
TEST_INSTANTIATE(TST_logicLibrary);
