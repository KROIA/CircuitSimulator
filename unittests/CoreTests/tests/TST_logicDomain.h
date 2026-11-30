// @file TST_logicDomain.h
// @brief Tests of the logic domain in model and compile (T-196): node domains and logic nets on a mixed sheet (wires,
// labels across sheets and a logic bus joined), signal-type mismatches through a port, the logic ERC (multiple drivers,
// undriven nets, severity overrides), no electrical unknowns for logic nets, part.setPins with signalType, and the
// signalType golden round trip.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockInterface.h"
#include "tests/TST_busCompile.h"
#include "tests/TST_compile.h"
#include "tests/TST_file.h"
#include "tests/TST_labelCompile.h"
#include "tests/TST_library.h"
#include "tests/TST_model.h"
#include "tests/TST_simulation.h"

namespace LogicDomainTestHelpers
{
	using namespace CircuitSimulator;

	inline const QUuid kGatePart = QUuid("00000000-0000-0000-0000-0000000196a1");
	inline const QUuid kIntGatePart = QUuid("00000000-0000-0000-0000-0000000196a2");
	inline const QUuid kData = QUuid("00000000-0000-0000-0000-0000000196b1");
	inline const QUuid kGoldenRoot = QUuid("00000000-0000-0000-0000-0000000196c1");

	inline PinDecl logicPin(const char* name, int x, int y, const QString& type = Keys::kBit)
	{
		PinDecl pin = ModelTestHelpers::pinAt(QString::fromLatin1(name), x, y);
		pin.domain = Keys::kLogic;
		pin.signalType = type;
		return pin;
	}

	// A gate part (behaviour Gate, inert until T-197): IN1 (-2, -1), IN2 (-2, 1), OUT (2, 0), all of type `type`.
	inline Definition gatePart(const QUuid& id = kGatePart, const QString& type = Keys::kBit)
	{
		Definition part(Definition::Kind::Part, id);
		part.behaviour = Keys::kGate;
		part.name = { { "en", "Gate" } };
		part.addPin(logicPin("IN1", -2, -1, type));
		part.addPin(logicPin("IN2", -2, 1, type));
		part.addPin(logicPin("OUT", 2, 0, type));
		return part;
	}

	inline Id gate(Definition& block, Id sheet, int x, int y, const char* tag, const QUuid& part = kGatePart)
	{
		return BusCompileTestHelpers::tagged(block, block.addInstance(sheet, ModelTestHelpers::instanceOf(part, x, y)), tag);
	}

	inline Id pinNamed(const Project& project, const QUuid& part, const char* name)
	{
		for (const PinDecl& pin : pinsOf(project, *project.definition(part)))
			if (pin.name == QLatin1String(name))
				return pin.id();
		return 0;
	}

	// The logic net of a pin of the gate at `path`; -1 when none.
	inline int netOf(const Project& project, const RuntimeModel& model, const InstancePath& path, const char* pin, const QUuid& part = kGatePart)
	{
		return model.logicNet(model.node(path, pinNamed(project, part, pin)));
	}

	inline bool isPin(const Project& project, const RuntimeModel& model, const RuntimeModel::LogicPin& pin, const InstancePath& path, const char* name,
					  const QUuid& part = kGatePart)
	{
		const RuntimeModel::Component& component = model.components[std::size_t(pin.component)];
		return component.path == path && component.pins[std::size_t(pin.pin)] == pinNamed(project, part, name);
	}

	// A location of the finding names `element` in `definition` (any instance path).
	inline bool names(const Diagnostic& diagnostic, const QUuid& definition, Id element)
	{
		return std::any_of(diagnostic.locations.begin(), diagnostic.locations.end(),
						   [&](const Diagnostic::Location& at) { return at.definition == definition && at.element == element; });
	}

