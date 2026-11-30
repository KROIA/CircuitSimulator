// @file TST_compile.h
// @brief Tests of the compile step: examples, nodes and wire segments, compile errors, ERC findings, hierarchy, determinism.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"
#include "tests/TST_model.h"
#include <sstream>

namespace CompileTestHelpers
{
	using namespace CircuitSimulator;

	inline int count(const CompileResult& result, const char* code)
	{
		return int(std::count_if(result.diagnostics.begin(), result.diagnostics.end(), [code](const Diagnostic& d) { return d.code == code; }));
	}

	// The first finding; an empty one when there is none.
	inline Diagnostic first(const CompileResult& result)
	{
		return result.diagnostics.empty() ? Diagnostic() : result.diagnostics.front();
	}

	inline std::string codes(const CompileResult& result)
	{
		std::string text;
		for (const Diagnostic& d : result.diagnostics)
			text += d.code.toStdString() + " ";
		return text;
	}

	inline std::string text(const InstancePath& path)
	{
		std::string out;
		for (Id id : path)
			out += std::to_string(id) + "/";
		return out;
	}

	// Everything compile numbers, as text: equal text means the same model and numbering.
	inline std::string dump(const CompileResult& result)
	{
		std::ostringstream out;
		for (const Diagnostic& d : result.diagnostics)
			out << "diagnostic " << d.code.toStdString() << " " << d.arguments.join(',').toStdString() << "\n";
		if (!result.model)
			return out.str();
		const RuntimeModel& model = *result.model;
		for (const RuntimeModel::Node& node : model.nodes)
			out << "node " << text(node.block) << " " << node.sheet << " " << node.point.x() << "," << node.point.y() << "\n";
		for (const RuntimeModel::WireSegment& s : model.segments)
			out << "segment " << text(s.block) << " " << s.wire << "." << s.segment << " " << s.a << "-" << s.b << "\n";
		for (const RuntimeModel::RuntimeDevice& device : model.devices)
			out << "device " << text(device.block) << " " << device.device << " " << device.tag.toStdString() << "\n";
		for (const RuntimeModel::Component& c : model.components)
		{
			out << "component " << text(c.path) << " " << c.definition.toString().toStdString() << " " << c.behaviour.toStdString()
				<< " device " << c.device << " parameters " << c.parameters.size() << " actions " << c.actions.size() << " nodes";
			for (std::size_t k = 0; k < c.pins.size(); ++k)
				out << " " << c.pins[k] << ":" << c.nodes[k];
			out << "\n";
		}
		for (const SignalRef& ref : model.signalTable)
			out << "signal " << text(ref.path) << " " << int(ref.kind) << " " << ref.device << " " << ref.instance << " " << ref.name.toStdString() << "\n";
		return out.str();
	}
}

class TST_compile : public UnitTest::Test
{
	TEST_CLASS(TST_compile)
public:
	TST_compile()
		: Test("TST_compile")
	{
		ADD_TEST(TST_compile::examplesCompile);
		ADD_TEST(TST_compile::nodesAndSegments);
		ADD_TEST(TST_compile::compileErrors);
		ADD_TEST(TST_compile::ercFindings);
		ADD_TEST(TST_compile::hierarchy);
		ADD_TEST(TST_compile::deterministic);
	}

private:
	TEST_FUNCTION(examplesCompile)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CompileTestHelpers;
		using namespace LibraryTestHelpers;

