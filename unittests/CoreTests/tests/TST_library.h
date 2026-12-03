// @file TST_library.h
// @brief Tests of the standard library and the examples (resources): parts against the web app, load and save, terminals,
// IEC symbols.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_file.h"
#include "tests/TST_model.h"
#include <QFile>

namespace LibraryTestHelpers
{
	using namespace CircuitSimulator;

	const QString kLibraryPath = QStringLiteral(":/library/electrical-basics.csim");
	const QString kLatchPath = QStringLiteral(":/examples/latch.csim");
	// The web app's EXAMPLES.stardelta (starDelta() below) as a file: the parity reference. The shipped example
	// (kStarDeltaExamplePath) has had the motor protection switch Q0 in its feeder since T-195, so it no longer equals the
	// web app's circuit; this fixture is that example before T-195, at the library revisions of T-187.
	const QString kStarDeltaPath = QStringLiteral(CS_FIXTURES_DIR "/stardelta-webapp.csim");
	const QString kStarDeltaExamplePath = QStringLiteral(":/examples/stardelta.csim");
	const QString kNestedPath = QStringLiteral(":/examples/nested.csim");

	// The library's parts and the examples' root blocks have name-based ids: stableId("pb_no") is the part
	// of the web-app type `pb_no`.
	inline QUuid stableId(const char* name)
	{
		static const QUuid space("3ed3a733-e2bd-4102-930a-40a957c35297");
		return QUuid::createUuidV5(space, QString::fromLatin1(name));
	}

