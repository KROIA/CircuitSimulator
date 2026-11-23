// @file TST_blockCompile.h
// @brief Tests of compiling blocks (T-066): block pins, the port node merge per instance path, nesting, recursion, a
// block compiled standalone (also through sim.start {root}), and deterministic numbering.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockInterface.h"
#include "tests/TST_compile.h"
#include "tests/TST_library.h"
#include "tests/TST_model.h"
#include <cmath>
#include <sstream>

namespace BlockCompileTestHelpers
{
	using namespace CircuitSimulator;

	// A block whose input ports P and N sit at (0, 8) and (0, 12), so their pins are at (2, 8) and (2, 12), like the
	// L+ and M pins of a supply at (2, 10).
	struct Block
	{
		QUuid id;
		Id sheet = 0;
		Id p = 0;
		Id n = 0;
		Id inner = 0;	// the lamp (Light) or the placed block (wrapper)
	};

	inline Project parts()
	{
		return BlockInterfaceTestHelpers::withLibraryParts({ "port_in", "lamp", "supply" });
	}

	inline Definition withPorts(const char* name, Block& block)
	{
		using BlockInterfaceTestHelpers::port;
		Definition definition(Definition::Kind::Block);
		definition.name = { { "en", name } };
		block.id = definition.id();
		block.sheet = definition.addSheet("Inner");
		block.p = definition.addInstance(block.sheet, port("port_in", 0, 8, QStringLiteral("P")));
		block.n = definition.addInstance(block.sheet, port("port_in", 0, 12, QStringLiteral("N")));
		return definition;
	}

	// Ports P and N wired to the lamp H1 at (6, 10).
	inline Block addLight(Project& project)
	{
		Block light;
		Definition definition = withPorts("Light", light);
		light.inner = definition.addInstance(light.sheet, ModelTestHelpers::instanceOf(LibraryTestHelpers::stableId("lamp"), 6, 10));
		definition.setDevice(light.inner, definition.addDevice(QStringLiteral("H1")));
		definition.addWire(light.sheet, ModelTestHelpers::wireThrough({ QPoint(2, 8), QPoint(6, 8) }));
		definition.addWire(light.sheet, ModelTestHelpers::wireThrough({ QPoint(2, 12), QPoint(6, 12) }));
		project.addDefinition(definition);
		return light;
	}

	// The outer pin of port `port` of a placed block.
	inline QPoint outerPin(const Project& project, const Instance& placed, Id port)
	{
		const std::optional<PinDecl> pin = pinOf(project, *project.definition(placed.definition), port);
		return pin ? placed.pinPosition(*pin) : QPoint(-1000, -1000);
	}

	// Places `inner` at `at` with device tag `tag`; with `fed` it wires (2, 8) to its pin P and (2, 12) to its pin N.
	inline Id place(const Project& project, Definition& host, Id sheet, const Block& inner, QPoint at, const QString& tag, bool fed)
	{
		const Id placed = host.addInstance(sheet, ModelTestHelpers::instanceOf(inner.id, at.x(), at.y()));
		host.setDevice(placed, host.addDevice(tag));
		if (!fed)
			return placed;
		const QPoint p = outerPin(project, *host.instance(placed), inner.p);
		const QPoint n = outerPin(project, *host.instance(placed), inner.n);
		host.addWire(sheet, ModelTestHelpers::wireThrough({ QPoint(2, 8), QPoint(6, 8), QPoint(6, p.y()), p }));
		host.addWire(sheet, ModelTestHelpers::wireThrough({ QPoint(2, 12), QPoint(4, 12), QPoint(4, n.y()), n }));
		return placed;
	}

	// A block with ports P and N that places `inner` at (10, 10) with `tag`, fed from its ports.
	inline Block addWrapper(Project& project, const char* name, const Block& inner, const QString& tag)
	{
		Block wrapper;
		Definition definition = withPorts(name, wrapper);
		wrapper.inner = place(project, definition, wrapper.sheet, inner, QPoint(10, 10), tag, true);
		project.addDefinition(definition);
		return wrapper;
	}

	// The root: the supply G1 at (2, 10).
	struct Root
	{
		QUuid id;
		Id sheet = 0;
		Definition definition{ Definition::Kind::Block };
	};