	inline Project lampLoop()
	{
		return SimulationTestHelpers::loop(LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath), { "supply", 2, 10, "G1" }, "sw_no", "S1", {}, 12);
	}

	struct Mixed
	{
		Project base;		// the lamp loop alone
		Project project;	// with the logic
		Id mainSheet = 0;
		Id k1 = 0, k2 = 0, k3 = 0, k4 = 0, k5 = 0;
		Id wireA = 0;		// K1.OUT -> K2.IN1
	};

	// The DC lamp loop of TST_simulation (G1, S1, H1 at x <= 10) plus logic on its sheet and on a second sheet "Logic":
	//   Main:  K1 gate at (40, 10), K2 at (50, 10); wire A (42, 10) (45, 10) (45, 9) (48, 9): K1.OUT -> K2.IN1; the net
	//          label SIG at K2.OUT (52, 10).
	//   Logic: K3 at (10, 10) with the net label SIG at its IN1 (8, 9); the logic bus D2 (D0, D1): fan-out W1 at (30, 10)
	//          (bus pin (28, 10), D0 (32, 10), D1 (32, 12)) and W2 at (40, 10), their bus pins wired; K4 at (20, 30) drives
	//          W1.D0, W2.D0 feeds K5.IN1 (K5 at (50, 20)). The other logic pins are open.
	inline Mixed mixed()
	{
		using ModelTestHelpers::wireThrough;
		Mixed f;
		f.base = lampLoop();
		f.project = f.base;
		f.project.addDefinition(gatePart());
		BusCompileTestHelpers::addBus(f.project, kData, "D2", { { "D0", Keys::kLogic }, { "D1", Keys::kLogic } });
		Definition& root = *f.project.definition(f.project.root);
		f.mainSheet = root.sheets().front().id();
		f.k1 = gate(root, f.mainSheet, 40, 10, "K1");
		f.k2 = gate(root, f.mainSheet, 50, 10, "K2");
		f.wireA = root.addWire(f.mainSheet, wireThrough({ QPoint(42, 10), QPoint(45, 10), QPoint(45, 9), QPoint(48, 9) }));
		root.addLabel(f.mainSheet, LabelCompileTestHelpers::labelAt("SIG", 52, 10, Label::Kind::Net));

		const Id logic = root.addSheet("Logic");
		f.k3 = gate(root, logic, 10, 10, "K3");
		root.addLabel(logic, LabelCompileTestHelpers::labelAt("SIG", 8, 9, Label::Kind::Net));
		BusCompileTestHelpers::tagged(root, root.addInstance(logic, ModelTestHelpers::instanceOf(fanOutId(kData), 30, 10)), "W1");
		BusCompileTestHelpers::tagged(root, root.addInstance(logic, ModelTestHelpers::instanceOf(fanOutId(kData), 40, 10)), "W2");
		root.addWire(logic, wireThrough({ QPoint(28, 10), QPoint(28, 6), QPoint(38, 6), QPoint(38, 10) }));
		f.k4 = gate(root, logic, 20, 30, "K4");
		root.addWire(logic, wireThrough({ QPoint(22, 30), QPoint(34, 30), QPoint(34, 10), QPoint(32, 10) }));
		f.k5 = gate(root, logic, 50, 20, "K5");
		root.addWire(logic, wireThrough({ QPoint(42, 10), QPoint(44, 10), QPoint(44, 19), QPoint(48, 19) }));
		return f;
	}

	struct PortFixture
	{
		Project project;
		QUuid block;
		Id port = 0;
		Id inner = 0;		// K1 inside the block
		Id a1 = 0;
		Id k2 = 0;			// outside, its OUT wired to A1's pin N
	};

	// Block "Logic block" (6 x 4): a logic input port N (signal type `portType`; none: the port part's) at (0, 8), pin
	// (2, 8), wired to IN1 (4, 8) of the gate K1 (`innerPart`) at (6, 9); N on the left side. Root: the block as A1 at
	// (20, 20); the gate K2 (`outerPart`) at (10, 20) with its OUT (12, 20) wired to A1's pin N.
	inline PortFixture throughPort(const QString& portType, const QUuid& innerPart, const QUuid& outerPart)
	{
		using ModelTestHelpers::wireThrough;
		PortFixture f;
		f.project = BlockInterfaceTestHelpers::withLibraryParts({ "port_in" });
		f.project.addDefinition(gatePart());
		f.project.addDefinition(gatePart(kIntGatePart, Keys::kInt));

		Definition block(Definition::Kind::Block);
		block.name = { { "en", "Logic block" } };
		f.block = block.id();
		const Id inner = block.addSheet("Inner");
		Instance port = BlockInterfaceTestHelpers::port("port_in", 0, 8, QStringLiteral("N"));
		port.parameters[Keys::kDomain] = Keys::kLogic;
		if (!portType.isEmpty())
			port.parameters[Keys::kSignalType] = portType;
		f.port = block.addInstance(inner, port);
		f.inner = gate(block, inner, 6, 9, "K1", innerPart);
		block.addWire(inner, wireThrough({ QPoint(2, 8), QPoint(4, 8) }));
		block.appearance.size = QSize(6, 4);
		block.appearance.pins[f.port] = { PinSide::Left, 2, {} };
		f.project.addDefinition(block);

		Definition root(Definition::Kind::Block);
		root.name = { { "en", "Main" } };
		f.project.root = root.id();
		const Id sheet = root.addSheet("Main");
		const Instance placed = ModelTestHelpers::instanceOf(f.block, 20, 20);
		const std::optional<PinDecl> pin = pinOf(f.project, *f.project.definition(f.block), f.port);
		const QPoint at = pin ? placed.pinPosition(*pin) : QPoint(18, 22);
		f.a1 = BusCompileTestHelpers::tagged(root, root.addInstance(sheet, placed), "A1");
		f.k2 = gate(root, sheet, 10, 20, "K2", outerPart);
		root.addWire(sheet, wireThrough({ QPoint(12, 20), QPoint(16, 20), QPoint(16, at.y()), at }));
		f.project.addDefinition(root);
		return f;
	}

	// A part with a bit, an int and a real logic pin and an electrical pin, placed once on a root with fixed ids.
	inline Project goldenProject()
	{
		Project project;
		Definition part(Definition::Kind::Part, kGatePart);
		part.behaviour = Keys::kGate;
		part.name = { { "en", "Typed pins" } };
		part.addPin(logicPin("IN1", -2, -1));
		part.addPin(logicPin("IN2", -2, 1, Keys::kInt));
		part.addPin(logicPin("OUT", 2, 0, Keys::kReal));
		part.addPin(ModelTestHelpers::pinAt(QStringLiteral("PE"), 0, 2));
		project.addDefinition(part);
		Definition root(Definition::Kind::Block, kGoldenRoot);
		root.name = { { "en", "Main" } };
		project.root = kGoldenRoot;
		const Id sheet = root.addSheet("Main");
		root.addInstance(sheet, ModelTestHelpers::instanceOf(kGatePart, 10, 10));
		project.addDefinition(root);
		return project;
	}

	// The written form of goldenProject(). "writtenBy" is replaced by the running version before comparing.
	inline QByteArray golden()
	{
		static const char text[] = R"GOLDEN({
    "definitions": [
        {
            "actions": [
            ],
            "behaviour": "Gate",
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "drives": "",
            "id": "00000000-0000-0000-0000-0000000196a1",
            "kind": "part",
            "name": {
                "en": "Typed pins"
            },
            "nextId": 5,
            "parameters": [
            ],
            "pins": [
                {
                    "designation": "",
                    "domain": "logic",
                    "id": 1,
                    "name": "IN1",
                    "x": -2,
                    "y": -1
                },
                {
                    "designation": "",
                    "domain": "logic",
                    "id": 2,
                    "name": "IN2",
                    "signalType": "int",
                    "x": -2,
                    "y": 1
                },
                {
                    "designation": "",
                    "domain": "logic",
                    "id": 3,
                    "name": "OUT",
                    "signalType": "real",
                    "x": 2,
                    "y": 0
                },
                {
                    "designation": "",
                    "id": 4,
                    "name": "PE",
                    "x": 0,
                    "y": 2
                }
            ],
            "tagLetter": ""
        },
        {
            "actions": [
            ],
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "devices": [
            ],
            "id": "00000000-0000-0000-0000-0000000196c1",
            "kind": "block",
            "name": {
                "en": "Main"
            },
            "nextId": 3,
            "parameters": [
            ],
            "sheets": [
                {
                    "id": 1,
                    "instances": [
                        {
                            "actions": {
                            },
                            "definition": "00000000-0000-0000-0000-0000000196a1",
                            "device": 0,
                            "id": 2,
                            "mirrored": false,
                            "parameters": {
                            },
                            "rotation": 0,
                            "terminals": {
                            },
                            "x": 10,
                            "y": 10
                        }
                    ],
                    "name": "Main",
                    "wires": [
                    ]
                }
            ],
            "tagLetter": ""
        }
    ],
    "format": "CircuitSimulator",
    "formatVersion": 2,
    "root": "00000000-0000-0000-0000-0000000196c1",
    "writtenBy": "0.0.0"
}
)GOLDEN";
		return QByteArray(text);
	}
}

