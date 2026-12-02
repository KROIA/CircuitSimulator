// @file TST_definitionMetadata.h
// @brief Tests of the UI metadata of definitions (T-034): parseQuantity, localized texts, the metadata in the file
// and the standard library, file.updateDefinitions, and the examples' parts against the library.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_file.h"
#include "tests/TST_library.h"
#include <QDir>
#include <cmath>

class TST_definitionMetadata : public UnitTest::Test
{
	TEST_CLASS(TST_definitionMetadata)
public:
	TST_definitionMetadata()
		: Test("TST_definitionMetadata")
	{
		ADD_TEST(TST_definitionMetadata::parseQuantityAccepts);
		ADD_TEST(TST_definitionMetadata::parseQuantityRefuses);
		ADD_TEST(TST_definitionMetadata::localizedFallsBackToEnglish);
		ADD_TEST(TST_definitionMetadata::fileWithoutMetadataLoads);
		ADD_TEST(TST_definitionMetadata::libraryHasMetadata);
		ADD_TEST(TST_definitionMetadata::updateDefinitionsReplacesById);
		ADD_TEST(TST_definitionMetadata::examplePartsEqualLibrary);
	}

private:
	static QString micro() { return QString(QChar(0x00B5)); }

	TEST_FUNCTION(parseQuantityAccepts)
	{
		TEST_START;
		using CircuitSimulator::parseQuantity;

		struct Case
		{
			QString text;
			QString unit;
			double expected;
		};
		const std::vector<Case> cases = {
			{ "24", "", 24.0 },
			{ "  24  ", "", 24.0 },
			{ "24 V", "", 24.0 },
			{ "24V", "V", 24.0 },
			{ "24,5", "V", 24.5 },
			{ "24.5 V", "V", 24.5 },
			{ "4,7k", "", 4700.0 },
			{ "4.7 k", "", 4700.0 },
			{ "4,7 k" + QString(QChar(0x03A9)), "", 4700.0 },
			{ "4,7k" + QString(QChar(0x03A9)), QString(QChar(0x03A9)), 4700.0 },
			{ "100m", "", 0.1 },
			{ "100 ms", "s", 0.1 },
			{ "1 m", "m", 1.0 },	// the unit, not milli
			{ "5 mm", "m", 0.005 },
			{ "3,3u", "", 3.3e-6 },
			{ "3,3" + micro() + "F", "F", 3.3e-6 },
			{ "3,3" + QString(QChar(0x03BC)), "", 3.3e-6 },
			{ "10n", "", 1e-8 },
			{ "22p", "", 2.2e-11 },
			{ "2M", "", 2e6 },
			{ "1,5G", "", 1.5e9 },
			{ "-12", "V", -12.0 },
			{ "+0,5", "", 0.5 },
			{ ",5", "", 0.5 },
			{ "1e3", "", 1000.0 },
			{ "2 Hz", "", 2.0 },
			{ "50 %", "%", 50.0 },
		};
		std::string problems;
		for (const Case& c : cases)
		{
			const std::optional<double> value = parseQuantity(c.text, c.unit);
			if (!value || std::abs(*value - c.expected) > 1e-12 * std::max(1.0, std::abs(c.expected)))
				problems += "\n  \"" + c.text.toStdString() + "\" unit \"" + c.unit.toStdString() + "\": got "
					+ (value ? std::to_string(*value) : std::string("nullopt"));
		}
		TEST_ASSERT_M(problems.empty(), "wrong value:" + problems);
	}