	inline QByteArray readAll(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	inline Project loadOrEmpty(const QString& path)
	{
		Project project;
		Diagnostic error;
		loadProject(path, project, error);
		return project;
	}

	// The library as the file at `path` embeds it: a part the file holds at an older revision replaced by the file's
	// copy, so latch(), starDelta() and nested() build their files. The examples are at the library's revisions since
	// their re-sync in T-224; the web app's star-delta fixture (kStarDeltaPath) keeps the revisions of T-187.
	inline Project asInExamples(Project library, const QString& path)
	{
		const Project example = loadOrEmpty(path);
		for (const auto& [id, embedded] : example.definitions())
		{
			const Definition* current = library.definition(id);
			if (current && current->revision > embedded.revision)
			{
				library.removeDefinition(id);
				library.addDefinition(embedded);
			}
		}
		return library;
	}

	// One part as in the web app's build(): web-app type, grid position, device tag ("" = no device), instance parameters.
	struct PartAt
	{
		const char* type;
		int x;
		int y;
		QString tag;
		std::map<QString, ParameterValue> parameters = {};
		int inputs = 0;	// Instance::inputs of a gate (T-234); 0: its own
	};

	// One straight wire from (x1, y1) to (x2, y2).
	struct WireAt
	{
		int x1;
		int y1;
		int x2;
		int y2;
	};

	// Like the web app's build(): a root block with one sheet holding the parts in list order (instance ids rise
	// with it, which fixes the contact numbering) and the wires. A tag creates its device on first use; parts
	// with the same tag share it. The used library parts are copied into the project.
	// The project as the loader gives it: the wires of every definition in segment form (T-129).
	inline Project segmented(Project project)
	{
		std::vector<QUuid> ids;
		for (const auto& entry : project.definitions())
			ids.push_back(entry.first);
		for (const QUuid& id : ids)
			normalizeWires(project, *project.definition(id));
		return project;
	}

	inline Project buildCircuit(const Project& library, const std::vector<PartAt>& parts, const std::vector<WireAt>& wires,
								const QUuid& rootId = QUuid::createUuid())
	{
		Project project;
		project.root = rootId;
		Definition root(Definition::Kind::Block, rootId);
		root.name = { { "en", "Main" } };
		const Id sheet = root.addSheet("Main");
		std::map<QString, Id> devices;
		for (const PartAt& part : parts)
		{
			if (const Definition* definition = library.definition(stableId(part.type)))
				project.addDefinition(*definition);
			Instance instance;
			instance.definition = stableId(part.type);
			instance.position = QPoint(part.x, part.y);
			instance.parameters = part.parameters;
			instance.inputs = part.inputs;
			const Id id = root.addInstance(sheet, instance);
			if (part.tag.isEmpty())
				continue;
			Id& device = devices[part.tag];
			if (device == 0)
				device = root.addDevice(part.tag);
			root.setDevice(id, device);
		}
		for (const WireAt& wire : wires)
			root.addWire(sheet, { {}, { QPoint(wire.x1, wire.y1), QPoint(wire.x2, wire.y2) } });
		project.addDefinition(root);
		return project;
	}

	// The web app's EXAMPLES.latch.
	// `asLoaded`: the wires in segment form like the example file (T-129); false: as drawn (polylines, ends inside wires).
	inline Project latch(const Project& library, bool asLoaded = true)
	{
		Project project = buildCircuit(library,
			{ { "supply", 2, 10, "G1" }, { "pb_nc", 8, 7, "S1" }, { "pb_no", 8, 12, "S2" }, { "coil", 8, 17, "K1" }, { "no", 12, 12, "K1" },
			  { "no", 18, 8, "K1" }, { "motor", 18, 15, "M1" }, { "no", 24, 8, "K1" }, { "ton", 24, 15, "T1" }, { "no", 30, 8, "T1" },
			  { "lamp", 30, 15, "H1" } },
			{ { 2, 8, 2, 4 }, { 2, 4, 30, 4 }, { 2, 12, 2, 20 }, { 2, 20, 30, 20 }, { 8, 4, 8, 5 }, { 8, 9, 8, 10 }, { 8, 10, 12, 10 },
			  { 8, 14, 8, 15 }, { 8, 14, 12, 14 }, { 8, 19, 8, 20 }, { 18, 4, 18, 6 }, { 18, 10, 18, 13 }, { 18, 17, 18, 20 },
			  { 24, 4, 24, 6 }, { 24, 10, 24, 13 }, { 24, 17, 24, 20 }, { 30, 4, 30, 6 }, { 30, 10, 30, 13 }, { 30, 17, 30, 20 } },
			stableId("example:latch"));
		// T-224: the contact mirrors of K1 and T1 sit below the M rail, clear of the wires.
		Definition& root = *project.definition(project.root);
		std::vector<std::pair<Id, QPointF>> mirrorOffsets;
		for (const Sheet& sheet : root.sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.definition == stableId("coil") || instance.definition == stableId("ton"))
					mirrorOffsets.emplace_back(instance.id(), instance.definition == stableId("coil") ? QPointF(3, 0.75) : QPointF(3, 2.75));
		for (const auto& [id, offset] : mirrorOffsets)
			root.instance(id)->texts[QStringLiteral("xref")].offset = offset;
		if (asLoaded)
			project = segmented(std::move(project));	// in segment form, as the loader gives it (T-129)
		project.definition(project.root)->name = { { "en", "24 V DC self-holding circuit" }, { "de", "Selbsthaltung 24 V DC" } };
		return project;
	}

	// The web app's EXAMPLES.stardelta.
	// `asLoaded`: the wires in segment form like the example file (T-129); false: as drawn (polylines, ends inside wires).
	inline Project starDelta(const Project& library, bool asLoaded = true)
	{
		Project project = buildCircuit(library,
			{ { "grid3", 2, 10, "X1" }, { "main3", 10, 20, "K1" }, { "main3", 20, 20, "K3" }, { "motor3yd", 10, 34, "M1" },
			  { "main3", 10, 48, "K2" }, { "pb_nc", 34, 23, "S0" }, { "pb_no", 34, 28, "S1" }, { "no", 38, 28, "K1" },
			  { "coil", 34, 46, "K1" }, { "ton", 42, 46, "T1", { { Keys::kPreset, 3.0 } } }, { "nc", 50, 35, "T1" },
			  { "nc", 50, 40, "K3" }, { "coil", 50, 46, "K2" }, { "no", 58, 35, "T1" }, { "nc", 58, 40, "K2" },
			  { "coil", 58, 46, "K3" }, { "supply", 28, 35, "G1" } },
			{ // mains rails L1 L2 L3 N PE
			  { 4, 6, 18, 6 }, { 4, 8, 20, 8 }, { 4, 10, 22, 10 }, { 4, 12, 24, 12 }, { 4, 14, 26, 14 },
			  // K1 (mains contactor) -> U1 V1 W1
			  { 8, 6, 8, 18 }, { 10, 8, 10, 18 }, { 12, 10, 12, 18 }, { 8, 22, 8, 32 }, { 10, 22, 10, 32 }, { 12, 22, 12, 32 },
			  // K3 (delta) L1 L2 L3 -> W2 U2 V2
			  { 18, 6, 18, 18 }, { 20, 8, 20, 18 }, { 22, 10, 22, 18 },
			  { 18, 22, 18, 40 }, { 18, 40, 12, 40 }, { 12, 40, 12, 36 }, { 20, 22, 20, 42 }, { 20, 42, 8, 42 }, { 8, 42, 8, 36 },
			  { 22, 22, 22, 44 }, { 22, 44, 10, 44 }, { 10, 44, 10, 36 },
			  // K2 (star) shorts U2 V2 W2
			  { 8, 46, 8, 42 }, { 10, 46, 10, 44 }, { 12, 46, 12, 40 }, { 8, 50, 12, 50 },
			  // PE to motor
			  { 26, 14, 26, 34 }, { 26, 34, 13, 34 },
			  // control circuit 24 V DC from G1
			  { 28, 33, 28, 20 }, { 28, 20, 34, 20 }, { 28, 37, 28, 50 }, { 28, 50, 34, 50 }, { 34, 20, 34, 21 }, { 34, 25, 34, 26 },
			  { 34, 26, 38, 26 }, { 34, 30, 38, 30 }, { 34, 30, 34, 32 }, { 34, 32, 58, 32 },
			  { 34, 32, 34, 44 }, { 34, 48, 34, 50 }, { 42, 32, 42, 44 }, { 42, 48, 42, 50 },
			  { 50, 32, 50, 33 }, { 50, 37, 50, 38 }, { 50, 42, 50, 44 }, { 50, 48, 50, 50 },
			  { 58, 32, 58, 33 }, { 58, 37, 58, 38 }, { 58, 42, 58, 44 }, { 58, 48, 58, 50 },
			  { 34, 50, 58, 50 } },
			stableId("example:stardelta"));
		if (asLoaded)
			project = segmented(std::move(project));	// in segment form, as the loader gives it (T-129)
		project.definition(project.root)->name = { { "en", "Star-delta starter (3~ motor)" }, { "de", "Stern-Dreieck-Anlauf (Motor 3~)" } };
		return project;
	}

	// One part, port or block placed on a sheet of `host` at (x, y), bound to the device `tag` ("" = none; a tag creates
	// its device on first use); returns the instance id.
	inline Id placeAt(Definition& host, Id sheet, const QUuid& definition, int x, int y, const QString& tag = {},
					  std::map<QString, ParameterValue> parameters = {})
	{
		Instance instance;
		instance.definition = definition;
		instance.position = QPoint(x, y);
		instance.parameters = std::move(parameters);
		const Id id = host.addInstance(sheet, instance);
		if (tag.isEmpty())
			return id;
		Id device = 0;
		for (const Device& existing : host.devices())
			if (existing.tag == tag)
				device = existing.id();
		host.setDevice(id, device != 0 ? device : host.addDevice(tag));
		return id;
	}

	// A wire through `points` on a sheet of `host`.
	inline void wireAt(Definition& host, Id sheet, std::vector<QPoint> points)
	{
		Wire wire;
		wire.points = std::move(points);
		host.addWire(sheet, wire);
	}

	// The block parameter `delay` in seconds.
	inline ParameterDecl delayParameter(double defaultValue)
	{
		ParameterDecl delay;
		delay.key = QStringLiteral("delay");
		delay.defaultValue = defaultValue;
		delay.label = { { "en", "Delay" }, { "de", "Verzögerung" } };
		delay.unit = QStringLiteral("s");
		delay.minimum = 0.0;
		return delay;
	}

	// The example "nested" (T-088, M3 done-when): the root with the supply G1 and the switches S1 and S2, each switching
	// the `start` port of an instance of the block "Delayed light" (A1 delay 2 s, A2 delay 5 s). "Delayed light" passes
	// its `delay` to its nested block "Timer stage" (A3, delay =delay) and lights its lamp H1 from the stage's `out`.
	// "Timer stage" holds the on-delay timer T1 (preset =delay) and its contact T1 switching `start` to `out`.
	inline Project nested(const Project& library, bool asLoaded = true)
	{
		Project project;
		for (const char* part : { "supply", "sw_no", "lamp", "ton", "no", "port_in", "port_out", "port_bidir" })
			if (const Definition* definition = library.definition(stableId(part)))
				project.addDefinition(*definition);
		const auto port = [](const char* name) { return std::map<QString, ParameterValue>{ { Keys::kName, QString::fromLatin1(name) } }; };
		const auto placement = [](PinSide side, int offset)
		{
			PinPlacement pin;
			pin.side = side;
			pin.offset = offset;
			return pin;
		};

		// Timer stage: start (top), out and M (bottom).
		Definition stage(Definition::Kind::Block, stableId("example:nested:timerStage"));
		stage.name = { { "en", "Timer stage" }, { "de", "Zeitstufe" } };
		stage.description = { { "en", "On-delay timer T1 with the block's delay as its preset (=delay). When the time has run, its contact "
									  "T1 switches 'start' through to 'out'." },
							   { "de", "Anzugsverzögertes Zeitrelais T1 mit der Verzögerung des Blocks als Sollzeit (=delay). Nach Ablauf "
									   "schaltet sein Kontakt T1 'start' auf 'out' durch." } };
		stage.parameters = { delayParameter(3.0) };
		Id sheet = stage.addSheet(QStringLiteral("Timer stage"));
		const Id stageStart = placeAt(stage, sheet, stableId("port_in"), 2, 4, {}, port("start"));
		placeAt(stage, sheet, stableId("ton"), 10, 10, QStringLiteral("T1"), { { Keys::kPreset, Formula{ QStringLiteral("delay") } } });
		placeAt(stage, sheet, stableId("no"), 18, 10, QStringLiteral("T1"));
		const Id stageOut = placeAt(stage, sheet, stableId("port_out"), 24, 16, {}, port("out"));
		const Id stageM = placeAt(stage, sheet, stableId("port_bidir"), 24, 20, {}, port("M"));
		wireAt(stage, sheet, { QPoint(4, 4), QPoint(18, 4) });
		wireAt(stage, sheet, { QPoint(10, 4), QPoint(10, 8) });
		wireAt(stage, sheet, { QPoint(18, 4), QPoint(18, 8) });
		wireAt(stage, sheet, { QPoint(18, 12), QPoint(18, 16), QPoint(22, 16) });
		wireAt(stage, sheet, { QPoint(10, 12), QPoint(10, 20), QPoint(22, 20) });
		stage.appearance.size = QSize(10, 6);
		stage.appearance.pins = { { stageStart, placement(PinSide::Top, 2) }, { stageOut, placement(PinSide::Bottom, 2) },
								  { stageM, placement(PinSide::Bottom, 8) } };
		project.addDefinition(stage);

		// Delayed light: start (top), M (bottom); A3 at (8, 8) has start at (10, 7), out at (10, 15), M at (16, 15).
		Definition light(Definition::Kind::Block, stableId("example:nested:delayedLight"));
		light.name = { { "en", "Delayed light" }, { "de", "Verzögertes Licht" } };
		light.description = { { "en", "Lights the lamp H1 the set delay after 'start' is switched on. Passes its delay down to the nested "
									  "block Timer stage (A3)." },
							   { "de", "Schaltet die Meldeleuchte H1 die eingestellte Verzögerung nach dem Einschalten von 'start' ein. "
									   "Gibt seine Verzögerung an den verschachtelten Block Zeitstufe (A3) weiter." } };
		light.parameters = { delayParameter(3.0) };
		sheet = light.addSheet(QStringLiteral("Delayed light"));
		const Id lightStart = placeAt(light, sheet, stableId("port_in"), 2, 4, {}, port("start"));
		placeAt(light, sheet, stage.id(), 8, 8, QStringLiteral("A3"), { { QStringLiteral("delay"), Formula{ QStringLiteral("delay") } } });
		placeAt(light, sheet, stableId("lamp"), 10, 19, QStringLiteral("H1"));
		const Id lightM = placeAt(light, sheet, stableId("port_bidir"), 22, 24, {}, port("M"));
		wireAt(light, sheet, { QPoint(4, 4), QPoint(10, 4), QPoint(10, 7) });
		wireAt(light, sheet, { QPoint(10, 15), QPoint(10, 17) });
		wireAt(light, sheet, { QPoint(10, 21), QPoint(10, 24), QPoint(20, 24) });
		wireAt(light, sheet, { QPoint(16, 15), QPoint(16, 24) });
		light.appearance.size = QSize(12, 6);
		light.appearance.pins = { { lightStart, placement(PinSide::Top, 6) }, { lightM, placement(PinSide::Bottom, 6) } };
		project.addDefinition(light);

		// The root: rails at y 4 and 26; A1 at (6, 13) and A2 at (26, 13) have start at y 12 and M at y 20.
		Definition root(Definition::Kind::Block, stableId("example:nested"));
		root.name = { { "en", "Two delayed lights (nested blocks)" }, { "de", "Zwei verzögerte Lichter (verschachtelte Blöcke)" } };
		root.description = { { "en", "S1 and S2 each switch on an instance of the block Delayed light: A1 lights its lamp 2 s after S1, A2 "
									 "5 s after S2. Each instance passes its delay to the nested Timer stage, whose timer takes it as "
									 "its preset (=delay)." },
							 { "de", "S1 und S2 schalten je eine Instanz des Blocks Verzögertes Licht ein: A1 schaltet seine Leuchte 2 s "
									 "nach S1 ein, A2 5 s nach S2. Jede Instanz gibt ihre Verzögerung an die verschachtelte Zeitstufe "
									 "weiter, deren Zeitrelais sie als Sollzeit übernimmt (=delay)." } };
		sheet = root.addSheet(QStringLiteral("Main"));
		placeAt(root, sheet, stableId("supply"), 2, 10, QStringLiteral("G1"));
		placeAt(root, sheet, stableId("sw_no"), 12, 8, QStringLiteral("S1"));
		placeAt(root, sheet, light.id(), 6, 13, QStringLiteral("A1"), { { QStringLiteral("delay"), 2.0 } });
		placeAt(root, sheet, stableId("sw_no"), 32, 8, QStringLiteral("S2"));
		placeAt(root, sheet, light.id(), 26, 13, QStringLiteral("A2"), { { QStringLiteral("delay"), 5.0 } });
		wireAt(root, sheet, { QPoint(2, 8), QPoint(2, 4), QPoint(32, 4) });
		wireAt(root, sheet, { QPoint(2, 12), QPoint(2, 26), QPoint(32, 26) });
		for (const int x : { 12, 32 })
		{
			wireAt(root, sheet, { QPoint(x, 4), QPoint(x, 6) });
			wireAt(root, sheet, { QPoint(x, 10), QPoint(x, 12) });
			wireAt(root, sheet, { QPoint(x, 20), QPoint(x, 26) });
		}
		project.root = root.id();
		project.addDefinition(root);
		return asLoaded ? segmented(std::move(project)) : project;	// in segment form, as the loader gives it (T-129)
	}

	// Every instance of every block names a definition that is in the project (no placeholder).
	inline bool allDefinitionsPresent(const Project& project)
	{
		for (const auto& entry : project.definitions())
			for (const Sheet& sheet : entry.second.sheets())
				for (const Instance& instance : sheet.instances())
					if (!project.definition(instance.definition))
						return false;
		return true;
	}

	inline std::string describe(const Diagnostic& error)
	{
		return (error.code + " " + error.arguments.join(' ')).toStdString();
	}
}

class TST_library : public UnitTest::Test
{
	TEST_CLASS(TST_library)
public:
	TST_library()
		: Test("TST_library")
	{
		ADD_TEST(TST_library::libraryLoads);
		ADD_TEST(TST_library::partsMatchWebApp);
		ADD_TEST(TST_library::tagLetters);
		ADD_TEST(TST_library::libraryLoadSaveIsByteIdentical);
		ADD_TEST(TST_library::examplesLoad);
		ADD_TEST(TST_library::latchTerminalsMatchWebApp);
		ADD_TEST(TST_library::partsHaveIecSymbols);
		ADD_TEST(TST_library::contactBladesSwingAwayFromTheSeat);
		ADD_TEST(TST_library::parameterTextsInEngineeringUnits);
	}

private:
	// A pin as the web app's SHAPES writes it: name, position in px (20 px per grid unit), designation.
	struct WebPin
	{
		QString name;
		int x;
		int y;
		QString designation;
	};

