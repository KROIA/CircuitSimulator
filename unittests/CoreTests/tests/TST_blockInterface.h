// @file TST_blockInterface.h
// @brief Tests of the block interface (T-063): Port parts, derived block pins (pinsOf) with appearance and automatic
// placement, nets across a block pin, port renaming, the file layout of appearance, resources and pin domain, and the
// rule that core/src asks for an instance's pins only through pinsOf().
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_file.h"
#include "tests/TST_library.h"
#include "tests/TST_model.h"
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

namespace BlockInterfaceTestHelpers
{
	using namespace CircuitSimulator;

	// A project with the library's ports and lamp, a block "Light" with an input port START and an output port LAMP
	// placed by its appearance (6 x 4, START left at 2, LAMP right at 2), and a root that places the block at (10, 10).
	struct BlockFixture
	{
		Project project;
		QUuid block;
		Id portIn = 0;
		Id portOut = 0;
		Id rootSheet = 0;
		Id placed = 0;	// the block instance on the root
	};

	inline Project withLibraryParts(const std::vector<const char*>& types)
	{
		const Project library = LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath);
		Project project;
		for (const char* type : types)
			if (const Definition* part = library.definition(LibraryTestHelpers::stableId(type)))
				project.addDefinition(*part);
		return project;
	}

	inline Instance port(const char* type, int x, int y, const QString& name = {})
	{
		Instance instance = ModelTestHelpers::instanceOf(LibraryTestHelpers::stableId(type), x, y);
		if (!name.isEmpty())
			instance.parameters[Keys::kName] = name;
		return instance;
	}

	inline BlockFixture blockFixture()
	{
		BlockFixture f;
		f.project = withLibraryParts({ "port_in", "port_out", "port_bidir", "lamp" });
		Definition block(Definition::Kind::Block);
		block.name = { { "en", "Light" } };
		const Id inner = block.addSheet("Inner");
		f.portIn = block.addInstance(inner, port("port_in", 2, 4, "START"));
		f.portOut = block.addInstance(inner, port("port_out", 12, 4, "LAMP"));
		block.appearance.size = QSize(6, 4);
		block.appearance.pins[f.portIn] = { PinSide::Left, 2, {} };
		block.appearance.pins[f.portOut] = { PinSide::Right, 2, {} };
		f.block = block.id();
		f.project.addDefinition(block);

		Definition root(Definition::Kind::Block);
		root.name = { { "en", "Main" } };
		f.rootSheet = root.addSheet("Main");
		f.placed = root.addInstance(f.rootSheet, ModelTestHelpers::instanceOf(f.block, 10, 10));
		f.project.root = root.id();
		f.project.addDefinition(root);
		return f;
	}

	// The lamp (pins X1 = 1 at (0, -2), X2 = 2 at (0, 2)) at (20, 14) and a wire from the block's LAMP pin (17, 12) to X1.
	inline std::pair<Id, Id> wireLampToBlock(BlockFixture& f)
	{
		Definition& root = *f.project.definition(f.project.root);
		const Id lamp = root.addInstance(f.rootSheet, ModelTestHelpers::instanceOf(LibraryTestHelpers::stableId("lamp"), 20, 14));
		const Id wire = root.addWire(f.rootSheet, ModelTestHelpers::wireThrough({ QPoint(17, 12), QPoint(20, 12) }));
		return { lamp, wire };
	}

	// A block with a logic port placed by its appearance, an image resource, and the port part with a bus pin.
	inline Project appearanceProject()
	{
		Project project;
		Definition part(Definition::Kind::Part, QUuid("00000000-0000-0000-0000-000000000002"));
		part.name = { { "en", "Logic port" } };
		part.behaviour = Keys::kPort;
		PinDecl pin = ModelTestHelpers::pinAt("1", -2, 0);
		pin.domain = QStringLiteral("logic");
		pin.busType = QStringLiteral("bus1");
		part.addPin(pin);
		project.addDefinition(part);

		Definition block(Definition::Kind::Block, QUuid("00000000-0000-0000-0000-000000000001"));
		block.name = { { "en", "Light" } };
		const Id sheet = block.addSheet("Inner");
		Instance instance = ModelTestHelpers::instanceOf(part.id(), 4, 2);
		instance.parameters[Keys::kName] = QStringLiteral("START");
		const Id portId = block.addInstance(sheet, instance);
		block.appearance.size = QSize(6, 4);
		block.appearance.title = { { "en", "Light" }, { "de", "Licht" } };
		block.appearance.description = { { "en", "A lamp behind a port." } };
		block.appearance.image = QStringLiteral("icon");
		block.appearance.pins[portId] = { PinSide::Left, 2, {} };
		const unsigned char png[] = { 137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0, 0, 2, 0, 0, 0, 3, 8, 6, 0, 0, 0 };
		block.resources.push_back({ QStringLiteral("icon"), QStringLiteral("image/png"), QByteArray(reinterpret_cast<const char*>(png), sizeof(png)), {} });
		project.addDefinition(block);
		project.root = block.id();
		return project;
	}

	// The written form of appearanceProject(). "writtenBy" is replaced by the running version before comparing.
	inline QByteArray appearanceGolden()
	{
		static const char text[] = R"GOLDEN({
    "definitions": [
        {
            "actions": [
            ],
            "appearance": {
                "description": {
                    "en": "A lamp behind a port."
                },
                "height": 4,
                "image": "icon",
                "pins": {
                    "2": {
                        "offset": 2,
                        "side": "left"
                    }
                },
                "title": {
                    "de": "Licht",
                    "en": "Light"
                },
                "width": 6
            },
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "devices": [
            ],
            "id": "00000000-0000-0000-0000-000000000001",
            "kind": "block",
            "name": {
                "en": "Light"
            },
            "nextId": 3,
            "parameters": [
            ],
            "resources": [
                {
                    "data": "iVBORw0KGgoAAAANSUhEUgAAAAIAAAADCAYAAAA=",
                    "id": "icon",
                    "type": "image/png"
                }
            ],
            "sheets": [
                {
                    "id": 1,
                    "instances": [
                        {
                            "actions": {
                            },
                            "definition": "00000000-0000-0000-0000-000000000002",
                            "device": 0,
                            "id": 2,
                            "mirrored": false,
                            "parameters": {
                                "name": "START"
                            },
                            "rotation": 0,
                            "terminals": {
                            },
                            "x": 4,
                            "y": 2
                        }
                    ],
                    "name": "Inner",
                    "wires": [
                    ]
                }
            ],
            "tagLetter": ""
        },
        {
            "actions": [
            ],
            "behaviour": "Port",
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "drives": "",
            "id": "00000000-0000-0000-0000-000000000002",
            "kind": "part",
            "name": {
                "en": "Logic port"
            },
            "nextId": 2,
            "parameters": [
            ],
            "pins": [
                {
                    "busType": "bus1",
                    "designation": "",
                    "domain": "logic",
                    "id": 1,
                    "name": "1",
                    "x": -2,
                    "y": 0
                }
            ],
            "tagLetter": ""
        }
    ],
    "format": "CircuitSimulator",
    "formatVersion": 2,
    "root": "00000000-0000-0000-0000-000000000001",
    "writtenBy": "0.0.0"
}
)GOLDEN";
		return QByteArray(text);
	}

	// Occurrences of `pins()` in `content` (not inside a longer name such as `m_pins()`).
	inline int pinsCalls(const std::string& content)
	{
		static const std::regex call(R"((^|[^A-Za-z0-9_])pins\(\))");
		return int(std::distance(std::sregex_iterator(content.begin(), content.end(), call), std::sregex_iterator()));
	}
}

