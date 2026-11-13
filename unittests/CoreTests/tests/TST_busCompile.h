// @file TST_busCompile.h
// @brief Tests of compiling buses (T-080): a three-phase motor fed through a 3P+N+PE bus across a block boundary runs as
// when wired directly, with one node per member and one segment per member; a mismatching bus type and a bus wired to a
// single-conductor pin block the start with their location; mixed domains, a member's domain included, block the start.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_behaviours.h"
#include "tests/TST_blockCompile.h"
#include "tests/TST_blockInterface.h"
#include "tests/TST_model.h"
#include "tests/TST_simulation.h"
#include <set>

namespace BusCompileTestHelpers
{
	using namespace CircuitSimulator;

	inline const QUuid kThreePhase = QUuid("00000000-0000-0000-0000-0000000000b3");
	inline const QUuid kSinglePhase = QUuid("00000000-0000-0000-0000-0000000000b1");
	inline const QUuid kAir = QUuid("00000000-0000-0000-0000-0000000000a1");

	inline void addBus(Project& project, const QUuid& id, const char* name, const std::vector<std::pair<const char*, QString>>& members)
	{
		BusType bus;
		bus.id = id;
		bus.name = QString::fromLatin1(name);
		for (const auto& [member, domain] : members)
			bus.members.push_back({ QString::fromLatin1(member), domain, {} });
		project.busTypes.push_back(bus);
		project.addDefinition(fanOutDefinition(bus));
	}

	inline Id tagged(Definition& block, Id instance, const char* tag)
	{
		block.setDevice(instance, block.addDevice(QString::fromLatin1(tag)));
		return instance;
	}

	struct Fixture
	{
		Project project;
		QUuid drive;		// the block with the bus port, the inner fan-out and the motor
		Id driveSheet = 0;
		Id port = 0;
		Id innerFanOut = 0;
		Id innerBusWire = 0;
		Id rootSheet = 0;
		Id rootFanOut = 0;
		Id rootBusWire = 0;
		Id a1 = 0;
	};

	// Root: mains X1 (grid3) at (0, 10) wired L1..PE to the fan-out W1 at (30, 30) (bus pin (28, 30), members at
	// (32, 30 + 2k)); a bus wire from W1's bus pin to the bus port P of the block Drive placed as A1 at (60, 30).
	// Drive: port P (bus `portBus`) at (0, 8), pin (2, 8); a bus wire to the fan-out W1 at (8, 8) (bus pin (6, 8),
	// members at (10, 8 + 2k)); L1, L2, L3 and PE wired to the motor M1 (motor3) at (24, 30); N stays open.
	inline Fixture motorThroughBus(const QUuid& portBus = kThreePhase)
	{
		using ModelTestHelpers::instanceOf;
		using ModelTestHelpers::wireThrough;
		Fixture f;
		f.project = BlockInterfaceTestHelpers::withLibraryParts({ "grid3", "motor3", "port_in", "lamp" });
		const QString e = Keys::kElectrical;
		addBus(f.project, kThreePhase, "3P+N+PE", { { "L1", e }, { "L2", e }, { "L3", e }, { "N", e }, { "PE", e } });
		addBus(f.project, kSinglePhase, "1P+N+PE", { { "L", e }, { "N", e }, { "PE", e } });
		addBus(f.project, kAir, "Air", { { "P", QStringLiteral("pneumatic") }, { "PE", e } });

		Definition drive(Definition::Kind::Block);
		drive.name = { { "en", "Drive" } };
		f.drive = drive.id();
		f.driveSheet = drive.addSheet("Drive");
		Instance port = BlockInterfaceTestHelpers::port("port_in", 0, 8, QStringLiteral("P"));
		port.parameters[Keys::kBusType] = portBus.toString(QUuid::WithoutBraces);
		f.port = drive.addInstance(f.driveSheet, port);
		f.innerFanOut = tagged(drive, drive.addInstance(f.driveSheet, instanceOf(fanOutId(kThreePhase), 8, 8)), "W1");
		tagged(drive, drive.addInstance(f.driveSheet, instanceOf(LibraryTestHelpers::stableId("motor3"), 24, 30)), "M1");
		f.innerBusWire = drive.addWire(f.driveSheet, wireThrough({ QPoint(2, 8), QPoint(6, 8) }));
		drive.addWire(f.driveSheet, wireThrough({ QPoint(10, 8), QPoint(22, 8), QPoint(22, 28) }));
		drive.addWire(f.driveSheet, wireThrough({ QPoint(10, 10), QPoint(24, 10), QPoint(24, 28) }));
		drive.addWire(f.driveSheet, wireThrough({ QPoint(10, 12), QPoint(26, 12), QPoint(26, 28) }));
		drive.addWire(f.driveSheet, wireThrough({ QPoint(10, 16), QPoint(18, 16), QPoint(18, 34), QPoint(27, 34), QPoint(27, 30) }));
		f.project.addDefinition(drive);

		Definition root(Definition::Kind::Block);
		root.name = { { "en", "Main" } };
		f.rootSheet = root.addSheet("Main");
		tagged(root, root.addInstance(f.rootSheet, instanceOf(LibraryTestHelpers::stableId("grid3"), 0, 10)), "X1");
		f.rootFanOut = tagged(root, root.addInstance(f.rootSheet, instanceOf(fanOutId(kThreePhase), 30, 30)), "W1");
		for (int k = 0; k < 5; ++k)
		{
			const int x = 42 - 2 * k;
			root.addWire(f.rootSheet, wireThrough({ QPoint(2, 6 + 2 * k), QPoint(x, 6 + 2 * k), QPoint(x, 30 + 2 * k), QPoint(32, 30 + 2 * k) }));
		}
		f.a1 = tagged(root, root.addInstance(f.rootSheet, instanceOf(f.drive, 60, 30)), "A1");
		const QPoint pin = BlockCompileTestHelpers::outerPin(f.project, *root.instance(f.a1), f.port);
		f.rootBusWire = root.addWire(f.rootSheet, wireThrough({ QPoint(28, 30), QPoint(28, 50), QPoint(pin.x(), 50), pin }));
		f.project.root = root.id();
		f.project.addDefinition(root);
		return f;
	}