	static bool pinsAre(const CircuitSimulator::Definition* part, const std::vector<WebPin>& expected)
	{
		if (!part || part->pins().size() != expected.size())
			return false;
		for (std::size_t k = 0; k < expected.size(); ++k)
		{
			const CircuitSimulator::PinDecl& pin = part->pins()[k];
			const WebPin& web = expected[k];
			if (pin.name != web.name || pin.position != QPoint(web.x / 20, web.y / 20) || pin.designation != web.designation)
				return false;
		}
		return true;
	}

	static CircuitSimulator::ParameterValue defaultOf(const CircuitSimulator::Definition* part, const QString& key)
	{
		const CircuitSimulator::ParameterDecl* decl = part ? part->parameter(key) : nullptr;
		return decl ? decl->defaultValue : CircuitSimulator::ParameterValue(QStringLiteral("<missing>"));
	}

	// The signals the rules of `shapes` (and their groups) read, conditions included.
	static void collectSignals(const std::vector<CircuitSimulator::SymbolShape>& shapes, QStringList& names)
	{
		for (const CircuitSimulator::SymbolShape& shape : shapes)
		{
			for (const CircuitSimulator::SymbolRule& rule : shape.rules)
			{
				if (!rule.signal.isEmpty())
					names << rule.signal;
				for (const CircuitSimulator::SymbolState& entry : rule.states)
					names << entry.when.signal;
			}
			collectSignals(shape.shapes, names);
		}
	}