class TST_logicDomain : public UnitTest::Test
{
	TEST_CLASS(TST_logicDomain)
public:
	TST_logicDomain()
		: Test("TST_logicDomain")
	{
		ADD_TEST(TST_logicDomain::signalTypeDefaults);
		ADD_TEST(TST_logicDomain::mixedSheetPartition);
		ADD_TEST(TST_logicDomain::logicSheetAddsNoUnknowns);
		ADD_TEST(TST_logicDomain::typeMismatchThroughPort);
		ADD_TEST(TST_logicDomain::multipleDrivers);
		ADD_TEST(TST_logicDomain::undriven);
		ADD_TEST(TST_logicDomain::setPinsSignalType);
		ADD_TEST(TST_logicDomain::signalTypeGolden);
	}

private:
	// A pin is bit by default; signalTypeOf() only speaks for logic pins; a Port's signal type comes from its parameter,
	// else its part's pin (bit).
	TEST_FUNCTION(signalTypeDefaults)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicDomainTestHelpers;

		PinDecl pin;
		TEST_COMPARE(pin.signalType, QString("bit"));
		TEST_ASSERT(signalTypeOf(pin).isEmpty());
		pin.signalType = Keys::kInt;
		TEST_ASSERT(signalTypeOf(pin).isEmpty());	// electrical: ignored
		pin.domain = Keys::kLogic;
		TEST_COMPARE(signalTypeOf(pin), QString("int"));
		pin.signalType.clear();
		TEST_COMPARE(signalTypeOf(pin), QString("bit"));