		// The only finding: the web app's star-delta example draws the N rail to x = 24, where nothing is attached; it
		// is kept on purpose (I-009) and the finding names the rail's net by the mains terminal.
		struct Example
		{
			QString path;
			std::size_t parts;
			std::string findings;
		};
		// The shipped star-delta example adds Q0 and its aux contact (T-195); the T-195 demos, the M6 logic-controlled
		// contactor (T-208) and the logic examples (T-209) have no findings.
		for (const Example& example : { Example{ kLatchPath, 11, "" }, Example{ kStarDeltaPath, 17, "erc.danglingWireEnd 24,12,X1:N " },
										Example{ kStarDeltaExamplePath, 19, "erc.danglingWireEnd 24,12,X1:N " },
										Example{ QStringLiteral(":/examples/protection.csim"), 22, "" },
										Example{ QStringLiteral(":/examples/measurement.csim"), 17, "" },
										Example{ QStringLiteral(":/examples/timing.csim"), 13, "" },
										Example{ QStringLiteral(":/examples/logic-contactor.csim"), 17, "" },
										Example{ QStringLiteral(":/examples/logic-gates.csim"), 14, "" },
										Example{ QStringLiteral(":/examples/logic-counter.csim"), 9, "" },
										Example{ QStringLiteral(":/examples/logic-stardelta.csim"), 26, "" },
										Example{ QStringLiteral(":/examples/logic-traffic.csim"), 14, "" } })
		{
			const Project project = loadOrEmpty(example.path);
			const CompileResult result = compile(project, project.root);
			std::string findings;
			for (const Diagnostic& d : result.diagnostics)
				findings += d.code.toStdString() + " " + d.arguments.join(',').toStdString() + " ";
			TEST_ASSERT_M(result.model && findings == example.findings, example.path.toStdString() + ": " + findings);
			if (!result.model)
				continue;
			TEST_COMPARE(result.model->components.size(), example.parts);
			bool pinsHaveNodes = true;
			for (const RuntimeModel::Component& component : result.model->components)
				for (int node : component.nodes)
					pinsHaveNodes = pinsHaveNodes && node >= 0 && node < int(result.model->nodes.size());
			TEST_ASSERT(pinsHaveNodes);
		}
	}

	// G1 feeds H1 and H2; each rail is one wire that passes H1's pin (T-junction), so it splits into two segments.
	TEST_FUNCTION(nodesAndSegments)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CompileTestHelpers;
		using namespace LibraryTestHelpers;
		using Kind = SignalRef::Kind;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project project = buildCircuit(library, { { "supply", 2, 10, "G1" }, { "lamp", 8, 10, "H1" }, { "lamp", 12, 10, "H2" } },
											 { { 2, 8, 12, 8 }, { 2, 12, 12, 12 } });
		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model && result.diagnostics.empty(), codes(result));
		if (!result.model)
			return;
		const RuntimeModel& model = *result.model;
		const Sheet& sheet = project.definition(project.root)->sheets().front();
		const Id g1 = sheet.instances()[0].id();
		const Id h1 = sheet.instances()[1].id();
		const Id h2 = sheet.instances()[2].id();
		const Id top = sheet.wires()[0].id();
		const Id bottom = sheet.wires()[1].id();
		const std::vector<Id>& supplyPins = model.components[0].pins;
		const std::vector<Id>& lampPins = model.components[1].pins;

		// One node per grid point, numbered in point order.
		TEST_COMPARE(model.nodes.size(), std::size_t(6));
		const std::vector<QPoint> points = { { 2, 8 }, { 2, 12 }, { 8, 8 }, { 8, 12 }, { 12, 8 }, { 12, 12 } };
		for (std::size_t n = 0; n < points.size() && n < model.nodes.size(); ++n)
			TEST_ASSERT(model.nodes[n].point == points[n] && model.nodes[n].block.empty());

		// Pin -> node.
		TEST_COMPARE(model.node({ g1 }, supplyPins[0]), 0);
		TEST_COMPARE(model.node({ g1 }, supplyPins[1]), 1);
		TEST_COMPARE(model.node({ h1 }, lampPins[0]), 2);
		TEST_COMPARE(model.node({ h1 }, lampPins[1]), 3);
		TEST_COMPARE(model.node({ h2 }, lampPins[0]), 4);
		TEST_COMPARE(model.node({ h2 }, lampPins[1]), 5);
		TEST_COMPARE(model.node({ h2 }, 999), -1);
		TEST_COMPARE(model.node({ 999 }, lampPins[0]), -1);

		// Wire segment -> element: two per rail, split at H1.
		TEST_COMPARE(model.segments.size(), std::size_t(4));
		const int first = model.segment({}, top, 0);
		const int second = model.segment({}, top, 1);
		TEST_ASSERT(first >= 0 && second >= 0 && model.segment({}, top, 2) == -1 && model.segment({}, bottom, 1) >= 0);
		if (first < 0 || second < 0)
			return;
		const RuntimeModel::WireSegment& a = model.segments[std::size_t(first)];
		const RuntimeModel::WireSegment& b = model.segments[std::size_t(second)];
		TEST_ASSERT(a.a == 0 && a.b == 2 && a.from == QPoint(2, 8) && a.to == QPoint(8, 8));
		TEST_ASSERT(b.a == 2 && b.b == 4 && b.from == QPoint(8, 8) && b.to == QPoint(12, 8));

		// Devices and the signal table.
		TEST_COMPARE(model.devices.size(), std::size_t(3));
		const int h1Device = model.components[1].device;
		TEST_ASSERT(h1Device >= 0 && model.devices[std::size_t(h1Device)].tag == "H1");
		auto ref = [](Kind kind, Id device, Id instance, const QString& name)
		{
			SignalRef r;
			r.kind = kind;
			r.device = device;
			r.instance = instance;
			r.name = name;
			return r;
		};
		TEST_ASSERT(model.signal(ref(Kind::Signal, 0, h1, Keys::kOn)) >= 0);
		TEST_ASSERT(model.signal(ref(Kind::Signal, 0, g1, Keys::kTripped)) >= 0);
		TEST_ASSERT(model.signal(ref(Kind::Signal, 0, g1, Keys::kReset)) >= 0);	// action value
		TEST_ASSERT(model.signal(ref(Kind::Command, model.devices[std::size_t(h1Device)].device, 0, Keys::kActuated)) >= 0);
		TEST_COMPARE(model.signal(ref(Kind::Signal, 0, h1, Keys::kClosed)), -1);
		TEST_COMPARE(model.signalTable.size(), std::size_t(2 + 2 + 2 + 3));	// G1 tripped, reset; H1, H2 on, warning; 3 commands
	}

	TEST_FUNCTION(compileErrors)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CompileTestHelpers;
		using namespace LibraryTestHelpers;
		using namespace ModelTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);

		// Missing definition: the instance is a placeholder.
		const Project missing = buildCircuit(library, { { "lamp", 8, 10, "H1" }, { "nothing", 20, 10, "" } }, { { 8, 8, 8, 12 } });
		CompileResult result = compile(missing, missing.root);
		TEST_ASSERT_M(!result.model && count(result, "compile.missingDefinition") == 1 && result.diagnostics.size() == 1, codes(result));
		const Diagnostic placeholder = first(result);
		TEST_ASSERT(placeholder.source == Diagnostic::Source::Compile && placeholder.severity == Diagnostic::Severity::Error);
		TEST_ASSERT(placeholder.locations.size() == 1 && placeholder.locations[0].definition == missing.root
					&& placeholder.locations[0].element == missing.definition(missing.root)->sheets().front().instances()[1].id());

		// Missing root.
		result = compile(missing, QUuid::createUuid());
		TEST_ASSERT_M(!result.model && count(result, "compile.missingDefinition") == 1, codes(result));

		// Unknown behaviour.
		Project unknown = buildCircuit(library, { { "lamp", 8, 10, "H1" } }, { { 8, 8, 8, 12 } });
		const QUuid bogus = addPart(unknown, "Bogus", {}, {});
		Definition& root = *unknown.definition(unknown.root);
		const Id bogusInstance = root.addInstance(root.sheets().front().id(), instanceOf(bogus, 20, 10));
		result = compile(unknown, unknown.root);
		TEST_ASSERT_M(!result.model && count(result, "compile.unknownBehaviour") == 1 && result.diagnostics.size() == 1, codes(result));
		TEST_ASSERT(first(result).arguments == QStringList{ "Bogus" } && first(result).locations.size() == 2
					&& first(result).locations[0].element == bogusInstance && first(result).locations[1].definition == bogus);

		// A block that contains itself (the file loader does not refuse it): an error, not an endless walk.
		Project recursive;
		Definition block(Definition::Kind::Block);
		block.addInstance(block.addSheet("Main"), instanceOf(block.id(), 0, 0));
		recursive.addDefinition(block);
		result = compile(recursive, block.id());
		TEST_ASSERT_M(!result.model && count(result, "compile.recursiveDefinition") == 1, codes(result));
	}

	TEST_FUNCTION(ercFindings)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CompileTestHelpers;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		auto compiled = [&library](const std::vector<PartAt>& parts, const std::vector<WireAt>& wires)
		{
			const Project project = buildCircuit(library, parts, wires);
			return compile(project, project.root);
		};

		// Unconnected pins: one finding per pin, located at the instance and the part's pin. ERC does not block.
		CompileResult result = compiled({ { "lamp", 8, 10, "H1" } }, {});
		TEST_ASSERT_M(result.model && count(result, "erc.unconnectedPin") == 2 && result.diagnostics.size() == 2, codes(result));
		const Diagnostic pin = first(result);
		TEST_ASSERT(pin.source == Diagnostic::Source::Erc && pin.severity == Diagnostic::Severity::Warning && pin.locations.size() == 2
					&& pin.arguments == QStringList{ "X1" });

		// Dangling wire end: a stub from a T-junction on the top rail; its junction end is connected. The third
		// argument names the net by a pin on it, a source's first (I-009).
		const std::vector<PartAt> lampOnSupply = { { "supply", 2, 10, "G1" }, { "lamp", 8, 10, "H1" } };
		result = compiled(lampOnSupply, { { 2, 8, 8, 8 }, { 2, 12, 8, 12 }, { 5, 8, 5, 4 } });
		TEST_ASSERT_M(result.model && count(result, "erc.danglingWireEnd") == 1 && result.diagnostics.size() == 1, codes(result));
		TEST_ASSERT_M(first(result).arguments == (QStringList{ "5", "4", "G1:L+" }), first(result).arguments.join(',').toStdString());
		TEST_COMPARE(result.model ? result.model->segments.size() : 0, std::size_t(4));
		// A wire that reaches no pin: both ends dangle, the net has no name.
		result = compiled(lampOnSupply, { { 2, 8, 8, 8 }, { 2, 12, 8, 12 }, { 20, 20, 24, 20 } });
		TEST_ASSERT_M(result.model && count(result, "erc.danglingWireEnd") == 2 && result.diagnostics.size() == 2, codes(result));
		TEST_ASSERT(first(result).arguments == (QStringList{ "20", "20", "" }));

		// Required action without source: an aux contact bound to no device; ERC error that does not block.
		const std::vector<WireAt> contactWires = { { 2, 8, 8, 8 }, { 2, 12, 8, 12 } };
		result = compiled({ { "supply", 2, 10, "G1" }, { "no", 8, 10, "" } }, contactWires);
		TEST_ASSERT_M(result.model && count(result, "erc.requiredActionWithoutSource") == 1 && result.diagnostics.size() == 1, codes(result));
		TEST_ASSERT(first(result).severity == Diagnostic::Severity::Error && first(result).arguments == QStringList{ Keys::kSwitch });

		// Device with followers but no driver: K1 has a contact and no coil.
		result = compiled({ { "supply", 2, 10, "G1" }, { "no", 8, 10, "K1" } }, contactWires);
		TEST_ASSERT_M(result.model && count(result, "erc.deviceWithoutDriver") == 1 && result.diagnostics.size() == 1, codes(result));
		TEST_ASSERT(first(result).arguments == QStringList{ "K1" });

		// With its coil, K1 has a driver.
		result = compiled({ { "supply", 2, 10, "G1" }, { "no", 8, 10, "K1" }, { "coil", 14, 10, "K1" } },
						  { { 2, 8, 14, 8 }, { 2, 12, 14, 12 } });
		TEST_ASSERT_M(result.model && result.diagnostics.empty(), codes(result));

		// Rule 10: two coils on one device are several drivers, located at the device and both coils. Their A1 and A2
		// also collide (erc.terminalCollision, T-108); neither has a contact (erc.coilWithoutContacts, info).
		const std::vector<WireAt> twoCoilWires = { { 2, 8, 20, 8 }, { 2, 12, 20, 12 } };
		result = compiled({ { "supply", 2, 10, "G1" }, { "coil", 14, 10, "K1" }, { "coil", 20, 10, "K1" } }, twoCoilWires);
		TEST_ASSERT_M(result.model && count(result, "erc.multipleDrivers") == 1 && count(result, "erc.terminalCollision") == 2
						  && count(result, "erc.coilWithoutContacts") == 1 && result.diagnostics.size() == 4,
					  codes(result));
		TEST_ASSERT(first(result).severity == Diagnostic::Severity::Error && first(result).arguments == QStringList{ "K1" }
					&& first(result).locations.size() == 3);

		// Rule 10 with D-037: K1 and k1 are the same tag, an error at both devices.
		result = compiled({ { "supply", 2, 10, "G1" }, { "coil", 14, 10, "K1" }, { "coil", 20, 10, "k1" } }, twoCoilWires);
		TEST_ASSERT_M(result.model && count(result, "erc.duplicateTag") == 1 && count(result, "erc.coilWithoutContacts") == 2 && result.diagnostics.size() == 3,
					  codes(result));
		TEST_ASSERT(first(result).severity == Diagnostic::Severity::Error && first(result).arguments == QStringList{ "K1" }
					&& first(result).locations.size() == 2 && first(result).locations[0].element != first(result).locations[1].element);
	}

	// The walk is written for the hierarchy: two instances of one block get their own components and nodes.
	TEST_FUNCTION(hierarchy)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CompileTestHelpers;
		using namespace LibraryTestHelpers;
		using namespace ModelTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		Project project = buildCircuit(library, { { "lamp", 0, 0, "H1" } }, { { 0, -2, 4, -2 }, { 4, -2, 4, 2 }, { 4, 2, 0, 2 } });
		const QUuid inner = project.root;
		const Definition& block = *project.definition(inner);
		const Id lamp = block.sheets().front().instances().front().id();
		const Id firstWire = block.sheets().front().wires().front().id();

		Definition root(Definition::Kind::Block);
		const Id sheet = root.addSheet("Main");
		const Id a1 = root.addInstance(sheet, instanceOf(inner, 0, 0));
		const Id a2 = root.addInstance(sheet, instanceOf(inner, 10, 0));
		project.addDefinition(root);
		project.root = root.id();

		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model && result.diagnostics.empty(), codes(result));
		if (!result.model)
			return;
		const RuntimeModel& model = *result.model;
		TEST_COMPARE(model.components.size(), std::size_t(2));
		TEST_COMPARE(model.component({ a1, lamp }), 0);
		TEST_COMPARE(model.component({ a2, lamp }), 1);
		TEST_COMPARE(model.nodes.size(), std::size_t(8));	// 4 corners per instance
		const std::vector<Id>& pins = model.components[0].pins;
		TEST_ASSERT(model.node({ a1, lamp }, pins[0]) >= 0 && model.node({ a1, lamp }, pins[0]) != model.node({ a2, lamp }, pins[0]));
		TEST_ASSERT(model.nodes[std::size_t(model.node({ a2, lamp }, pins[0]))].block == InstancePath{ a2 });
		const int s1 = model.segment({ a1 }, firstWire, 0);
		const int s2 = model.segment({ a2 }, firstWire, 0);
		TEST_ASSERT(s1 >= 0 && s2 >= 0 && s1 != s2);
		TEST_ASSERT(!model.devices.empty() && model.device({ a1 }, model.devices.front().device) == 0 && model.device({ a2 }, model.devices.front().device) == 1);
	}

	// The same document gives the same model and numbering: compiled twice, and after a save and load.
	TEST_FUNCTION(deterministic)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CompileTestHelpers;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const Project& example : { starDelta(library), loadOrEmpty(kLatchPath) })
		{
			const std::string first = dump(compile(example, example.root));
			TEST_ASSERT(first.find("component") != std::string::npos);
			TEST_ASSERT(dump(compile(example, example.root)) == first);
			Project reloaded;
			Diagnostic error;
			TEST_ASSERT_M(readProject(writeProject(example), reloaded, error), describe(error));
			TEST_ASSERT(dump(compile(reloaded, reloaded.root)) == first);
		}
		TEST_ASSERT(dump(compile(starDelta(asInExamples(library, kStarDeltaPath)), stableId("example:stardelta")))
					== dump(compile(loadOrEmpty(kStarDeltaPath), stableId("example:stardelta"))));
	}
};

TEST_INSTANTIATE(TST_compile);