	static const CircuitSimulator::ActionDecl* actionOf(const CircuitSimulator::Definition* part, const QString& key)
	{
		if (part)
			for (const CircuitSimulator::ActionDecl& action : part->actions)
				if (action.key == key)
					return &action;
		return nullptr;
	}

	TEST_FUNCTION(libraryLoads)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		Project library;
		Diagnostic error;
		TEST_ASSERT_M(loadProject(kLibraryPath, library, error), describe(error));
		TEST_COMPARE(library.definitions().size(), std::size_t(119));	// 51 parts (Motor 1~: T-189; signal source: T-219), 18 contact variants (T-162, T-164, T-165, T-171, T-175, T-178, T-179) and 23 + 27 setting-range variants (I-040, I-049)
		const QStringList behaviours = { Keys::kSource, Keys::kEarth, Keys::kTransformer, Keys::kContact, Keys::kCoil, Keys::kLoad, Keys::kMotor3, Keys::kPort,
									 Keys::kSelector, Keys::kTerminal, Keys::kProtection, Keys::kPassive, Keys::kInstrument, Keys::kPowerSupply };
		for (const auto& entry : library.definitions())
		{
			const Definition& part = entry.second;
			TEST_ASSERT(part.kind() == Definition::Kind::Part);
			TEST_ASSERT(behaviours.contains(part.behaviour));
			TEST_ASSERT(part.name.count("en") && part.name.count("de"));
		}
	}