	inline Root rootWithSupply()
	{
		Root root;
		root.definition.name = { { "en", "Main" } };
		root.id = root.definition.id();
		root.sheet = root.definition.addSheet("Main");
		const Id supply = root.definition.addInstance(root.sheet, ModelTestHelpers::instanceOf(LibraryTestHelpers::stableId("supply"), 2, 10));
		root.definition.setDevice(supply, root.definition.addDevice(QStringLiteral("G1")));
		return root;
	}

	inline void install(Project& project, const Root& root)
	{
		project.addDefinition(root.definition);
		project.root = root.id;
	}

	// The supply feeding Light as A1, and a second Light A2 at (10, 30) with open pins.
	struct TwoLights
	{
		Project project = parts();
		Block light;
		Id rootSheet = 0;
		Id a1 = 0;
		Id a2 = 0;
	};

	inline TwoLights twoLights()
	{
		TwoLights f;
		f.light = addLight(f.project);
		Root root = rootWithSupply();
		f.rootSheet = root.sheet;
		f.a1 = place(f.project, root.definition, root.sheet, f.light, QPoint(10, 10), QStringLiteral("A1"), true);
		f.a2 = place(f.project, root.definition, root.sheet, f.light, QPoint(10, 30), QStringLiteral("A2"), false);
		install(f.project, root);
		return f;
	}

	// The node of a sheet point of a block instance: a node of its own, or the node it is an alias of; -1 when none.
	inline int nodeAt(const RuntimeModel& model, const InstancePath& block, Id sheet, QPoint point)
	{
		for (std::size_t n = 0; n < model.nodes.size(); ++n)
			if (model.nodes[n].block == block && model.nodes[n].sheet == sheet && model.nodes[n].point == point)
				return int(n);
		for (const RuntimeModel::NodeAlias& alias : model.aliases)
			if (alias.at.block == block && alias.at.sheet == sheet && alias.at.point == point)
				return alias.node;
		return -1;
	}

	inline bool compileErrors(const CompileResult& result)
	{
		return std::any_of(result.diagnostics.begin(), result.diagnostics.end(), [](const Diagnostic& d)
			{ return d.source == Diagnostic::Source::Compile && d.severity == Diagnostic::Severity::Error; });
	}

	inline bool flag(const Simulation& simulation, const Project& project, const QUuid& root, const char* notation)
	{
		const std::optional<SignalValue> value = simulation.frame()->value(project, root, QString::fromLatin1(notation));
		const bool* on = value ? std::get_if<bool>(&*value) : nullptr;
		return on && *on;
	}

	// CompileTestHelpers::dump plus the aliases.
	inline std::string dump(const CompileResult& result)
	{
		std::ostringstream out;
		out << CompileTestHelpers::dump(result);
		if (result.model)
			for (const RuntimeModel::NodeAlias& alias : result.model->aliases)
				out << "alias " << CompileTestHelpers::text(alias.at.block) << " " << alias.at.sheet << " " << alias.at.point.x() << ","
					<< alias.at.point.y() << " -> " << alias.node << "\n";
		return out.str();
	}
}

class TST_blockCompile : public UnitTest::Test
{
	TEST_CLASS(TST_blockCompile)
public:
	TST_blockCompile()
		: Test("TST_blockCompile")
	{
		ADD_TEST(TST_blockCompile::lampInsideBlockLights);
		ADD_TEST(TST_blockCompile::instancesAreIndependent);
		ADD_TEST(TST_blockCompile::innerPotentialEqualsOuter);
		ADD_TEST(TST_blockCompile::threeLevels);
		ADD_TEST(TST_blockCompile::recursionRefused);
		ADD_TEST(TST_blockCompile::standaloneWithOpenPorts);
		ADD_TEST(TST_blockCompile::simStartWithRoot);
		ADD_TEST(TST_blockCompile::deterministicNumbering);
		ADD_TEST(TST_blockCompile::unconnectedBlockPinPerInstance);
	}

private:
	// T-086: an unconnected pin of a block instance is an ERC warning once per instance path, at the instance with its
	// path (the element's own, as compile locations carry it); a connected one is not.
	TEST_FUNCTION(unconnectedBlockPinPerInstance)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCompileTestHelpers;