	inline std::vector<Diagnostic> withCode(const CompileResult& result, const char* code)
	{
		std::vector<Diagnostic> found;
		for (const Diagnostic& diagnostic : result.diagnostics)
			if (diagnostic.code == QLatin1String(code))
				found.push_back(diagnostic);
		return found;
	}

	inline bool locatedAt(const Diagnostic& diagnostic, const QUuid& definition, Id element, const InstancePath& path)
	{
		return std::any_of(diagnostic.locations.begin(), diagnostic.locations.end(), [&](const Diagnostic::Location& at)
			{ return at.definition == definition && at.element == element && at.instancePath == path; });
	}
}

class TST_busCompile : public UnitTest::Test
{
	TEST_CLASS(TST_busCompile)
public:
	TST_busCompile()
		: Test("TST_busCompile")
	{
		ADD_TEST(TST_busCompile::motorThroughBusRuns);
		ADD_TEST(TST_busCompile::memberNodesAndSegments);
		ADD_TEST(TST_busCompile::mismatchBlocksStart);
		ADD_TEST(TST_busCompile::busOnSingleConductorPin);
		ADD_TEST(TST_busCompile::mixedDomainsBlockStart);
	}

private:
	// Fan-out, bus wire, block with a bus port, fan-out inside, motor: it runs as when wired directly, phases in order.
	TEST_FUNCTION(motorThroughBusRuns)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusCompileTestHelpers;
		using namespace SimulationTestHelpers;