	TEST_FUNCTION(parseQuantityRefuses)
	{
		TEST_START;
		using CircuitSimulator::parseQuantity;

		const std::vector<std::pair<QString, QString>> cases = {
			{ "", "" }, { "   ", "" }, { "V", "V" }, { "k", "" }, { "abc", "" }, { "1,2,3", "" }, { "1.2,3", "" },
			{ "1 000", "" }, { "24 A", "V" }, { "24 kA", "V" }, { "24 V V", "" }, { "4,7x2", "" }, { "1e999", "" },
			{ "12-", "" }, { "--1", "" }, { "1k5", "" },
		};
		std::string problems;
		for (const auto& [text, unit] : cases)
			if (const std::optional<double> value = parseQuantity(text, unit))
				problems += "\n  \"" + text.toStdString() + "\" unit \"" + unit.toStdString() + "\": got " + std::to_string(*value);
		TEST_ASSERT_M(problems.empty(), "accepted:" + problems);
	}

	TEST_FUNCTION(localizedFallsBackToEnglish)
	{
		TEST_START;
		using CircuitSimulator::localized;

		const CircuitSimulator::LocalizedText lamp = { { "en", "Lamp" }, { "de", "Meldeleuchte" } };
		TEST_ASSERT(localized(lamp, "de") == "Meldeleuchte");
		TEST_ASSERT(localized(lamp, "fr") == "Lamp");
		TEST_ASSERT(localized({ { "de", "Nur Deutsch" } }, "fr").isEmpty());
		TEST_ASSERT(localized({}, "en").isEmpty());
	}