class TST_blockInterface : public UnitTest::Test
{
	TEST_CLASS(TST_blockInterface)
public:
	TST_blockInterface()
		: Test("TST_blockInterface")
	{
		ADD_TEST(TST_blockInterface::portPartsInLibrary);
		ADD_TEST(TST_blockInterface::blockPinsAtAppearancePositions);
		ADD_TEST(TST_blockInterface::portsPlacedAutomatically);
		ADD_TEST(TST_blockInterface::placedPortsGetUniqueNames);
		ADD_TEST(TST_blockInterface::netsJoinRootWireToBlockPin);
		ADD_TEST(TST_blockInterface::renamedPortRenamesPinAndKeepsWire);
		ADD_TEST(TST_blockInterface::compileKeepsPassingWithPorts);
		ADD_TEST(TST_blockInterface::appearanceGoldenRoundTrip);
		ADD_TEST(TST_blockInterface::resourcesWithinCaps);
		ADD_TEST(TST_blockInterface::pinsOnlyThroughPinsOf);
	}

private:
	// Three Port parts (in, out, bidir) in category "blocks" with one pin each; Port has no signals.
	TEST_FUNCTION(portPartsInLibrary)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const QStringList* signalNames = behaviourSignals(Keys::kPort);
		TEST_ASSERT(signalNames != nullptr && signalNames->isEmpty());
		const Project library = loadOrEmpty(kLibraryPath);
		const std::vector<std::pair<const char*, QString>> ports = { { "port_in", Keys::kIn }, { "port_out", Keys::kOut }, { "port_bidir", Keys::kBidir } };
		for (const auto& [type, direction] : ports)
		{
			const Definition* part = library.definition(stableId(type));
			TEST_ASSERT_M(part != nullptr, type);
			if (!part)
				continue;
			TEST_ASSERT(part->behaviour == Keys::kPort && part->category == QLatin1String("blocks") && part->tagLetter.isEmpty());
			TEST_COMPARE(part->pins().size(), std::size_t(1));
			const ParameterDecl* name = part->parameter(Keys::kName);
			const ParameterDecl* dir = part->parameter(Keys::kDirection);
			const ParameterDecl* domain = part->parameter(Keys::kDomain);
			const ParameterDecl* bus = part->parameter(Keys::kBusType);
			TEST_ASSERT(name && name->exposure == Exposure::Editable && name->defaultValue == ParameterValue(QString()));
			TEST_ASSERT(dir && dir->exposure == Exposure::ReadOnly && dir->defaultValue == ParameterValue(direction));
			TEST_ASSERT(domain && domain->defaultValue == ParameterValue(Keys::kElectrical));
			TEST_ASSERT(bus && bus->defaultValue == ParameterValue(QString()));
			TEST_ASSERT(part->symbols.count(QStringLiteral("IEC")) == 1);
		}
	}

	// A block with two ports placed on the root has two pins, at the appearance positions.
	TEST_FUNCTION(blockPinsAtAppearancePositions)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;

		const BlockFixture f = blockFixture();
		const Definition& block = *f.project.definition(f.block);
		const std::vector<PinDecl> pins = pinsOf(f.project, block);
		TEST_COMPARE(pins.size(), std::size_t(2));
		if (pins.size() != 2)
			return;
		TEST_COMPARE(pins[0].id(), f.portIn);
		TEST_ASSERT(pins[0].name == QLatin1String("START") && pins[0].position == QPoint(-1, 2));
		TEST_COMPARE(pins[1].id(), f.portOut);
		TEST_ASSERT(pins[1].name == QLatin1String("LAMP") && pins[1].position == QPoint(7, 2));
		TEST_ASSERT(pins[0].domain == Keys::kElectrical && pins[0].busType.isEmpty());
		TEST_ASSERT(blockSize(f.project, block) == QSize(6, 4));

		const Instance& placed = *f.project.definition(f.project.root)->instance(f.placed);
		TEST_ASSERT(placed.pinPosition(pins[0]) == QPoint(9, 12));
		TEST_ASSERT(placed.pinPosition(pins[1]) == QPoint(17, 12));
		const std::optional<PinDecl> out = pinOf(f.project, block, f.portOut);
		TEST_ASSERT(out && out->name == QLatin1String("LAMP"));
		TEST_ASSERT(!pinOf(f.project, block, 999));

		// A part's pins are its declared ones; an unknown kind has none.
		const Definition* lamp = f.project.definition(LibraryTestHelpers::stableId("lamp"));
		TEST_ASSERT(lamp && pinsOf(f.project, *lamp) == lamp->pins());
		TEST_ASSERT(pinsOf(f.project, Definition(Definition::Kind::Unknown)).empty());
	}

	// Without a placement: inputs left, outputs right, bidirectional at the bottom, evenly spaced; empty names get
	// IN1, OUT1, IO1; the body grows with the ports.
	TEST_FUNCTION(portsPlacedAutomatically)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;

		Project project = withLibraryParts({ "port_in", "port_out", "port_bidir" });
		Definition block(Definition::Kind::Block);
		const Id sheet = block.addSheet("Inner");
		const Id in1 = block.addInstance(sheet, port("port_in", 0, 0));
		const Id in2 = block.addInstance(sheet, port("port_in", 0, 4));
		const Id out = block.addInstance(sheet, port("port_out", 10, 0));
		const Id io = block.addInstance(sheet, port("port_bidir", 10, 4));
		project.addDefinition(block);
		Definition& stored = *project.definition(block.id());

		std::vector<PinDecl> pins = pinsOf(project, stored);
		TEST_COMPARE(pins.size(), std::size_t(4));
		if (pins.size() != 4)
			return;
		TEST_ASSERT(blockSize(project, stored) == QSize(4, 6));
		const std::vector<std::tuple<Id, const char*, QPoint>> expected = {
			{ in1, "IN1", QPoint(-1, 2) }, { in2, "IN2", QPoint(-1, 4) }, { out, "OUT1", QPoint(5, 3) }, { io, "IO1", QPoint(2, 7) } };
		for (std::size_t k = 0; k < expected.size(); ++k)
		{
			const auto& [id, name, position] = expected[k];
			TEST_COMPARE(pins[k].id(), id);
			TEST_ASSERT_M(pins[k].name == QLatin1String(name) && pins[k].position == position,
						  pins[k].name.toStdString() + " at " + std::to_string(pins[k].position.x()) + "," + std::to_string(pins[k].position.y()));
		}
		TEST_ASSERT(freePortName(project, stored, Keys::kIn) == QLatin1String("IN3"));
		TEST_ASSERT(freePortName(project, stored, Keys::kBidir) == QLatin1String("IO2"));

		// A placed input takes its offset; the other input goes to the first free one on the pitch.
		stored.appearance.pins[in2] = { PinSide::Left, 2, {} };
		pins = pinsOf(project, stored);
		TEST_ASSERT(pins.size() == 4 && pins[1].position == QPoint(-1, 2) && pins[0].position == QPoint(-1, 4));
	}

	// Placing a port without a name names it IN<n> / OUT<n> / IO<n>, unique in the block (D-042).
	TEST_FUNCTION(placedPortsGetUniqueNames)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;

		BlockFixture f = blockFixture();
		const Id sheet = f.project.definition(f.block)->sheets().front().id();
		Transaction t(f.project, "place ports");
		const Id a = placeInstance(t, f.block, sheet, port("port_in", 2, 10));
		const Id b = placeInstance(t, f.block, sheet, port("port_in", 2, 14));
		const Id c = placeInstance(t, f.block, sheet, port("port_bidir", 2, 18));
		const Id d = placeInstance(t, f.block, sheet, port("port_out", 2, 22, "LAMP2"));
		TEST_ASSERT(a && b && c && d);
		TEST_ASSERT(t.commit().errors.empty());
		const Definition& block = *f.project.definition(f.block);
		auto nameOf = [&block](Id id) { return std::get<QString>(block.instance(id)->parameters.at(Keys::kName)); };
		TEST_ASSERT(nameOf(a) == QLatin1String("IN1") && nameOf(b) == QLatin1String("IN2") && nameOf(c) == QLatin1String("IO1"));
		TEST_ASSERT(nameOf(d) == QLatin1String("LAMP2"));
		TEST_COMPARE(pinsOf(f.project, block).size(), std::size_t(6));
	}

	// Definition::nets joins a wire on the root to the block pin it ends on.
	TEST_FUNCTION(netsJoinRootWireToBlockPin)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace ModelTestHelpers;

		BlockFixture f = blockFixture();
		const auto [lamp, wire] = wireLampToBlock(f);
		const std::vector<Net> nets = f.project.definition(f.project.root)->nets(f.project);
		const int net = netOf(nets, { f.placed, f.portOut });
		TEST_ASSERT(net >= 0);
		TEST_COMPARE(netOf(nets, { lamp, 1 }), net);
		TEST_COMPARE(netOfWire(nets, wire), net);
		TEST_ASSERT(netOf(nets, { f.placed, f.portIn }) >= 0 && netOf(nets, { f.placed, f.portIn }) != net);
	}

	// Renaming the port renames the outer pin; the pin keeps its id and position, so the outer wire stays connected.
	TEST_FUNCTION(renamedPortRenamesPinAndKeepsWire)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace ModelTestHelpers;

		BlockFixture f = blockFixture();
		const auto [lamp, wire] = wireLampToBlock(f);
		const Wire before = *f.project.definition(f.project.root)->wire(wire);
		Transaction t(f.project, "rename port");
		TEST_ASSERT(setParameter(t, f.block, f.portOut, Keys::kName, ParameterValue(QStringLiteral("H1"))));
		TEST_ASSERT(t.commit().errors.empty());

		const std::optional<PinDecl> pin = pinOf(f.project, *f.project.definition(f.block), f.portOut);
		TEST_ASSERT(pin && pin->name == QLatin1String("H1") && pin->position == QPoint(7, 2));
		const Definition& root = *f.project.definition(f.project.root);
		TEST_ASSERT(root.wire(wire) && *root.wire(wire) == before);
		const std::vector<Net> nets = root.nets(f.project);
		TEST_ASSERT(netOf(nets, { f.placed, f.portOut }) >= 0 && netOf(nets, { f.placed, f.portOut }) == netOf(nets, { lamp, 1 }));
	}

	// A block with ports compiles without compile errors (the port merge itself: TST_blockCompile).
	TEST_FUNCTION(compileKeepsPassingWithPorts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;

		BlockFixture f = blockFixture();
		wireLampToBlock(f);
		const CompileResult result = compile(f.project, f.project.root);
		for (const Diagnostic& diagnostic : result.diagnostics)
			TEST_ASSERT_M(diagnostic.severity != Diagnostic::Severity::Error || diagnostic.source != Diagnostic::Source::Compile,
						  diagnostic.code.toStdString());
		TEST_ASSERT(result.model != nullptr);
	}

	// Appearance, resources and pin domain and bus type: the written form is the golden text, and reading it gives the
	// same project and the same bytes again.
	TEST_FUNCTION(appearanceGoldenRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace FileTestHelpers;

		const Project built = appearanceProject();
		const QByteArray expected = withCurrentVersion(appearanceGolden());
		const QByteArray written = writeProject(built);
		TEST_ASSERT_M(written == expected, firstDifference(written, expected));
		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, read, error), error.code.toStdString() + " " + error.arguments.join(' ').toStdString());
		const Definition* block = read.definition(built.root);
		TEST_ASSERT(block && *block == *built.definition(built.root));
		TEST_ASSERT(read.definition(QUuid("00000000-0000-0000-0000-000000000002")) != nullptr
					&& *read.definition(QUuid("00000000-0000-0000-0000-000000000002")) == *built.definition(QUuid("00000000-0000-0000-0000-000000000002")));
		const QByteArray again = writeProject(read);
		TEST_ASSERT_M(again == expected, firstDifference(again, expected));

		// The block pin of the read project: id, name, domain and bus from the port, position from the appearance.
		const std::vector<PinDecl> pins = block ? pinsOf(read, *block) : std::vector<PinDecl>();
		TEST_ASSERT(pins.size() == 1 && pins[0].id() == 2 && pins[0].name == QLatin1String("START") && pins[0].position == QPoint(-1, 2)
					&& pins[0].domain == QLatin1String("logic") && pins[0].busType == QLatin1String("bus1"));

		// An electrical pin and a block without an appearance write neither key.
		const QByteArray plain = writeProject(sampleProject());
		TEST_ASSERT(!plain.contains("\"domain\"") && !plain.contains("\"appearance\"") && !plain.contains("\"resources\""));
	}

	// Images above the I6 caps, broken base64 and an unknown side refuse the file with the position.
	TEST_FUNCTION(resourcesWithinCaps)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockInterfaceTestHelpers;
		using namespace FileTestHelpers;

		const QString valid = QString::fromUtf8(appearanceGolden());
		const QString data = QStringLiteral("iVBORw0KGgoAAAANSUhEUgAAAAIAAAADCAYAAAA=");
		TEST_ASSERT(valid.contains(data));
		const QString path = QStringLiteral("/definitions/0/resources/0/data");

		// 5000 pixels wide.
		Diagnostic tooWide = refusal(QString(valid).replace(data, QStringLiteral("iVBORw0KGgoAAAANSUhEUgAAE4gAAAADCAYAAAA=")).toUtf8());
		TEST_ASSERT(tooWide.code == QLatin1String("file.tooLarge") && !tooWide.arguments.isEmpty() && tooWide.arguments[0] == path);
		// More bytes than kMaxResourceBytes.
		const QString huge = QString::fromLatin1(QByteArray(kMaxResourceBytes + 3, 'A').toBase64());
		Diagnostic tooBig = refusal(QString(valid).replace(data, huge).toUtf8());
		TEST_ASSERT(tooBig.code == QLatin1String("file.tooLarge") && !tooBig.arguments.isEmpty() && tooBig.arguments[0] == path);
		// Not base64.
		Diagnostic broken = refusal(QString(valid).replace(data, QStringLiteral("not base64!")).toUtf8());
		TEST_ASSERT(broken.code == QLatin1String("file.invalid") && !broken.arguments.isEmpty() && broken.arguments[0] == path);
		// Unknown side, negative offset.
		Diagnostic side = refusal(QString(valid).replace(QStringLiteral("\"side\": \"left\""), QStringLiteral("\"side\": \"middle\"")).toUtf8());
		TEST_ASSERT(side.code == QLatin1String("file.unsupported") && !side.arguments.isEmpty()
					&& side.arguments[0] == QLatin1String("/definitions/0/appearance/pins/2/side"));
		Diagnostic offset = refusal(QString(valid).replace(QStringLiteral("\"offset\": 2"), QStringLiteral("\"offset\": -1")).toUtf8());
		TEST_ASSERT(offset.code == QLatin1String("file.invalid") && !offset.arguments.isEmpty()
					&& offset.arguments[0] == QLatin1String("/definitions/0/appearance/pins/2/offset"));
	}

	// Risk 1 of the M3 plan: an instance's pins come from pinsOf() everywhere in core/src. `pins()` (a part's declared
	// pins) is allowed only where listed; a new call fails here.
	TEST_FUNCTION(pinsOnlyThroughPinsOf)
	{
		TEST_START;
		using namespace BlockInterfaceTestHelpers;

		const std::filesystem::path src = std::filesystem::path(CS_CORE_DIR) / "src";
		const std::map<std::string, int> allowed = {
			{ "model/Definition.cpp", 3 },	// pinsOf() itself: the pins of a part, and a port part's own pin; a switch's contact list (T-221)
			{ "file/ProjectFile.cpp", 1 },	// the writer of a part's declared pins
			{ "model/Bus.cpp", 1 },			// regenerating a fan-out part from its previous declared pins (T-079)
		};
		std::string problems;
		std::size_t files = 0;
		std::error_code error;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(src, error))
		{
			const std::string extension = entry.path().extension().string();
			if (!entry.is_regular_file() || (extension != ".cpp" && extension != ".h"))
				continue;
			++files;
			std::ifstream in(entry.path(), std::ios::binary);
			std::stringstream content;
			content << in.rdbuf();
			const int calls = pinsCalls(content.str());
			const std::string file = entry.path().lexically_relative(src).generic_string();
			const auto allowance = allowed.find(file);
			const int limit = allowance == allowed.end() ? 0 : allowance->second;
			if (calls > limit)
				problems += "\n  " + file + ": " + std::to_string(calls) + " pins() (allowed " + std::to_string(limit) + "); use pinsOf()";
		}
		TEST_ASSERT_M(!error && files > 50, "core/src not found at " + src.string());
		TEST_ASSERT_M(problems.empty(), "pins() outside the allow-list:" + problems);
		TEST_COMPARE(pinsCalls("a.pins() b->pins() m_pins() outPins() pinsOf()"), 2);
	}
};

TEST_INSTANTIATE(TST_blockInterface);