		const Fixture f = motorThroughBus();
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT_M(result.model && !BlockCompileTestHelpers::compileErrors(result), CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		TEST_COMPARE(int(withCode(result, "compile.unknownBehaviour").size()), 0);
		for (const RuntimeModel::Component& component : result.model->components)
			TEST_ASSERT(component.behaviour != Keys::kFanOut && component.behaviour != Keys::kPort);
		TEST_COMPARE(result.model->components.size(), std::size_t(2));	// X1 and A1/M1

		Simulation simulation(result.model);
		simulation.advance(0.002);
		const Project direct = BehaviourTestHelpers::motorCircuit(LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath), "motor3", { 0, 1, 2 });
		Simulation reference(compiled(direct));
		reference.advance(0.002);
		TEST_ASSERT(flag(reference, direct, "M1.on") && flag(simulation, f.project, "A1/M1.on"));
		TEST_COMPARE(number(simulation, f.project, "A1/M1.speed"), number(reference, direct, "M1.speed"));
		TEST_ASSERT(!flag(simulation, f.project, "A1/M1.warning"));
		TEST_ASSERT(simulation.frame()->active.empty());
		TEST_COMPARE_F(number(simulation, f.project, "A1/M1.U"), number(reference, direct, "M1.U"), 1.0);
		TEST_COMPARE(label(simulation, f.project, "A1/M1.U"), QString("L1"));
		TEST_COMPARE(label(simulation, f.project, "A1/M1.V"), QString("L2"));
		TEST_COMPARE(label(simulation, f.project, "A1/M1.W"), QString("L3"));
		TEST_COMPARE(label(simulation, f.project, "A1/M1.PE"), QString("PE"));
	}

	// Every point of a bus net has a node per member, every bus wire segment a segment per member; the inner bus
	// points are aliases of the outer ones member by member; the numbering is deterministic.
	TEST_FUNCTION(memberNodesAndSegments)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusCompileTestHelpers;

		const Fixture f = motorThroughBus();
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT_M(result.model, CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		const RuntimeModel& model = *result.model;
		std::set<int> members;
		for (int k = 0; k < 5; ++k)
		{
			const int at = model.nodeAt({}, f.rootSheet, QPoint(28, 50), k);
			TEST_ASSERT(at >= 0 && model.nodes[std::size_t(at)].member == k);
			members.insert(at);
			const int segment = model.segment({}, f.rootBusWire, 0, k);
			TEST_ASSERT(segment >= 0 && model.segments[std::size_t(segment)].member == k);
			// Inside A1 the port's point is the outer bus node of the same member.
			const int inner = model.nodeAt({ f.a1 }, f.driveSheet, QPoint(2, 8), k);
			const int outer = model.nodeAt({}, f.rootSheet, BlockCompileTestHelpers::outerPin(f.project, *f.project.definition(f.project.root)->instance(f.a1), f.port), k);
			TEST_ASSERT(inner >= 0 && inner == outer);
			TEST_ASSERT(model.segment({ f.a1 }, f.innerBusWire, 0, k) >= 0);
		}
		TEST_COMPARE(members.size(), std::size_t(5));
		TEST_COMPARE(model.segment({}, f.rootBusWire, 0, 5), -1);
		TEST_COMPARE(model.nodeAt({}, f.rootSheet, QPoint(2, 6), 1), -1);	// a single-conductor point has member 0 only
		// The root fan-out's L1 pin is the bus's L1 node at its bus pin; L2 not.
		const int l1 = model.nodeAt({}, f.rootSheet, QPoint(32, 30));
		TEST_ASSERT(l1 >= 0 && l1 == model.nodeAt({}, f.rootSheet, QPoint(28, 30), 0) && l1 != model.nodeAt({}, f.rootSheet, QPoint(28, 30), 1));
		TEST_ASSERT(BlockCompileTestHelpers::dump(compile(f.project, f.project.root)) == BlockCompileTestHelpers::dump(result));
	}

	// The port carries 1P+N+PE: both the outer and the inner bus net touch two bus types; located by definition,
	// instance and instance path.
	TEST_FUNCTION(mismatchBlocksStart)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusCompileTestHelpers;

		const Fixture f = motorThroughBus(kSinglePhase);
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT(!result.model);
		const std::vector<Diagnostic> found = withCode(result, "compile.busMismatch");
		TEST_COMPARE(int(found.size()), 2);
		bool outer = false;
		bool inner = false;
		for (const Diagnostic& diagnostic : found)
		{
			TEST_ASSERT(diagnostic.source == Diagnostic::Source::Compile && diagnostic.severity == Diagnostic::Severity::Error);
			TEST_ASSERT(diagnostic.arguments.contains("3P+N+PE") && diagnostic.arguments.contains("1P+N+PE"));
			outer = outer || (locatedAt(diagnostic, f.project.root, f.rootFanOut, { f.rootFanOut }) && locatedAt(diagnostic, f.project.root, f.a1, { f.a1 }));
			inner = inner || (locatedAt(diagnostic, f.drive, f.port, { f.a1, f.port }) && locatedAt(diagnostic, f.drive, f.innerFanOut, { f.a1, f.innerFanOut }));
		}
		TEST_ASSERT_M(outer && inner, CompileTestHelpers::codes(result));

		// sim.start refuses it.
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		context.project = f.project;
		context.block = f.project.root;
		const CommandResult start = registry.run(QStringLiteral("sim.start"), context);
		TEST_ASSERT(!start.ok && !context.simulating());

		// An unknown bus type on the port is an error of its own.
		Project unknown = f.project;
		Definition& drive = *unknown.definition(f.drive);
		Instance* port = drive.instance(f.port);
		port->parameters[Keys::kBusType] = QStringLiteral("no such bus");
		const CompileResult missing = compile(unknown, unknown.root);
		TEST_ASSERT(!missing.model && !withCode(missing, "compile.unknownBusType").empty());
	}

	// A bus wire ending on a single-conductor pin is a mismatch.
	TEST_FUNCTION(busOnSingleConductorPin)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusCompileTestHelpers;

		Fixture f = motorThroughBus();
		Definition& root = *f.project.definition(f.project.root);
		const Id lamp = tagged(root, root.addInstance(f.rootSheet, ModelTestHelpers::instanceOf(LibraryTestHelpers::stableId("lamp"), 28, 54)), "H1");
		const std::optional<PinDecl> first = pinOf(f.project, *f.project.definition(LibraryTestHelpers::stableId("lamp")), 1);
		TEST_ASSERT(first.has_value());
		if (!first)
			return;
		root.addWire(f.rootSheet, ModelTestHelpers::wireThrough({ QPoint(28, 50), root.instance(lamp)->pinPosition(*first) }));
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT(!result.model);
		const std::vector<Diagnostic> found = withCode(result, "compile.busMismatch");
		TEST_ASSERT_M(found.size() == 1 && found.front().arguments.value(3).isEmpty() && locatedAt(found.front(), f.project.root, lamp, { lamp }),
					  CompileTestHelpers::codes(result));
	}

	// A pneumatic port on an electrical net, and a fan-out member of another domain wired to an electrical pin.
	TEST_FUNCTION(mixedDomainsBlockStart)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusCompileTestHelpers;

		// The Drive port becomes a single pneumatic conductor wired to the inner fan-out's bus pin and from outside to
		// the root's bus wire: the root net mixes a bus and a single pin, the inner one too.
		{
			Fixture f = motorThroughBus();
			Definition& drive = *f.project.definition(f.drive);
			Instance* port = drive.instance(f.port);
			port->parameters[Keys::kBusType] = QString();
			port->parameters[Keys::kDomain] = QStringLiteral("pneumatic");
			const CompileResult result = compile(f.project, f.project.root);
			TEST_ASSERT(!result.model && !withCode(result, "compile.busMismatch").empty());
		}
		// A root port of domain pneumatic whose pin (2, 6) sits on X1's L1.
		{
			Fixture f = motorThroughBus();
			Definition& root = *f.project.definition(f.project.root);
			Instance port = BlockInterfaceTestHelpers::port("port_in", 0, 6, QStringLiteral("AIR"));
			port.parameters[Keys::kDomain] = QStringLiteral("pneumatic");
			const Id air = root.addInstance(f.rootSheet, port);
			const CompileResult result = compile(f.project, f.project.root);
			TEST_ASSERT(!result.model);
			const std::vector<Diagnostic> found = withCode(result, "compile.mixedDomains");
			TEST_ASSERT_M(found.size() == 1 && found.front().arguments.contains("pneumatic") && found.front().arguments.contains("electrical")
							  && locatedAt(found.front(), f.project.root, air, { air }),
						  CompileTestHelpers::codes(result));
		}
		// The Air fan-out's pneumatic member P wired to X1's N: the member's domain counts.
		{
			Fixture f = motorThroughBus();
			Definition& root = *f.project.definition(f.project.root);
			const Id air = tagged(root, root.addInstance(f.rootSheet, ModelTestHelpers::instanceOf(fanOutId(kAir), -10, 20)), "W2");
			root.addWire(f.rootSheet, ModelTestHelpers::wireThrough({ QPoint(-8, 20), QPoint(-8, 12), QPoint(2, 12) }));
			const CompileResult result = compile(f.project, f.project.root);
			TEST_ASSERT(!result.model);
			const std::vector<Diagnostic> found = withCode(result, "compile.mixedDomains");
			TEST_ASSERT_M(found.size() == 1 && found.front().arguments.contains("W2:P") && locatedAt(found.front(), f.project.root, air, { air }),
						  CompileTestHelpers::codes(result));
		}
	}
};

TEST_INSTANTIATE(TST_busCompile);