		// Middle places Light as B1 with its pins open; the root places Middle as A1 (fed) and A2 (open).
		Project project = parts();
		const Block light = addLight(project);
		Block middle;
		Definition definition = withPorts("Middle", middle);
		middle.inner = place(project, definition, middle.sheet, light, QPoint(10, 10), QStringLiteral("B1"), false);
		project.addDefinition(definition);
		Root root = rootWithSupply();
		const Id a1 = place(project, root.definition, root.sheet, middle, QPoint(10, 10), QStringLiteral("A1"), true);
		const Id a2 = place(project, root.definition, root.sheet, middle, QPoint(10, 30), QStringLiteral("A2"), false);
		install(project, root);

		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model != nullptr, CompileTestHelpers::codes(result));
		std::map<std::pair<QUuid, InstancePath>, int> found;	// (definition, path) -> open pins of the instance there
		for (const Diagnostic& d : result.diagnostics)
			if (d.code == QLatin1String("erc.unconnectedPin") && d.locations.size() == 1 && !d.locations[0].instancePath.empty())
			{
				TEST_ASSERT(d.source == Diagnostic::Source::Erc && d.severity == Diagnostic::Severity::Warning);
				TEST_COMPARE(d.locations[0].element, d.locations[0].instancePath.back());
				++found[{ d.locations[0].definition, d.locations[0].instancePath }];
			}
		const std::map<std::pair<QUuid, InstancePath>, int> expected = {
			{ { middle.id, InstancePath{ a1, middle.inner } }, 2 },
			{ { middle.id, InstancePath{ a2, middle.inner } }, 2 },
			{ { project.root, InstancePath{ a2 } }, 2 },
		};
		TEST_ASSERT_M(found == expected, CompileTestHelpers::codes(result));
	}

	// Supply -> port -> lamp inside a block: the lamp is on. Ports become no components.
	TEST_FUNCTION(lampInsideBlockLights)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCompileTestHelpers;

		const TwoLights f = twoLights();
		const CompileResult result = compile(f.project, f.project.root);
		// Only A2's open pins P and N (T-086).
		TEST_ASSERT_M(result.model && CompileTestHelpers::codes(result) == "erc.unconnectedPin erc.unconnectedPin ", CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		TEST_COMPARE(result.model->components.size(), std::size_t(3));	// G1, A1/H1, A2/H1
		for (const RuntimeModel::Component& component : result.model->components)
			TEST_ASSERT(component.behaviour != Keys::kPort);
		Simulation simulation(result.model);
		simulation.advance(0.002);
		TEST_ASSERT(flag(simulation, f.project, f.project.root, "A1/H1.on"));
		TEST_ASSERT(!flag(simulation, f.project, f.project.root, "A2/H1.on"));
	}

	// The same block placed twice: own components (A1/H1, A2/H1), nodes, segments and devices per instance path.
	TEST_FUNCTION(instancesAreIndependent)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCompileTestHelpers;

		const TwoLights f = twoLights();
		const CompileResult result = compile(f.project, f.project.root);
		if (!result.model)
		{
			TEST_ASSERT_M(false, CompileTestHelpers::codes(result));
			return;
		}
		const RuntimeModel& model = *result.model;
		const int h1 = model.component({ f.a1, f.light.inner });
		const int h2 = model.component({ f.a2, f.light.inner });
		TEST_ASSERT(h1 >= 0 && h2 >= 0 && h1 != h2);
		TEST_ASSERT(model.component({ f.a1, f.light.p }) < 0 && model.component({ f.a2, f.light.n }) < 0);
		const Id x1 = model.components[std::size_t(std::max(h1, 0))].pins.front();
		TEST_ASSERT(model.node({ f.a1, f.light.inner }, x1) != model.node({ f.a2, f.light.inner }, x1));
		const Id lampDevice = f.project.definition(f.light.id)->instance(f.light.inner)->device();
		const int d1 = model.device({ f.a1 }, lampDevice);
		const int d2 = model.device({ f.a2 }, lampDevice);
		TEST_ASSERT(d1 >= 0 && d2 >= 0 && d1 != d2);
		TEST_COMPARE(model.components[std::size_t(std::max(h1, 0))].device, d1);
		const Id firstWire = f.project.definition(f.light.id)->sheets().front().wires().front().id();
		TEST_ASSERT(model.segment({ f.a1 }, firstWire, 0) >= 0 && model.segment({ f.a1 }, firstWire, 0) != model.segment({ f.a2 }, firstWire, 0));
	}

	// For both instance paths the port's inner point shares the node of the outer pin, so the potentials are equal:
	// the supply's voltage in A1, nothing in the unfed A2.
	TEST_FUNCTION(innerPotentialEqualsOuter)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCompileTestHelpers;

		const TwoLights f = twoLights();
		const CompileResult result = compile(f.project, f.project.root);
		if (!result.model)
		{
			TEST_ASSERT_M(false, CompileTestHelpers::codes(result));
			return;
		}
		const RuntimeModel& model = *result.model;
		TEST_COMPARE(model.aliases.size(), std::size_t(4));	// two ports in two instances
		Simulation simulation(result.model);
		simulation.advance(0.002);
		const std::vector<NetworkSolver::Value>& potentials = simulation.frame()->electrical->nodes;
		const Definition& root = *f.project.definition(f.project.root);
		for (const Id placed : { f.a1, f.a2 })
			for (const auto& [port, inner] : { std::make_pair(f.light.p, QPoint(2, 8)), std::make_pair(f.light.n, QPoint(2, 12)) })
			{
				const int outerNode = nodeAt(model, {}, f.rootSheet, outerPin(f.project, *root.instance(placed), port));
				const int innerNode = nodeAt(model, { placed }, f.light.sheet, inner);
				TEST_ASSERT(outerNode >= 0 && innerNode == outerNode);
				if (innerNode < 0 || std::size_t(innerNode) >= potentials.size())
					continue;
				TEST_ASSERT(model.nodes[std::size_t(innerNode)].block.empty());	// the node is the outer point
			}
		const auto potential = [&](const InstancePath& block, Id sheet, QPoint point)
		{
			const int node = nodeAt(model, block, sheet, point);
			return node >= 0 && std::size_t(node) < potentials.size() ? potentials[std::size_t(node)].dc : std::nan("");
		};
		const double fed = potential({ f.a1 }, f.light.sheet, QPoint(2, 8)) - potential({ f.a1 }, f.light.sheet, QPoint(2, 12));
		const double outer = potential({}, f.rootSheet, QPoint(2, 8)) - potential({}, f.rootSheet, QPoint(2, 12));
		TEST_ASSERT_M(fed > 1 && std::abs(fed - outer) < 0.5, std::to_string(fed) + " vs " + std::to_string(outer));	// only the wires between
		TEST_COMPARE_F(potential({ f.a2 }, f.light.sheet, QPoint(2, 8)), potential({}, f.rootSheet, outerPin(f.project, *root.instance(f.a2), f.light.p)), 1e-12);
	}

	// Root -> A1 (Outer) -> B1 (Middle) -> C1 (Light): the lamp is on and the innermost port is the root's node.
	TEST_FUNCTION(threeLevels)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCompileTestHelpers;

		Project project = parts();
		const Block light = addLight(project);
		const Block middle = addWrapper(project, "Middle", light, QStringLiteral("C1"));
		const Block outer = addWrapper(project, "Outer", middle, QStringLiteral("B1"));
		Root root = rootWithSupply();
		const Id a1 = place(project, root.definition, root.sheet, outer, QPoint(10, 10), QStringLiteral("A1"), true);
		install(project, root);

		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model && result.diagnostics.empty(), CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		const RuntimeModel& model = *result.model;
		TEST_COMPARE(model.components.size(), std::size_t(2));
		TEST_COMPARE(model.aliases.size(), std::size_t(6));
		const InstancePath innermost = { a1, outer.inner, middle.inner };
		TEST_ASSERT(model.component({ a1, outer.inner, middle.inner, light.inner }) >= 0);
		// Each port's inner point shares the node of the pin one level up (the wrappers wire their ports to that pin).
		const int rootPin = nodeAt(model, {}, root.sheet, outerPin(project, *project.definition(project.root)->instance(a1), outer.p));
		TEST_ASSERT(rootPin >= 0 && nodeAt(model, { a1 }, outer.sheet, QPoint(2, 8)) == rootPin);
		const int middlePin = nodeAt(model, { a1, outer.inner }, middle.sheet, outerPin(project, *project.definition(middle.id)->instance(middle.inner), light.p));
		TEST_ASSERT(middlePin >= 0 && middlePin != rootPin && nodeAt(model, innermost, light.sheet, QPoint(2, 8)) == middlePin);

		Simulation simulation(result.model);
		simulation.advance(0.002);
		TEST_ASSERT(flag(simulation, project, project.root, "A1/B1/C1/H1.on"));
	}

	// A block that places itself is still refused, ports or not.
	TEST_FUNCTION(recursionRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCompileTestHelpers;

		Project project = parts();
		Block self;
		Definition definition = withPorts("Self", self);
		definition.addInstance(self.sheet, ModelTestHelpers::instanceOf(self.id, 10, 10));
		project.addDefinition(definition);
		Root root = rootWithSupply();
		place(project, root.definition, root.sheet, self, QPoint(10, 10), QStringLiteral("A1"), true);
		install(project, root);

		const CompileResult result = compile(project, project.root);
		TEST_ASSERT(!result.model);
		TEST_COMPARE(CompileTestHelpers::count(result, "compile.recursiveDefinition"), 1);
	}

	// A block compiled as the root: its ports are open ends, which is no error.
	TEST_FUNCTION(standaloneWithOpenPorts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCompileTestHelpers;

		const TwoLights f = twoLights();
		const CompileResult result = compile(f.project, f.light.id);
		TEST_ASSERT_M(result.model && !compileErrors(result), CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		TEST_COMPARE(result.model->components.size(), std::size_t(1));
		TEST_ASSERT(result.model->aliases.empty());
		TEST_ASSERT(result.model->component({ f.light.inner }) == 0);
		Simulation simulation(result.model);
		simulation.advance(0.002);
		TEST_ASSERT(!flag(simulation, f.project, f.light.id, "H1.on"));

		// A port with no wire inside: open on both sides, an unconnected pin, still no compile error.
		Project open = f.project;
		Definition& light = *open.definition(f.light.id);
		light.addInstance(f.light.sheet, BlockInterfaceTestHelpers::port("port_in", 0, 20, QStringLiteral("SPARE")));
		const CompileResult spare = compile(open, f.light.id);
		TEST_ASSERT_M(spare.model && !compileErrors(spare) && CompileTestHelpers::count(spare, "erc.unconnectedPin") == 1, CompileTestHelpers::codes(spare));
		const CompileResult placed = compile(open, open.root);
		TEST_ASSERT_M(placed.model && !compileErrors(placed), CompileTestHelpers::codes(placed));
	}

	// sim.start {root} simulates a block standalone; signal notations start at it. Unknown ids and parts are refused.
	TEST_FUNCTION(simStartWithRoot)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCompileTestHelpers;

		const TwoLights f = twoLights();
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		context.project = f.project;
		context.block = f.project.root;
		const auto code = [](const CommandResult& result) { return result.diagnostics.empty() ? QString() : result.diagnostics.front().code; };

		TEST_COMPARE(code(registry.run(QStringLiteral("sim.start"), context, { { "root", "no-such-id" } })), QString("edit.unknownDefinition"));
		TEST_COMPARE(code(registry.run(QStringLiteral("sim.start"), context, { { "root", QUuid::createUuid().toString(QUuid::WithoutBraces) } })),
					 QString("edit.unknownDefinition"));
		TEST_COMPARE(code(registry.run(QStringLiteral("sim.start"), context, { { "root", LibraryTestHelpers::stableId("lamp").toString(QUuid::WithoutBraces) } })),
					 QString("edit.notBlock"));
		TEST_ASSERT(!context.simulating());

		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context, { { "root", f.light.id.toString(QUuid::WithoutBraces) } }).ok);
		TEST_ASSERT(context.simulating() && context.simulationRoot == f.light.id);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.002 } }).ok);
		const CommandResult standalone = registry.run(QStringLiteral("query.signal"), context, { { "signal", "H1.on" } });
		TEST_ASSERT_M(standalone.ok && standalone.data == QVariant(false), code(standalone).toStdString());
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
		TEST_ASSERT(context.simulationRoot.isNull());

		// Without `root`: the project root.
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(context.simulationRoot == f.project.root);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.002 } }).ok);
		const CommandResult nested = registry.run(QStringLiteral("query.signal"), context, { { "signal", "A1/H1.on" } });
		TEST_ASSERT_M(nested.ok && nested.data == QVariant(true), code(nested).toStdString());
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
	}

	// Compiled twice, and after a save and load: the same nodes, aliases, components and signals in the same order.
	TEST_FUNCTION(deterministicNumbering)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCompileTestHelpers;

		const Project project = LibraryTestHelpers::segmented(twoLights().project);	// wires as the loader gives them (T-129)
		const std::string first = dump(compile(project, project.root));
		TEST_ASSERT(first.find("alias") != std::string::npos && first.find("component") != std::string::npos);
		TEST_ASSERT(dump(compile(project, project.root)) == first);
		Project reloaded;
		Diagnostic error;
		TEST_ASSERT_M(readProject(writeProject(project), reloaded, error), LibraryTestHelpers::describe(error));
		TEST_ASSERT(dump(compile(reloaded, reloaded.root)) == first);
	}
};

TEST_INSTANTIATE(TST_blockCompile);