	TEST_FUNCTION(partsMatchWebApp)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;
		using Kind = ActionSource::Kind;
		using Mode = ActionSource::Mode;

		const Project library = loadOrEmpty(kLibraryPath);
		auto part = [&library](const char* type) { return library.definition(stableId(type)); };

		// Pins: SHAPES of the web app.
		TEST_ASSERT(pinsAre(part("grid3"), { { "L1", 40, -80, "L1" }, { "L2", 40, -40, "L2" }, { "L3", 40, 0, "L3" },
											 { "N", 40, 40, "N" }, { "PE", 40, 80, "PE" } }));
		TEST_ASSERT(pinsAre(part("tr3"), { { "1U", -40, -60, "1U" }, { "1V", 0, -60, "1V" }, { "1W", 40, -60, "1W" }, { "2U", -60, 60, "2U" },
										   { "2V", -20, 60, "2V" }, { "2W", 20, 60, "2W" }, { "2N", 60, 60, "2N" } }));
		TEST_ASSERT(pinsAre(part("main3"), { { "1", -40, -40, "1" }, { "2", -40, 40, "2" }, { "3", 0, -40, "3" },
											 { "4", 0, 40, "4" }, { "5", 40, -40, "5" }, { "6", 40, 40, "6" } }));
		TEST_ASSERT(pinsAre(part("motor3yd"), { { "U1", -40, -40, "U1" }, { "V1", 0, -40, "V1" }, { "W1", 40, -40, "W1" }, { "U2", -40, 40, "U2" },
												{ "V2", 0, 40, "V2" }, { "W2", 40, 40, "W2" }, { "PE", 60, 0, "PE" } }));
		TEST_ASSERT(pinsAre(part("coil"), { { "A1", 0, -40, "A1" }, { "A2", 0, 40, "A2" } }));
		// Contacts have no default designation: they are numbered from the device (02 section 6).
		TEST_ASSERT(pinsAre(part("pb_no"), { { "1", 0, -40, "" }, { "2", 0, 40, "" } }));
		TEST_ASSERT(pinsAre(part("nc"), { { "1", 0, -40, "" }, { "2", 0, 40, "" } }));

		// Defaults: DEFS of the web app, the coil thresholds and delays of T-012.
		TEST_ASSERT(defaultOf(part("supply"), Keys::kVoltage) == ParameterValue(24.0));
		TEST_ASSERT(defaultOf(part("tr1"), Keys::kPrimaryVoltage) == ParameterValue(230.0));
		TEST_ASSERT(defaultOf(part("tr1"), Keys::kSecondaryVoltage) == ParameterValue(24.0));
		TEST_ASSERT(defaultOf(part("tr3"), Keys::kSecondaryVoltage) == ParameterValue(400.0));
		TEST_ASSERT(defaultOf(part("lamp"), Keys::kRatedVoltage) == ParameterValue(24.0));
		TEST_ASSERT(defaultOf(part("tof"), Keys::kPreset) == ParameterValue(3.0));
		TEST_ASSERT(defaultOf(part("ton"), Keys::kTiming) == ParameterValue(Keys::kOnDelay));
		TEST_ASSERT(defaultOf(part("tof"), Keys::kTiming) == ParameterValue(Keys::kOffDelay));
		TEST_ASSERT(defaultOf(part("pb_nc"), Keys::kNormallyOpen) == ParameterValue(false));
		const Definition* coil = part("coil");
		TEST_ASSERT(defaultOf(coil, Keys::kRatedVoltage) == ParameterValue(24.0));
		TEST_ASSERT(defaultOf(coil, Keys::kTiming) == ParameterValue(Keys::kNoTiming));
		TEST_ASSERT(defaultOf(coil, Keys::kPullInThreshold) == ParameterValue(0.7));
		TEST_ASSERT(defaultOf(coil, Keys::kDropOutThreshold) == ParameterValue(0.5));
		TEST_ASSERT(defaultOf(coil, Keys::kPullInDelay) == ParameterValue(0.015));
		TEST_ASSERT(defaultOf(coil, Keys::kDropOutDelay) == ParameterValue(0.010));
		TEST_ASSERT(coil && coil->parameter(Keys::kRatedVoltage)->exposure == Exposure::Editable);