		const PortFixture typed = throughPort(Keys::kReal, kGatePart, kGatePart);
		const std::optional<PinDecl> real = pinOf(typed.project, *typed.project.definition(typed.block), typed.port);
		TEST_ASSERT(real && real->domain == Keys::kLogic && signalTypeOf(*real) == Keys::kReal);
		const PortFixture plain = throughPort(QString(), kGatePart, kGatePart);
		const std::optional<PinDecl> bit = pinOf(plain.project, *plain.project.definition(plain.block), plain.port);
		TEST_ASSERT(bit && signalTypeOf(*bit) == Keys::kBit);

		TEST_COMPARE(behaviourLogicOutputs(Keys::kGate), QStringList({ "OUT" }));
		TEST_ASSERT(behaviourLogicOutputs(Keys::kCoil).isEmpty() && behaviourLogicOutputs(QStringLiteral("NoSuchBehaviour")).isEmpty());
	}

	// The mixed sheet compiles without logic findings: electrical nodes for the lamp loop, logic nodes for the gates;
	// wire, label (across sheets) and bus join the logic nets with their outputs and inputs. The lamp loop solves as
	// without the logic.
	TEST_FUNCTION(mixedSheetPartition)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicDomainTestHelpers;
		using BusCompileTestHelpers::withCode;

		const Mixed f = mixed();
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT_M(result.model != nullptr, CompileTestHelpers::codes(result));
		const std::shared_ptr<const RuntimeModel> loopOnly = SimulationTestHelpers::compiled(f.base);
		TEST_ASSERT(loopOnly != nullptr);
		if (!result.model || !loopOnly)
			return;
		const RuntimeModel& model = *result.model;
		TEST_ASSERT_M(withCode(result, "erc.logicMultipleDrivers").empty() && withCode(result, "erc.logicUndriven").empty(), CompileTestHelpers::codes(result));
		TEST_ASSERT(withCode(result, "compile.logicTypeMismatch").empty() && withCode(result, "compile.mixedDomains").empty());

		// Domains: the loop keeps its nodes, all electrical; the gates sit on logic nodes; logic nodes and nets agree.
		int electricalNodes = 0;
		for (std::size_t n = 0; n < model.nodes.size(); ++n)
		{
			electricalNodes += model.nodes[n].domain == Keys::kElectrical ? 1 : 0;
			TEST_ASSERT((model.nodes[n].domain == Keys::kLogic) == (model.logicNet(int(n)) >= 0));
		}
		TEST_COMPARE(electricalNodes, int(loopOnly->nodes.size()));
		for (const RuntimeModel::Component& component : model.components)
			for (const int node : component.nodes)
				TEST_COMPARE(model.nodes[std::size_t(node)].domain, QString(component.behaviour == Keys::kGate ? "logic" : "electrical"));

		// Wire A: K1.OUT drives K2.IN1.
		const int a = netOf(f.project, model, { f.k1 }, "OUT");
		TEST_ASSERT(a >= 0 && a == netOf(f.project, model, { f.k2 }, "IN1"));
		if (a < 0)
			return;
		const RuntimeModel::LogicNet& netA = model.logicNets[std::size_t(a)];
		TEST_COMPARE(netA.type, QString("bit"));
		TEST_ASSERT(netA.outputs.size() == 1 && isPin(f.project, model, netA.outputs[0], { f.k1 }, "OUT"));
		TEST_ASSERT(netA.inputs.size() == 1 && isPin(f.project, model, netA.inputs[0], { f.k2 }, "IN1"));
		TEST_ASSERT(std::is_sorted(netA.nodes.begin(), netA.nodes.end()));
		TEST_COMPARE(netA.nodes.size(), std::size_t(4));	// two pins, two corners

		// The label SIG joins K2.OUT on Main with K3.IN1 on Logic.
		const int sig = netOf(f.project, model, { f.k2 }, "OUT");
		TEST_ASSERT(sig >= 0 && sig != a && sig == netOf(f.project, model, { f.k3 }, "IN1"));
		if (sig >= 0)
			TEST_ASSERT(model.logicNets[std::size_t(sig)].outputs.size() == 1 && model.logicNets[std::size_t(sig)].inputs.size() == 1);

		// The bus D2 joins K4.OUT with K5.IN1 through the member D0.
		const int d0 = netOf(f.project, model, { f.k4 }, "OUT");
		TEST_ASSERT(d0 >= 0 && d0 == netOf(f.project, model, { f.k5 }, "IN1"));
		if (d0 >= 0)
		{
			const RuntimeModel::LogicNet& bus = model.logicNets[std::size_t(d0)];
			TEST_ASSERT(bus.outputs.size() == 1 && isPin(f.project, model, bus.outputs[0], { f.k4 }, "OUT"));
			TEST_ASSERT(bus.inputs.size() == 1 && isPin(f.project, model, bus.inputs[0], { f.k5 }, "IN1"));
		}
		// An open pin is a net of its own; the nets are numbered by their lowest node.
		const int open = netOf(f.project, model, { f.k1 }, "IN2");
		TEST_ASSERT(open >= 0 && open != netOf(f.project, model, { f.k1 }, "IN1"));
		for (std::size_t n = 1; n < model.logicNets.size(); ++n)
			TEST_ASSERT(model.logicNets[n - 1].nodes.front() < model.logicNets[n].nodes.front());

		// The simulation: the lamp lights as without the logic; logic segments carry no current.
		Simulation simulation(result.model);
		Simulation reference(loopOnly);
		SimulationTestHelpers::post(simulation, f.project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		SimulationTestHelpers::post(reference, f.base, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		simulation.advance(0.003);
		reference.advance(0.003);
		TEST_ASSERT(SimulationTestHelpers::flag(simulation, f.project, "H1.on"));
		TEST_COMPARE(SimulationTestHelpers::number(simulation, f.project, "H1.X2"), SimulationTestHelpers::number(reference, f.base, "H1.X2"));
		TEST_COMPARE(simulation.frame()->electrical->solverNodes, reference.frame()->electrical->solverNodes);
		const int segment = model.segment({}, f.wireA, 0);
		TEST_ASSERT(segment >= 0 && simulation.frame()->electrical->currents[std::size_t(segment)].dc == 0.0);
		TEST_ASSERT(simulation.frame()->active.empty());
	}

	// A sheet with logic only adds no unknown to the electrical solve: same solver nodes, same readings.
	TEST_FUNCTION(logicSheetAddsNoUnknowns)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicDomainTestHelpers;
		using ModelTestHelpers::wireThrough;

		const Project base = lampLoop();
		Project withLogic = base;
		withLogic.addDefinition(gatePart());
		Definition& root = *withLogic.definition(withLogic.root);
		const Id sheet = root.addSheet("Logic");
		gate(root, sheet, 10, 10, "K1");
		gate(root, sheet, 20, 10, "K2");
		root.addWire(sheet, wireThrough({ QPoint(12, 10), QPoint(15, 10), QPoint(15, 9), QPoint(18, 9) }));
		root.addWire(sheet, wireThrough({ QPoint(22, 10), QPoint(24, 10), QPoint(24, 20), QPoint(6, 20), QPoint(6, 11), QPoint(8, 11) }));

		const std::shared_ptr<const RuntimeModel> a = SimulationTestHelpers::compiled(base);
		const std::shared_ptr<const RuntimeModel> b = SimulationTestHelpers::compiled(withLogic);
		TEST_ASSERT(a && b);
		if (!a || !b)
			return;
		TEST_ASSERT(b->nodes.size() > a->nodes.size() && b->logicNets.size() > 1 && a->logicNets.empty());
		Simulation first(a);
		Simulation second(b);
		SimulationTestHelpers::post(first, base, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		SimulationTestHelpers::post(second, withLogic, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
		first.advance(0.002);
		second.advance(0.002);
		TEST_COMPARE(second.frame()->electrical->solverNodes, first.frame()->electrical->solverNodes);
		for (const char* notation : { "H1.X1", "H1.X2" })
			TEST_COMPARE(SimulationTestHelpers::number(second, withLogic, notation), SimulationTestHelpers::number(first, base, notation));
		TEST_ASSERT(SimulationTestHelpers::flag(second, withLogic, "H1.on"));
		// A logic node reads 0 V in the electrical solution.
		for (std::size_t n = 0; n < b->nodes.size(); ++n)
			if (b->nodes[n].domain == Keys::kLogic)
				TEST_ASSERT(second.frame()->electrical->nodes[n].dc == 0.0);
	}

	// One signal type per logic net, also through a port: inside the block (port int, gate bit), outside (block pin int,
	// gate bit); all int compiles to one int net across the port.
	TEST_FUNCTION(typeMismatchThroughPort)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicDomainTestHelpers;
		using BusCompileTestHelpers::withCode;

		{
			const PortFixture f = throughPort(Keys::kInt, kGatePart, kIntGatePart);
			const CompileResult result = compile(f.project, f.project.root);
			const std::vector<Diagnostic> found = withCode(result, "compile.logicTypeMismatch");
			TEST_ASSERT_M(!result.model && found.size() == 1, CompileTestHelpers::codes(result));
			if (found.size() == 1)
			{
				const Diagnostic& d = found.front();
				TEST_COMPARE(d.source, Diagnostic::Source::Compile);
				TEST_COMPARE(d.severity, Diagnostic::Severity::Error);
				TEST_ASSERT_M(d.arguments.size() == 4 && d.arguments.contains("int") && d.arguments.contains("bit") && d.arguments.contains("K1:IN1"),
							  d.arguments.join(',').toStdString());
				TEST_ASSERT(names(d, f.block, f.port) && names(d, f.block, f.inner));
			}
		}
		{
			const PortFixture f = throughPort(Keys::kInt, kIntGatePart, kGatePart);
			const CompileResult result = compile(f.project, f.project.root);
			const std::vector<Diagnostic> found = withCode(result, "compile.logicTypeMismatch");
			TEST_ASSERT_M(!result.model && found.size() == 1, CompileTestHelpers::codes(result));
			if (found.size() == 1)
			{
				TEST_ASSERT_M(found.front().arguments.contains("K2:OUT"), found.front().arguments.join(',').toStdString());
				TEST_ASSERT(names(found.front(), f.project.root, f.a1) && names(found.front(), f.project.root, f.k2));
			}
		}
		{
			const PortFixture f = throughPort(Keys::kInt, kIntGatePart, kIntGatePart);
			const CompileResult result = compile(f.project, f.project.root);
			TEST_ASSERT_M(result.model && withCode(result, "compile.logicTypeMismatch").empty(), CompileTestHelpers::codes(result));
			if (!result.model)
				return;
			const RuntimeModel& model = *result.model;
			const int net = netOf(f.project, model, { f.k2 }, "OUT", kIntGatePart);
			TEST_ASSERT(net >= 0 && net == netOf(f.project, model, { f.a1, f.inner }, "IN1", kIntGatePart));
			if (net >= 0)
			{
				const RuntimeModel::LogicNet& logic = model.logicNets[std::size_t(net)];
				TEST_COMPARE(logic.type, QString("int"));
				TEST_ASSERT(logic.outputs.size() == 1 && logic.inputs.size() == 1);	// the port is neither
			}
			TEST_ASSERT(withCode(result, "erc.logicUndriven").empty() && withCode(result, "erc.logicMultipleDrivers").empty());
		}
	}

	// Two outputs on one logic net: an ERC error at both, which does not block the start; the settings lower or drop it.
	TEST_FUNCTION(multipleDrivers)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicDomainTestHelpers;
		using BusCompileTestHelpers::withCode;

		Mixed f = mixed();
		Definition& root = *f.project.definition(f.project.root);
		const Id k6 = gate(root, f.mainSheet, 40, 20, "K6");
		root.addWire(f.mainSheet, ModelTestHelpers::wireThrough({ QPoint(42, 20), QPoint(45, 20), QPoint(45, 10) }));
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT_M(result.model != nullptr, CompileTestHelpers::codes(result));
		const std::vector<Diagnostic> found = withCode(result, "erc.logicMultipleDrivers");
		TEST_ASSERT_M(found.size() == 1, CompileTestHelpers::codes(result));
		if (found.size() == 1)
		{
			const Diagnostic& d = found.front();
			TEST_COMPARE(d.source, Diagnostic::Source::Erc);
			TEST_COMPARE(d.severity, Diagnostic::Severity::Error);
			TEST_COMPARE(d.arguments, QStringList({ "K1:OUT", "K6:OUT" }));
			TEST_COMPARE(d.locations.size(), std::size_t(2));
			TEST_ASSERT(BusCompileTestHelpers::locatedAt(d, f.project.root, f.k1, { f.k1 }));
			TEST_ASSERT(BusCompileTestHelpers::locatedAt(d, f.project.root, k6, { k6 }));
		}
		if (result.model)
		{
			const int net = netOf(f.project, *result.model, { f.k1 }, "OUT");
			TEST_ASSERT(net >= 0 && result.model->logicNets[std::size_t(net)].outputs.size() == 2);
		}

		f.project.settings.erc[QStringLiteral("erc.logicMultipleDrivers")] = ErcSeverity::Off;
		TEST_ASSERT(withCode(compile(f.project, f.project.root), "erc.logicMultipleDrivers").empty());
		f.project.settings.erc[QStringLiteral("erc.logicMultipleDrivers")] = ErcSeverity::Warning;
		const std::vector<Diagnostic> lowered = withCode(compile(f.project, f.project.root), "erc.logicMultipleDrivers");
		TEST_ASSERT(lowered.size() == 1 && lowered.front().severity == Diagnostic::Severity::Warning);
	}

	// Inputs wired together without an output: a warning at the first input. A single open input is not reported; a
	// wire on it is.
	TEST_FUNCTION(undriven)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicDomainTestHelpers;
		using BusCompileTestHelpers::withCode;

		Mixed f = mixed();
		Definition& root = *f.project.definition(f.project.root);
		const Id k7 = gate(root, f.mainSheet, 60, 30, "K7");
		root.addWire(f.mainSheet, ModelTestHelpers::wireThrough({ QPoint(58, 29), QPoint(56, 29), QPoint(56, 31), QPoint(58, 31) }));
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT_M(result.model != nullptr, CompileTestHelpers::codes(result));
		const std::vector<Diagnostic> found = withCode(result, "erc.logicUndriven");
		TEST_ASSERT_M(found.size() == 1, CompileTestHelpers::codes(result));
		if (found.size() == 1)
		{
			TEST_COMPARE(found.front().source, Diagnostic::Source::Erc);
			TEST_COMPARE(found.front().severity, Diagnostic::Severity::Warning);
			TEST_COMPARE(found.front().arguments, QStringList({ "K7:IN1" }));
			TEST_ASSERT(BusCompileTestHelpers::locatedAt(found.front(), f.project.root, k7, { k7 }));
		}

		root.addWire(f.mainSheet, ModelTestHelpers::wireThrough({ QPoint(38, 11), QPoint(36, 11) }));
		const std::vector<Diagnostic> stub = withCode(compile(f.project, f.project.root), "erc.logicUndriven");
		TEST_COMPARE(stub.size(), std::size_t(2));
		TEST_ASSERT(std::any_of(stub.begin(), stub.end(), [](const Diagnostic& d) { return d.arguments == QStringList({ "K1:IN2" }); }));

		f.project.settings.erc[QStringLiteral("erc.logicUndriven")] = ErcSeverity::Off;
		TEST_ASSERT(withCode(compile(f.project, f.project.root), "erc.logicUndriven").empty());
	}

	// part.setPins takes signalType (bit, int, real) and refuses other values.
	TEST_FUNCTION(setPinsSignalType)
	{
		TEST_START;
		using namespace CircuitSimulator;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QString part = session.run(QStringLiteral("part.new"), { { "name", "Typed" }, { "behaviour", "Load" } }).data.toString();
		const auto record = [](int id, const char* type)
		{
			QVariantMap pin{ { "id", id }, { "domain", "logic" } };
			if (type)
				pin.insert("signalType", type);
			return pin;
		};
		const CommandResult done = session.run(QStringLiteral("part.setPins"), { { "definition", part }, { "pins", QVariantList{ record(1, nullptr), record(2, "real") } } });
		TEST_ASSERT_M(done.ok, done.diagnostics.empty() ? std::string() : done.diagnostics.front().code.toStdString());
		const Definition* typed = session.context().project.definition(QUuid::fromString(part));
		TEST_ASSERT(typed && typed->pins().size() == 2);
		if (!typed || typed->pins().size() != 2)
			return;
		TEST_COMPARE(typed->pins()[0].signalType, QString("bit"));
		TEST_COMPARE(typed->pins()[1].signalType, QString("real"));

		const CommandResult refused = session.run(QStringLiteral("part.setPins"), { { "definition", part }, { "pins", QVariantList{ record(1, nullptr), record(2, "string") } } });
		TEST_ASSERT(!refused.ok && !refused.diagnostics.empty() && refused.diagnostics.front().code == QLatin1String("command.badArgument"));
		TEST_COMPARE(session.context().project.definition(QUuid::fromString(part))->pins()[1].signalType, QString("real"));
	}

	// signalType is written only on logic pins that are not bit; the golden reads back to the same model and bytes; an
	// empty signalType is refused.
	TEST_FUNCTION(signalTypeGolden)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicDomainTestHelpers;

		const Project project = goldenProject();
		const QByteArray written = writeProject(project);
		const QByteArray expected = FileTestHelpers::withCurrentVersion(golden());
		TEST_ASSERT_M(written == expected, FileTestHelpers::firstDifference(written, expected));
		TEST_COMPARE(int(expected.count("\"signalType\"")), 2);	// IN2 and OUT
		TEST_ASSERT(expected.contains("\"signalType\": \"int\"") && expected.contains("\"signalType\": \"real\""));

		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, read, error), (error.code + " " + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(writeProject(read) == expected);
		const Definition* part = read.definition(kGatePart);
		TEST_ASSERT(part && *part == *project.definition(kGatePart));
		if (!part)
			return;
		const std::vector<PinDecl>& pins = part->pins();
		TEST_ASSERT(pins.size() == 4 && pins[0].signalType == Keys::kBit && pins[1].signalType == Keys::kInt && pins[2].signalType == Keys::kReal
					&& signalTypeOf(pins[3]).isEmpty());

		QByteArray empty = expected;
		empty.replace("\"signalType\": \"int\"", "\"signalType\": \"\"");
		Project refused;
		TEST_ASSERT(!readProject(empty, refused, error) && error.code == QLatin1String("file.invalid"));
	}
};

TEST_INSTANTIATE(TST_logicDomain);