	// A file written before T-034 has no label, unit, min, max, choices, category or description; it loads with
	// them empty. Saving writes the empty metadata (and no min or max).
	TEST_FUNCTION(fileWithoutMetadataLoads)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		QString text = QString::fromUtf8(golden());
		for (const char* key : { "label", "categoryName", "description" })	// the objects: one level, or nested in choices
			text.remove(QRegularExpression(QStringLiteral("\\s*\"%1\": \\{[^{}]*\\},?").arg(QLatin1String(key))));
		text.remove(QRegularExpression(QStringLiteral("\\s*\"choices\": \\[[^\\[\\]]*\\],?")));
		text.remove(QRegularExpression(QStringLiteral("\\s*\"(category|unit|min|max)\": [^,\\n]*,?")));
		// Removing a last member leaves a trailing comma before the closing brace; drop it.
		text.replace(QRegularExpression(QStringLiteral(",(\\s*\\})")), QStringLiteral("\\1"));
		// A placeholder instance keeps a text parameter named "label"; that one stays.
		TEST_ASSERT_M(!text.contains("\"label\": {") && !text.contains("\"unit\"") && !text.contains("\"category"), text.toStdString());

		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(text.toUtf8(), project, error), (error.code + " " + error.arguments.join(' ')).toStdString());
		const Definition* lamp = project.definition(kLamp);
		TEST_ASSERT(lamp != nullptr);
		if (!lamp)
			return;
		TEST_ASSERT(lamp->category.isEmpty() && lamp->categoryName.empty() && lamp->description.empty());
		const ParameterDecl* rated = lamp->parameter("ratedVoltage");
		TEST_ASSERT(rated && rated->label.empty() && rated->unit.isEmpty() && !rated->minimum && !rated->maximum && rated->choices.empty());
		TEST_ASSERT(std::get<double>(rated->defaultValue) == 24.0);
		const QByteArray written = writeProject(project);
		TEST_ASSERT(!written.contains("\"min\"") && written.contains("\"unit\": \"\""));
	}

	// Every part of the standard library has its category, a description and labels in English and German;
	// the rated voltages suggest 12/24/48/110/230/400 V.
	TEST_FUNCTION(libraryHasMetadata)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		TEST_COMPARE(library.definitions().size(), std::size_t(119));	// 51 parts (Motor 1~: T-189; signal source: T-219), 18 contact variants (T-162, T-164, T-165, T-171, T-175, T-178, T-179) and 23 + 27 setting-range variants (I-040, I-049)
		auto bothLanguages = [](const LocalizedText& text) { return !localized(text, "en").isEmpty() && text.count("de") && !text.at("de").isEmpty(); };
		const std::map<QString, std::vector<const char*>> categories = {
			{ "sources", { "grid3", "grid1", "supply", "earth", "psu", "signal_source" } },	// psu: T-179, signal_source: T-219
			{ "transformers", { "tr1", "tr3" } },
			{ "manualControls", { "pb_no", "pb_nc", "sw_no", "sw_nc", "sw3", "pb_no_2", "pb_no_3", "pb_no_4", "pb_nc_2", "pb_nc_3", "pb_nc_4",
								   "sw_no_2", "sw_no_3", "sw_no_4", "sw_nc_2", "sw_nc_3", "sw_nc_4", "ps_no", "ps_nc", "ps_no_2", "ps_no_3",
								   "ps_no_4", "ps_nc_2", "ps_nc_3", "ps_nc_4", "selector" } },
			{ "contactorsTimers", { "coil", "no", "nc", "main3", "ton", "tof" } },
			{ "loads", { "lamp", "motor", "motor1", "motor3", "motor3yd", "horn" } },	// motor1: T-189
			{ "terminals", { "terminal", "socket" } },
			{ "protection", { "mcb1", "mcb1n", "mcb3", "mps3", "fuse1", "fuse3", "rcd2", "rcd4", "olr3", "mps3_0.11_0.16", "mps3_0.14_0.2",
							  "mps3_0.18_0.25", "mps3_0.22_0.32", "mps3_0.28_0.4", "mps3_0.35_0.5", "mps3_0.45_0.63", "mps3_0.55_0.8", "mps3_0.7_1",
							  "mps3_0.9_1.25", "mps3_1.1_1.6", "mps3_1.4_2", "mps3_2.2_3.2", "mps3_2.8_4", "mps3_3.5_5", "mps3_4.5_6.3", "mps3_5.5_8",
							  "mps3_7_10", "mps3_9_12.5", "mps3_11_16", "mps3_14_20", "mps3_17_22", "mps3_20_25",
							  "olr3_0.11_0.16", "olr3_0.14_0.2", "olr3_0.18_0.25", "olr3_0.22_0.32", "olr3_0.28_0.4", "olr3_0.35_0.5", "olr3_0.45_0.63", "olr3_0.55_0.8",
							  "olr3_0.7_1", "olr3_0.9_1.25", "olr3_1.4_2", "olr3_1.8_2.5", "olr3_2.2_3.2", "olr3_2.8_4", "olr3_3.5_5", "olr3_4.5_6.3",
							  "olr3_5.5_8", "olr3_7_10", "olr3_9_12.5", "olr3_11_16", "olr3_14_20", "olr3_17_22", "olr3_20_25", "olr3_23_28",
							  "olr3_27_32", "olr3_30_36", "olr3_34_40" } },	// I-040, I-049: setting-range variants
			{ "passive", { "resistor", "inductor", "capacitor", "potentiometer", "rheostat" } },
			{ "measuring", { "voltmeter", "ammeter", "wattmeter", "multimeter" } },	// T-178
			{ "blocks", { "port_in", "port_out", "port_bidir" } },
		};
		std::string problems;
		std::size_t parts = 0;
		for (const auto& [category, types] : categories)
		{
			LocalizedText name;
			for (const char* type : types)
			{
				++parts;
				const Definition* part = library.definition(stableId(type));
				if (!part)
				{
					problems += std::string("\n  missing ") + type;
					continue;
				}
				if (part->category != category)
					problems += std::string("\n  category of ") + type;
				if (!bothLanguages(part->categoryName) || (!name.empty() && part->categoryName != name))
					problems += std::string("\n  category name of ") + type;
				name = part->categoryName;
				if (!bothLanguages(part->description))
					problems += std::string("\n  description of ") + type;
				for (const ParameterDecl& parameter : part->parameters)
				{
					if (!bothLanguages(parameter.label))
						problems += std::string("\n  label of ") + type + "." + parameter.key.toStdString();
					if (parameter.minimum && std::holds_alternative<double>(parameter.defaultValue) && std::get<double>(parameter.defaultValue) < *parameter.minimum)
						problems += std::string("\n  default below min of ") + type + "." + parameter.key.toStdString();
					for (const ParameterChoice& choice : parameter.choices)
						if (std::holds_alternative<QString>(choice.value) && !bothLanguages(choice.label))
							problems += std::string("\n  choice label of ") + type + "." + parameter.key.toStdString();
				}
				for (const ActionDecl& action : part->actions)
					if (!bothLanguages(action.label))
						problems += std::string("\n  label of ") + type + "." + action.key.toStdString();
			}
		}
		TEST_COMPARE(parts, std::size_t(119));
		// The category names of T-161 (D-058).
		TEST_COMPARE(localized(library.definition(stableId("pb_no"))->categoryName, "en"), QString("Switches and pushbuttons"));
		TEST_COMPARE(localized(library.definition(stableId("coil"))->categoryName, "de"), QString("Schütze und Relais"));
		TEST_ASSERT_M(problems.empty(), "library metadata:" + problems);

		const std::vector<ParameterValue> volts = { 12.0, 24.0, 48.0, 110.0, 230.0, 400.0 };
		for (const char* type : { "coil", "ton", "tof", "lamp", "motor" })
		{
			const Definition* part = library.definition(stableId(type));
			const ParameterDecl* rated = part ? part->parameter(Keys::kRatedVoltage) : nullptr;
			std::vector<ParameterValue> suggested;
			for (const ParameterChoice& choice : rated ? rated->choices : std::vector<ParameterChoice>())
				suggested.push_back(choice.value);
			TEST_ASSERT_M(rated && rated->unit == "V" && suggested == volts, std::string("rated voltage of ") + type);
		}
		const Definition* ton = library.definition(stableId("ton"));
		const ParameterDecl* preset = ton ? ton->parameter(Keys::kPreset) : nullptr;
		TEST_ASSERT(preset && preset->unit == "s" && preset->minimum == 0.1);
		const ParameterDecl* timing = ton ? ton->parameter(Keys::kTiming) : nullptr;
		TEST_ASSERT(timing && timing->choices.size() == 3 && localized(timing->choices[1].label, "de") == QString::fromUtf8("Anzugsverz\xc3\xb6gert"));
	}

	TEST_FUNCTION(updateDefinitionsReplacesById)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		const Project library = loadOrEmpty(kLibraryPath);
		context.project = latch(library);
		context.block = context.project.root;

		// An outdated copy of the lamp and a project-own part that the library does not have.
		Definition* lamp = context.project.definition(stableId("lamp"));
		TEST_ASSERT(lamp != nullptr);
		if (!lamp)
			return;
		lamp->parameters.front().label.clear();
		lamp->description = { { "en", "old" } };
		Definition own(Definition::Kind::Part);
		own.name = { { "en", "Own part" } };
		own.behaviour = Keys::kLoad;
		context.project.addDefinition(own);

		const CommandResult result = registry.run(QStringLiteral("file.updateDefinitions"), context, { { "library", kLibraryPath } });
		TEST_ASSERT(result.ok);
		TEST_ASSERT(result.data.toStringList() == QStringList{ stableId("lamp").toString(QUuid::WithoutBraces) });
		TEST_ASSERT(*context.project.definition(stableId("lamp")) == *library.definition(stableId("lamp")));
		TEST_ASSERT(context.project.definition(own.id()) && *context.project.definition(own.id()) == own);
		TEST_ASSERT(context.project.definition(stableId("sw3")) == nullptr);	// not used: not added

		// A second run has nothing to replace; a missing library is refused with the file error.
		TEST_ASSERT(registry.run(QStringLiteral("file.updateDefinitions"), context, { { "library", kLibraryPath } }).data.toStringList().isEmpty());
		const CommandResult missing = registry.run(QStringLiteral("file.updateDefinitions"), context, { { "library", ":/library/missing.csim" } });
		TEST_ASSERT(!missing.ok && !missing.diagnostics.empty() && missing.diagnostics.front().code == "file.readFailed");
	}

	// The examples embed copies of library parts. Since their re-sync in T-224 every copy is the library's, at its
	// revision (an embedded copy with an origin differs only by it, and the origin names that revision), so no example
	// offers "a newer version in the library" when it is opened, and file.updateDefinitions has nothing to replace.
	// Until T-236 re-syncs the examples, a copy may be older than the library's part when each newer revision is a
	// T-230 symbol revision (NC blade crossing the fixed contact, no contactor arc on the main contacts) or the T-234
	// revision of the AND, OR, NAND and NOR (2 to 8 inputs instead of the variants with 3 and 4 inputs).
	TEST_FUNCTION(examplePartsEqualLibrary)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const QString logicPath = QStringLiteral(":/library/logic-basics.csim");
		const Project electrical = loadOrEmpty(kLibraryPath);
		const Project logic = loadOrEmpty(logicPath);
		CommandRegistry registry;
		addStandardCommands(registry);
		const QStringList examples = QDir(QStringLiteral(":/examples")).entryList({ QStringLiteral("*.csim") }, QDir::Files, QDir::Name);
		TEST_COMPARE(examples.size(), qsizetype(12));
		for (const QString& name : examples)
		{
			const QString path = QStringLiteral(":/examples/") + name;
			const Project example = loadOrEmpty(path);
			std::size_t parts = 0;
			bool withOrigin = false;
			bool pending = false;	// a copy is waiting for the T-236 re-sync
			for (const auto& [id, definition] : example.definitions())
			{
				if (definition.kind() != Definition::Kind::Part)
					continue;
				++parts;
				const Definition* original = electrical.definition(id) ? electrical.definition(id) : logic.definition(id);
				TEST_ASSERT_M(original != nullptr, path.toStdString() + ": part " + id.toString().toStdString());
				if (!original)
					continue;
				Definition own = definition;
				if (own.revision < original->revision)
				{
					bool symbolOnly = true;
					for (const ChangeNote& note : original->changeNotes)
						if (note.revision > own.revision)
							symbolOnly = symbolOnly && note.text.count("en") &&
										 (note.text.at("en").startsWith(QStringLiteral("The break contact is drawn with the moving and the fixed contact crossing")) ||
										  note.text.at("en").startsWith(QStringLiteral("No contactor mark (semicircle)")) ||
										  note.text.at("en").startsWith(QStringLiteral("Takes 2 to 8 inputs")));
					TEST_ASSERT_M(symbolOnly, path.toStdString() + ": part " + id.toString().toStdString() + " older than the library's");
					pending = true;
					continue;
				}
				withOrigin = withOrigin || !own.origin.empty();
				TEST_ASSERT_M(own.origin.empty() || own.origin.revision == original->revision,
							  path.toStdString() + ": origin revision of " + id.toString().toStdString());
				own.origin = DefinitionOrigin();
				TEST_ASSERT_M(own == *original, path.toStdString() + ": part " + id.toString().toStdString() + " differs from the library's");
			}
			TEST_ASSERT(parts > 0);
			if (withOrigin || pending)
				continue;	// file.updateDefinitions would replace these copies only for their origin
			for (const QString& library : { kLibraryPath, logicPath })
			{
				CommandContext context;
				TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", path } }).ok);
				const CommandResult update = registry.run(QStringLiteral("file.updateDefinitions"), context, { { "library", library } });
				TEST_ASSERT_M(update.ok && update.data.toStringList().isEmpty(),
							  path.toStdString() + " not synced: " + update.data.toStringList().join(' ').toStdString());
			}
		}
	}
};

TEST_INSTANTIATE(TST_definitionMetadata);