		// Actions and drives (02 sections 4 and 5).
		const ActionDecl* follows = actionOf(part("no"), Keys::kSwitch);
		TEST_ASSERT(follows && follows->required && follows->defaultBinding.size() == 1 && follows->defaultBinding[0].kind == Kind::Device);
		const ActionDecl* noKey = actionOf(part("main3"), Keys::kSwitchManual);
		TEST_ASSERT(noKey && noKey->defaultBinding.empty() && noKey->exposure == Exposure::Editable);
		const ActionDecl* press = actionOf(part("pb_no"), Keys::kSwitchManual);
		TEST_ASSERT(press && press->defaultBinding.size() == 1 && press->defaultBinding[0].kind == Kind::Mouse
					&& press->defaultBinding[0].mode == Mode::Hold);
		const ActionDecl* flip = actionOf(part("sw3"), Keys::kSwitchManual);
		TEST_ASSERT(flip && flip->defaultBinding.size() == 1 && flip->defaultBinding[0].mode == Mode::Toggle);
		TEST_ASSERT(actionOf(part("pb_no"), Keys::kSwitch) && !actionOf(part("pb_no"), Keys::kSwitch)->required);
		TEST_ASSERT(part("pb_no") && part("pb_no")->drives == Keys::kSwitchManual);
		TEST_ASSERT(part("sw_nc") && part("sw_nc")->drives == Keys::kSwitchManual);
		TEST_ASSERT(part("ton") && part("ton")->drives == Keys::kOutput);
		TEST_ASSERT(part("main3") && part("main3")->drives.isEmpty());
		TEST_ASSERT(part("lamp") && part("lamp")->drives.isEmpty());
	}

	TEST_FUNCTION(tagLetters)
	{
		TEST_START;
		using namespace LibraryTestHelpers;

		// SN EN IEC 81346-2 class letters; the web app's letter in the comment. "to verify (C7)": not checked against the standard yet.
		const std::vector<std::pair<const char*, const char*>> letters = {
			{ "grid3", "X" },		// X; to verify (C7): mains infeed as a connection point
			{ "grid1", "X" },		// X; to verify (C7)
			{ "supply", "G" },		// G; to verify (C7): a power supply unit may be T (converting)
			{ "earth", "" },		// none
			{ "tr1", "T" },			// TR
			{ "tr3", "T" },			// TR
			{ "pb_no", "S" },		// S
			{ "pb_nc", "S" },		// S
			{ "sw_no", "S" },		// S
			{ "sw_nc", "S" },		// S
			{ "sw3", "Q" },			// Q
			{ "coil", "Q" },		// K (D-034); Q per IEC 81346-2: contactor (D-045 Q1, T-102)
			{ "no", "" },			// K; no letter: starts unbound (02 section 5)
			{ "nc", "" },			// K; no letter
			{ "main3", "" },		// K; no letter
			{ "ton", "K" },			// T; to verify (C7): timing relay
			{ "tof", "K" },			// T; to verify (C7)
			{ "lamp", "P" },		// H
			{ "motor", "M" },		// M
			{ "motor3", "M" },		// M
			{ "motor3yd", "M" },	// M
			{ "mcb1", "F" },		// protection (T-165)
			{ "mcb1n", "F" },
			{ "mcb3", "F" },
			{ "mps3", "Q" },		// a motor protection switch switches power: Q
			{ "fuse1", "F" },		// T-171
			{ "fuse3", "F" },
			{ "rcd2", "F" },
			{ "rcd4", "F" },
			{ "olr3", "F" },
			{ "resistor", "R" },		// T-175
			{ "inductor", "R" },		// a current-limiting reactor is R in 81346-2
			{ "capacitor", "C" },
			{ "potentiometer", "R" },
			{ "rheostat", "R" },
			{ "voltmeter", "P" },	// T-178: measuring instruments are P in 81346-2
			{ "ammeter", "P" },
			{ "wattmeter", "P" },
			{ "multimeter", "P" },
			{ "psu", "T" },			// T-179: a power supply unit converts: T in 81346-2
			{ "signal_source", "" },	// T-219: a potential, not a device
			{ "port_in", "" },		// block ports have no device
			{ "port_out", "" },
			{ "port_bidir", "" },
		};
		const CircuitSimulator::Project library = loadOrEmpty(kLibraryPath);
		for (const auto& [type, letter] : letters)
		{
			const CircuitSimulator::Definition* part = library.definition(stableId(type));
			TEST_ASSERT_M(part && part->tagLetter == QLatin1String(letter), std::string("tag letter of ") + type);
		}
	}

	TEST_FUNCTION(libraryLoadSaveIsByteIdentical)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;
		using namespace LibraryTestHelpers;

		const QByteArray expected = withCurrentVersion(readAll(kLibraryPath));
		Project library;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, library, error), describe(error));
		const QByteArray written = writeProject(library);
		TEST_ASSERT_M(written == expected, firstDifference(written, expected));
	}

	// Each example loads with every definition present and is exactly what latch() and starDelta() build from the library
	// (at the revisions the examples embed); the examples have the compact title block since T-236.
	TEST_FUNCTION(examplesLoad)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const std::vector<std::pair<QString, Project>> examples = { { kLatchPath, latch(asInExamples(library, kLatchPath)) },
																	{ kStarDeltaPath, starDelta(asInExamples(library, kStarDeltaPath)) },
																	{ kNestedPath, nested(asInExamples(library, kNestedPath)) } };
		for (auto [path, built] : examples)
		{
			if (path.startsWith(QStringLiteral(":/examples/")))	// not the star-delta fixture
				built.properties.titleBlock = TitleBlockStyle::Compact;
			Project example;
			Diagnostic error;
			TEST_ASSERT_M(loadProject(path, example, error), describe(error));
			TEST_ASSERT(example.definition(example.root) != nullptr);
			TEST_ASSERT(allDefinitionsPresent(example));
			const QByteArray expected = withCurrentVersion(readAll(path));
			const QByteArray written = writeProject(built);
			TEST_ASSERT_M(written == expected, firstDifference(written, expected));
		}
	}

	// The web app's pinNames() for every part of EXAMPLES.latch, in part order. Deliberate exception (T-216, Review 3
	// item 6): the pushbuttons, devices operated only by hand, number their contacts in order (1-2) where the web app
	// shows 11-12 / 13-14; the coil's contacts keep the web app's numbers.
	TEST_FUNCTION(latchTerminalsMatchWebApp)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const std::vector<QStringList> webApp = {
			{ "L+", "M" },		// supply G1
			{ "1", "2" },		// pb_nc S1 (web app: 11-12)
			{ "1", "2" },		// pb_no S2 (web app: 13-14)
			{ "A1", "A2" },		// coil K1
			{ "13", "14" },		// no K1
			{ "23", "24" },		// no K1
			{ "A1", "A2" },		// motor M1: the web app's "1", "2"; the DC motor's armature is A1-A2 since its revision 3 (T-187 re-sync)
			{ "33", "34" },		// no K1
			{ "A1", "A2" },		// ton T1
			{ "17", "18" },		// no T1: driven by a timer
			{ "X1", "X2" },		// lamp H1
		};
		const Project circuit = loadOrEmpty(kLatchPath);
		const Definition* root = circuit.definition(circuit.root);
		TEST_ASSERT(root && root->sheets().size() == 1);
		if (!root || root->sheets().size() != 1)
			return;
		const std::vector<Instance>& instances = root->sheets().front().instances();
		TEST_COMPARE(instances.size(), webApp.size());
		for (std::size_t k = 0; k < instances.size() && k < webApp.size(); ++k)
		{
			QStringList shown;
			if (const Definition* part = circuit.definition(instances[k].definition))
				for (const PinDecl& pin : part->pins())
					shown << root->terminal(circuit, { instances[k].id(), pin.id() });
			TEST_ASSERT_M(shown == webApp[k], "part " + std::to_string(k + 1) + ": " + shown.join(' ').toStdString());
		}
	}

	// Every library part has an IEC symbol whose bounds hold all its pins and whose rules read only signals its behaviour sets.
	TEST_FUNCTION(partsHaveIecSymbols)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		TEST_COMPARE(library.definitions().size(), std::size_t(119));	// 51 parts (Motor 1~: T-189; signal source: T-219), 18 contact variants (T-162, T-164, T-165, T-171, T-175, T-178, T-179) and 23 + 27 setting-range variants (I-040, I-049)
		std::string problems;
		std::size_t rules = 0;
		for (const auto& [id, part] : library.definitions())
		{
			const std::string name = localized(part.name, "en").toStdString();
			const auto iec = part.symbols.find(QStringLiteral("IEC"));
			if (iec == part.symbols.end() || iec->second.shapes.empty())
			{
				problems += "\n  no IEC symbol: " + name;
				continue;
			}
			const Symbol& symbol = iec->second;
			for (const PinDecl& pin : part.pins())
				if (!symbol.bounds.contains(QPointF(pin.position)))
					problems += "\n  pin " + pin.name.toStdString() + " outside the bounds: " + name;
			QStringList used;
			collectSignals(symbol.shapes, used);
			rules += std::size_t(used.size());
			// A rule may also read an analog action's value by its key (the potentiometer's wiper, T-181).
			const auto action = [&part](const QString& signal) {
				return std::any_of(part.actions.begin(), part.actions.end(), [&signal](const ActionDecl& decl) { return decl.key == signal; });
			};
			if (const QStringList* known = behaviourSignals(part.behaviour))
				for (const QString& signal : used)
					if (!known->contains(signal) && !action(signal))
						problems += "\n  unknown signal " + signal.toStdString() + ": " + name;
		}
		TEST_ASSERT_M(problems.empty(), "library symbols:" + problems);
		TEST_ASSERT(rules > 0);
	}

	// T-093: the blade of every single contact turns around its pivot by the value of its rotation rule. An NO blade
	// rests left of the pivot and turns clockwise onto the axis when it closes. An NC blade rests on its seat (the "L":
	// the lead's end and a stub to the right) and opens by turning clockwise too, further to the right, so on the way it
	// never comes nearer the lead than at rest (it used to swing left, through the L). The actuator of a pushbutton or
	// switch keeps touching the blade. The instance's rotation and mirror map the whole symbol rigidly afterwards
	// (SymbolDrawer), so this holds in every rotation.
	TEST_FUNCTION(contactBladesSwingAwayFromTheSeat)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		int contacts = 0;
		for (const char* type : { "no", "nc", "pb_no", "pb_nc", "sw_no", "sw_nc" })
		{
			const Definition* part = library.definition(stableId(type));
			TEST_ASSERT_M(part && part->symbols.count(QStringLiteral("IEC")), type);
			if (!part || !part->symbols.count(QStringLiteral("IEC")))
				continue;
			const bool normallyOpen = defaultOf(part, Keys::kNormallyOpen) == ParameterValue(true);
			const Symbol& symbol = part->symbols.at(QStringLiteral("IEC"));
			const SymbolShape* blade = nullptr;
			const SymbolShape* actuator = nullptr;
			for (const SymbolShape& shape : symbol.shapes)
				if (shape.type == SymbolShape::Type::Group && shape.shapes.size() == 1 && shape.rules.size() == 1
					&& shape.rules[0].states.size() == 1)
					(shape.rules[0].target == SymbolRule::Target::Rotation ? blade : actuator) = &shape;
			TEST_ASSERT_M(blade, type);
			if (!blade)
				continue;
			++contacts;
			const double turn = std::get<double>(blade->rules[0].states[0].value);
			const QPointF pivot = blade->pivot;
			const QPointF rest = blade->shapes[0].points.back();
			auto turned = [&pivot, &rest](double degrees)
			{
				QTransform around;
				around.translate(pivot.x(), pivot.y());
				around.rotate(degrees);
				around.translate(-pivot.x(), -pivot.y());
				return around.map(rest);
			};
			// The blade's x where it crosses the actuator's line (y = 0).
			auto bladeAtActuator = [&pivot, &turned](double degrees)
			{
				const QPointF tip = turned(degrees);
				return pivot.x() + (tip.x() - pivot.x()) * (0.0 - pivot.y()) / (tip.y() - pivot.y());
			};
			const std::string name = type;
			TEST_ASSERT_M(turn > 0.0, name + ": the blade turns clockwise");
			if (normallyOpen)
			{
				TEST_ASSERT_M(rest.x() < pivot.x() - 0.1, name + ": open NO blade left of the axis");
				TEST_ASSERT_M(std::abs(turned(turn).x() - pivot.x()) < 0.02, name + ": closed NO blade on the axis");
			}
			else
			{
				TEST_ASSERT_M(rest.x() > pivot.x() + 0.1, name + ": NC blade rests right of the lead");
				for (double step = 0.0; step <= turn; step += turn / 16)
					TEST_ASSERT_M(turned(step).x() >= rest.x() - 1e-9 && turned(step).y() > rest.y() - 1e-9,
								  name + ": the opening NC blade stays clear of the L");
				TEST_ASSERT_M(turned(turn).x() > rest.x() + 0.3, name + ": the open NC blade is visibly away from its seat");
			}
			if (actuator)
			{
				// Drawn state: the NO actuator touches the open blade, the NC one the closed blade; the driven state
				// moves both together.
				const SymbolShape& line = actuator->shapes[0];
				const QPointF scale = std::get<QPointF>(actuator->rules[0].states[0].value);
				const double drawn = line.points.back().x();
				const double driven = actuator->pivot.x() + (drawn - actuator->pivot.x()) * scale.x();
				TEST_ASSERT_M(std::abs(drawn - bladeAtActuator(0.0)) < 0.35, name + ": actuator at the drawn blade");
				TEST_ASSERT_M(std::abs(driven - bladeAtActuator(turn)) < 0.35, name + ": actuator at the driven blade");
				TEST_ASSERT_M(driven > drawn, name + ": pressing pushes the actuator to the right");
			}
		}
		TEST_COMPARE(contacts, 6);
	}

	// T-181: a number parameter in a symbol text below 0.01 or from 10000 up reads in engineering units, the prefix joined
	// to the unit after the space ("10 µF"); the usual values read as before ("0.03", "1000", "400").
	TEST_FUNCTION(parameterTextsInEngineeringUnits)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const QUuid capacitorId(QStringLiteral("c65c16a0-5434-5414-ad34-c205f1a3924c"));
		const Definition* capacitor = library.definition(capacitorId);
		TEST_ASSERT(capacitor != nullptr);
		if (!capacitor)
			return;
		const Definition block(Definition::Kind::Block);
		Instance part;
		part.definition = capacitorId;
		const QString micro = QString(QChar(0x00B5));
		TEST_COMPARE(instanceText(library, block, part, QStringLiteral("{capacitance} F")), QString("10 ") + micro + "F");	// the default 1e-05
		const auto with = [&](double value, const QString& text) {
			Instance copy = part;
			copy.parameters[QStringLiteral("capacitance")] = value;
			return instanceText(library, block, copy, text);
		};
		TEST_COMPARE(with(22000, QStringLiteral("{capacitance} ") + QChar(0x03a9)), QStringLiteral("22 k") + QChar(0x03a9));
		TEST_COMPARE(with(4.7e-9, QStringLiteral("{capacitance} F")), QString("4.7 nF"));
		TEST_COMPARE(with(2.2e6, QStringLiteral("{capacitance}")), QString("2.2M"));
		TEST_COMPARE(with(0.0047, QStringLiteral("{capacitance} F")), QString("4.7 mF"));
		TEST_COMPARE(with(999999.9999, QStringLiteral("{capacitance} V")), QString("1 MV"));	// rounded up to the next prefix
		// Unchanged: 0.01 up to below 10000, and 0.
		TEST_COMPARE(with(0.03, QStringLiteral("{capacitance} A")), QString("0.03 A"));
		TEST_COMPARE(with(1000, QStringLiteral("{capacitance} V")), QString("1000 V"));
		TEST_COMPARE(with(400, QStringLiteral("{capacitance} V")), QString("400 V"));
		TEST_COMPARE(with(0, QStringLiteral("{capacitance} F")), QString("0 F"));
		TEST_COMPARE(with(1e-5, QStringLiteral("{capacitance} {tag}")), QString("10") + micro + " ");	// no unit after it: joined to the number
	}
};

TEST_INSTANTIATE(TST_library);
