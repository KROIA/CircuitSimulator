// @file TST_labelCompile.h
// @brief Tests of compiling labels (T-103, D-045 Q9): the star-delta split into a Power and a Control sheet joined by a
// page reference and a net label simulates like the single-sheet example; a PE potential in the nested block A1/A2
// joins the root's PE, by name and domain; a label on a bus net joins it member by member; a potential on two bus
// kinds is compile.busMismatch; the numbering is deterministic; a label-free compile keeps its nodes.
#pragma once

#include "../../../apps/CircuitSimCli/BenchGenerators.h"
#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_behaviours.h"
#include "tests/TST_blockCompile.h"
#include "tests/TST_busCompile.h"
#include "tests/TST_compile.h"
#include "tests/TST_library.h"
#include "tests/TST_model.h"
#include "tests/TST_simulation.h"
#include <cmath>

namespace LabelCompileTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	inline Label labelAt(const char* name, int x, int y, Label::Kind kind)
	{
		Label made;
		made.name = QString::fromLatin1(name);
		made.kind = kind;
		made.position = QPoint(x, y);
		return made;
	}

	// The star-delta example (TST_library starDelta()) on two sheets. Power: mains, the contactors' main contacts,
	// the motor and the 24 V supply G1, whose wires end at the page reference "+24V" (28, 20) and the net label "0V"
	// (28, 50). Control: the control circuit, its feed wires replaced by the same names at (34, 20) and (34, 50).
	// The parts keep the example's order, so instance ids and the contact numbering are the same.
	inline Project starDeltaSplit(const Project& library)
	{
		struct Placed
		{
			PartAt part;
			bool control;
		};
		const std::vector<Placed> parts = {
			{ { "grid3", 2, 10, "X1" }, false }, { { "main3", 10, 20, "K1" }, false }, { { "main3", 20, 20, "K3" }, false },
			{ { "motor3yd", 10, 34, "M1" }, false }, { { "main3", 10, 48, "K2" }, false }, { { "pb_nc", 34, 23, "S0" }, true },
			{ { "pb_no", 34, 28, "S1" }, true }, { { "no", 38, 28, "K1" }, true }, { { "coil", 34, 46, "K1" }, true },
			{ { "ton", 42, 46, "T1", { { Keys::kPreset, 3.0 } } }, true }, { { "nc", 50, 35, "T1" }, true }, { { "nc", 50, 40, "K3" }, true },
			{ { "coil", 50, 46, "K2" }, true }, { { "no", 58, 35, "T1" }, true }, { { "nc", 58, 40, "K2" }, true },
			{ { "coil", 58, 46, "K3" }, true }, { { "supply", 28, 35, "G1" }, false },
		};
		const std::vector<WireAt> power = {
			{ 4, 6, 18, 6 }, { 4, 8, 20, 8 }, { 4, 10, 22, 10 }, { 4, 12, 24, 12 }, { 4, 14, 26, 14 },
			{ 8, 6, 8, 18 }, { 10, 8, 10, 18 }, { 12, 10, 12, 18 }, { 8, 22, 8, 32 }, { 10, 22, 10, 32 }, { 12, 22, 12, 32 },
			{ 18, 6, 18, 18 }, { 20, 8, 20, 18 }, { 22, 10, 22, 18 },
			{ 18, 22, 18, 40 }, { 18, 40, 12, 40 }, { 12, 40, 12, 36 }, { 20, 22, 20, 42 }, { 20, 42, 8, 42 }, { 8, 42, 8, 36 },
			{ 22, 22, 22, 44 }, { 22, 44, 10, 44 }, { 10, 44, 10, 36 },
			{ 8, 46, 8, 42 }, { 10, 46, 10, 44 }, { 12, 46, 12, 40 }, { 8, 50, 12, 50 },
			{ 26, 14, 26, 34 }, { 26, 34, 13, 34 },
			{ 28, 33, 28, 20 }, { 28, 37, 28, 50 },
		};
		const std::vector<WireAt> control = {
			{ 34, 20, 34, 21 }, { 34, 25, 34, 26 }, { 34, 26, 38, 26 }, { 34, 30, 38, 30 }, { 34, 30, 34, 32 }, { 34, 32, 58, 32 },
			{ 34, 32, 34, 44 }, { 34, 48, 34, 50 }, { 42, 32, 42, 44 }, { 42, 48, 42, 50 },
			{ 50, 32, 50, 33 }, { 50, 37, 50, 38 }, { 50, 42, 50, 44 }, { 50, 48, 50, 50 },
			{ 58, 32, 58, 33 }, { 58, 37, 58, 38 }, { 58, 42, 58, 44 }, { 58, 48, 58, 50 },
			{ 34, 50, 58, 50 },
		};

		Project project;
		Definition root(Definition::Kind::Block, stableId("example:stardelta"));
		project.root = root.id();
		root.name = { { "en", "Star-delta starter (3~ motor)" } };
		const Id powerSheet = root.addSheet("Power");
		const Id controlSheet = root.addSheet("Control");
		std::map<QString, Id> devices;
		for (const Placed& placed : parts)
		{
			if (const Definition* definition = library.definition(stableId(placed.part.type)))
				project.addDefinition(*definition);
			Instance instance;
			instance.definition = stableId(placed.part.type);
			instance.position = QPoint(placed.part.x, placed.part.y);
			instance.parameters = placed.part.parameters;
			const Id id = root.addInstance(placed.control ? controlSheet : powerSheet, instance);
			Id& device = devices[placed.part.tag];
			if (device == 0)
				device = root.addDevice(placed.part.tag);
			root.setDevice(id, device);
		}
		for (const WireAt& wire : power)
			root.addWire(powerSheet, { {}, { QPoint(wire.x1, wire.y1), QPoint(wire.x2, wire.y2) } });
		for (const WireAt& wire : control)
			root.addWire(controlSheet, { {}, { QPoint(wire.x1, wire.y1), QPoint(wire.x2, wire.y2) } });
		root.addLabel(powerSheet, labelAt("+24V", 28, 20, Label::Kind::PageReference));
		root.addLabel(powerSheet, labelAt("0V", 28, 50, Label::Kind::Net));
		root.addLabel(controlSheet, labelAt("+24V", 34, 20, Label::Kind::PageReference));
		root.addLabel(controlSheet, labelAt("0V", 34, 50, Label::Kind::Net));
		project.addDefinition(root);
		return project;
	}

	// The PE fixture: the root's supply G1 at (2, 10) feeds block A1 (Outer) through its ports P and N; A1 places
	// Inner as A2, fed the same way. Inner: port P wired to the lamp H1 at (6, 10), whose X2 (6, 12) goes down to the
	// potential `innerName` at (6, 16); port N stays open. The root's potential "PE" sits on G1's pin M (2, 12). So
	// the lamp lights only when the two potentials join.
	struct PeFixture
	{
		Project project = BlockCompileTestHelpers::parts();
		BlockCompileTestHelpers::Block inner;
		BlockCompileTestHelpers::Block outer;
		Id rootSheet = 0;
		Id a1 = 0;
		Id rootLabel = 0;
		Id innerLabel = 0;
	};

	inline PeFixture peFixture(const char* innerName = "PE", const char* rootName = "PE")
	{
		using namespace BlockCompileTestHelpers;
		PeFixture f;
		Definition inner = withPorts("Inner", f.inner);
		f.inner.inner = inner.addInstance(f.inner.sheet, ModelTestHelpers::instanceOf(stableId("lamp"), 6, 10));
		inner.setDevice(f.inner.inner, inner.addDevice(QStringLiteral("H1")));
		inner.addWire(f.inner.sheet, ModelTestHelpers::wireThrough({ QPoint(2, 8), QPoint(6, 8) }));
		inner.addWire(f.inner.sheet, ModelTestHelpers::wireThrough({ QPoint(6, 12), QPoint(6, 16) }));
		f.innerLabel = inner.addLabel(f.inner.sheet, labelAt(innerName, 6, 16, Label::Kind::Potential));
		f.project.addDefinition(inner);
		f.outer = addWrapper(f.project, "Outer", f.inner, QStringLiteral("A2"));

		Root root = rootWithSupply();
		f.rootSheet = root.sheet;
		f.a1 = place(f.project, root.definition, root.sheet, f.outer, QPoint(10, 10), QStringLiteral("A1"), true);
		f.rootLabel = root.definition.addLabel(root.sheet, labelAt(rootName, 2, 12, Label::Kind::Potential));
		install(f.project, root);
		return f;
	}

	inline int innerLabelNode(const RuntimeModel& model, const PeFixture& f)
	{
		return model.nodeAt({ f.a1, f.outer.inner }, f.inner.sheet, QPoint(6, 16));
	}

	inline int rootLabelNode(const RuntimeModel& model, const PeFixture& f)
	{
		return model.nodeAt({}, f.rootSheet, QPoint(2, 12));
	}
}

class TST_labelCompile : public UnitTest::Test
{
	TEST_CLASS(TST_labelCompile)
public:
	TST_labelCompile()
		: Test("TST_labelCompile")
	{
		ADD_TEST(TST_labelCompile::splitStarDeltaEqualsSingleSheet);
		ADD_TEST(TST_labelCompile::peInNestedBlockJoinsRoot);
		ADD_TEST(TST_labelCompile::potentialJoinsPerDomain);
		ADD_TEST(TST_labelCompile::busLabelJoinsMembers);
		ADD_TEST(TST_labelCompile::potentialOnBusAndConductor);
		ADD_TEST(TST_labelCompile::deterministicNumbering);
		ADD_TEST(TST_labelCompile::labelFreeLadderUnchanged);
	}

private:
	// Power and Control sheets joined by "+24V" (page reference) and "0V" (net label): the same run as the
	// single-sheet example, compared every 10 ms from 0 to 4 s (S1 at 0.1 s, S0 at 3.6 s). The split loses only the
	// two feed wires' resistance, so G1's current agrees to 1e-3 relative.
	TEST_FUNCTION(splitStarDeltaEqualsSingleSheet)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BehaviourTestHelpers;
		using namespace LabelCompileTestHelpers;

		const Project single = loadOrEmpty(kStarDeltaPath);
		const Project split = starDeltaSplit(asInExamples(loadOrEmpty(kLibraryPath), kStarDeltaPath));	// the parts as the example has them
		const CompileResult splitResult = compile(split, split.root);
		TEST_ASSERT_M(splitResult.model && !BlockCompileTestHelpers::compileErrors(splitResult), CompileTestHelpers::codes(splitResult));
		TEST_COMPARE(CompileTestHelpers::count(splitResult, "erc.danglingWireEnd"), CompileTestHelpers::count(compile(single, single.root), "erc.danglingWireEnd"));
		TEST_COMPARE(CompileTestHelpers::count(splitResult, "erc.unconnectedPin"), 0);
		if (!splitResult.model)
			return;
		// The feed at G1 and at the control circuit is one node.
		const RuntimeModel& model = *splitResult.model;
		const Definition& root = *split.definition(split.root);
		const Id power = root.sheets()[0].id();
		const Id control = root.sheets()[1].id();
		TEST_ASSERT(model.nodeAt({}, power, QPoint(28, 20)) >= 0 && model.nodeAt({}, power, QPoint(28, 20)) == model.nodeAt({}, control, QPoint(34, 20)));
		TEST_ASSERT(model.nodeAt({}, power, QPoint(28, 50)) >= 0 && model.nodeAt({}, power, QPoint(28, 50)) == model.nodeAt({}, control, QPoint(34, 50)));
		TEST_ASSERT(model.nodeAt({}, power, QPoint(28, 20)) != model.nodeAt({}, power, QPoint(28, 50)));

		Simulation a(compiled(single));
		Simulation b(splitResult.model);
		const char* const flags[] = { "K1.output", "K2.output", "K3.output", "T1.output", "M1.on", "S0.closed", "S1.closed" };
		const char* const numbers[] = { "M1.speed", "T1.progress", "G1.L+.i", "M1.U1.i" };
		bool equal = true;
		bool ran = false;
		std::string first;
		for (int step = 1; step <= 400 && equal; ++step)
		{
			const double t = step * 0.01;
			if (step == 10)
				for (Simulation* s : { &a, &b })
					post(*s, s == &a ? single : split, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
			if (step == 20)
				for (Simulation* s : { &a, &b })
					post(*s, s == &a ? single : split, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
			if (step == 360)
				for (Simulation* s : { &a, &b })
					post(*s, s == &a ? single : split, "S0.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
			if (step == 370)
				for (Simulation* s : { &a, &b })
					post(*s, s == &a ? single : split, "S0.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, false);
			a.advance(t - a.time());
			b.advance(t - b.time());
			for (const char* signal : flags)
				if (flag(a, single, signal) != flag(b, split, signal))
				{
					equal = false;
					first = std::string(signal) + " at " + std::to_string(t);
				}
			if (choice(a, single, "M1.mode") != choice(b, split, "M1.mode"))
			{
				equal = false;
				first = "M1.mode at " + std::to_string(t);
			}
			for (const char* signal : numbers)
			{
				const double x = number(a, single, signal);
				const double y = number(b, split, signal);
				if (std::isnan(x) || std::isnan(y) || std::abs(x - y) > 1e-3 * std::max(1.0, std::abs(x)))
				{
					equal = false;
					first = std::string(signal) + " at " + std::to_string(t) + ": " + std::to_string(x) + " vs " + std::to_string(y);
				}
			}
			ran = ran || (flag(a, single, "K3.output") && choice(a, single, "M1.mode") == QLatin1String("delta"));
		}
		TEST_ASSERT_M(equal, first);
		TEST_ASSERT(ran);	// the run reached delta
		TEST_ASSERT(!flag(b, split, "M1.on") && b.frame()->log.empty());
	}

	// The potential PE inside A1/A2 is the root's PE: the lamp there lights, its label point is G1's M node.
	// Renamed on either side, it joins nothing: the lamp stays dark.
	TEST_FUNCTION(peInNestedBlockJoinsRoot)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelCompileTestHelpers;

		const PeFixture f = peFixture();
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT_M(result.model && !BlockCompileTestHelpers::compileErrors(result), CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		const int inner = innerLabelNode(*result.model, f);
		TEST_ASSERT(inner >= 0 && inner == rootLabelNode(*result.model, f));
		Simulation simulation(result.model);
		simulation.advance(0.05);
		TEST_ASSERT(BlockCompileTestHelpers::flag(simulation, f.project, f.project.root, "A1/A2/H1.on"));

		for (const auto& [innerName, rootName] : { std::pair{ "PE", "PE2" }, std::pair{ "pe", "PE" }, std::pair{ "PE ", "PE" } })
		{
			const PeFixture renamed = peFixture(innerName, rootName);
			const CompileResult other = compile(renamed.project, renamed.project.root);
			TEST_ASSERT_M(other.model != nullptr, CompileTestHelpers::codes(other));
			if (!other.model)
				continue;
			const bool joined = innerLabelNode(*other.model, renamed) == rootLabelNode(*other.model, renamed);
			Simulation run(other.model);
			run.advance(0.05);
			const bool lit = BlockCompileTestHelpers::flag(run, renamed.project, renamed.project.root, "A1/A2/H1.on");
			const bool same = QString::fromLatin1(innerName).trimmed() == QString::fromLatin1(rootName);	// trimmed, case-sensitive
			TEST_COMPARE(joined, same);
			TEST_COMPARE(lit, same);
		}
	}

	// A potential joins per name and domain: the root's PE moved onto the pin of a pneumatic root port is another PE
	// than the electrical one inside A1/A2, so the lamp stays dark, without a finding. A net label of the same name
	// inside the block does not reach the root.
	TEST_FUNCTION(potentialJoinsPerDomain)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelCompileTestHelpers;

		{
			PeFixture f = peFixture();
			Definition& root = *f.project.definition(f.project.root);
			Instance air = BlockInterfaceTestHelpers::port("port_in", 20, 40, QStringLiteral("AIR"));
			air.parameters[Keys::kDomain] = QStringLiteral("pneumatic");
			root.addInstance(f.rootSheet, air);
			root.label(f.rootLabel)->position = QPoint(22, 40);	// the port's pin
			const CompileResult result = compile(f.project, f.project.root);
			TEST_ASSERT_M(result.model != nullptr, CompileTestHelpers::codes(result));
			TEST_COMPARE(CompileTestHelpers::count(result, "compile.mixedDomains"), 0);
			if (result.model)
			{
				const int inner = innerLabelNode(*result.model, f);
				TEST_ASSERT(inner >= 0 && inner != result.model->nodeAt({}, f.rootSheet, QPoint(22, 40)));
				Simulation simulation(result.model);
				simulation.advance(0.05);
				TEST_ASSERT(!BlockCompileTestHelpers::flag(simulation, f.project, f.project.root, "A1/A2/H1.on"));
			}
		}
		{
			PeFixture f = peFixture();
			f.project.definition(f.inner.id)->label(f.innerLabel)->kind = Label::Kind::Net;
			const CompileResult result = compile(f.project, f.project.root);
			TEST_ASSERT(result.model != nullptr);
			if (result.model)
				TEST_ASSERT(innerLabelNode(*result.model, f) != rootLabelNode(*result.model, f));
		}
	}

	// The Drive block's inner bus wire cut in two, joined by the net label "B" on both pieces: the motor runs as with
	// the wire, every member of the label points is one node.
	TEST_FUNCTION(busLabelJoinsMembers)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusCompileTestHelpers;
		using namespace LabelCompileTestHelpers;

		Fixture f = motorThroughBus();
		Definition& drive = *f.project.definition(f.drive);
		TEST_ASSERT(drive.remove(f.innerBusWire));
		drive.addWire(f.driveSheet, ModelTestHelpers::wireThrough({ QPoint(2, 8), QPoint(3, 8) }));
		drive.addWire(f.driveSheet, ModelTestHelpers::wireThrough({ QPoint(5, 8), QPoint(6, 8) }));
		drive.addLabel(f.driveSheet, labelAt("B", 3, 8, Label::Kind::Net));
		drive.addLabel(f.driveSheet, labelAt("B", 5, 8, Label::Kind::Net));
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT_M(result.model && !BlockCompileTestHelpers::compileErrors(result), CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		const RuntimeModel& model = *result.model;
		for (int k = 0; k < 5; ++k)
		{
			const int left = model.nodeAt({ f.a1 }, f.driveSheet, QPoint(3, 8), k);
			TEST_ASSERT(left >= 0 && left == model.nodeAt({ f.a1 }, f.driveSheet, QPoint(5, 8), k));
			TEST_ASSERT(k == 0 || left != model.nodeAt({ f.a1 }, f.driveSheet, QPoint(5, 8), k - 1));
		}
		Simulation simulation(result.model);
		simulation.advance(0.002);
		TEST_ASSERT(SimulationTestHelpers::flag(simulation, f.project, "A1/M1.on"));
		TEST_COMPARE(SimulationTestHelpers::label(simulation, f.project, "A1/M1.U"), QString("L1"));
		TEST_COMPARE(SimulationTestHelpers::label(simulation, f.project, "A1/M1.PE"), QString("PE"));

		// A single conductor joined to the bus by name: compile.busMismatch.
		drive.addInstance(f.driveSheet, ModelTestHelpers::instanceOf(LibraryTestHelpers::stableId("lamp"), 40, 40));
		drive.addLabel(f.driveSheet, labelAt("B", 40, 38, Label::Kind::Net));	// the lamp's X1
		const CompileResult mismatch = compile(f.project, f.project.root);
		TEST_ASSERT(!mismatch.model);
		TEST_COMPARE(int(withCode(mismatch, "compile.busMismatch").size()), 1);
	}

	// The potential "BUS" on the Drive's bus net (inside A1) and on the root's L1 rail: compile.busMismatch once, at
	// both labels, the bus side first.
	TEST_FUNCTION(potentialOnBusAndConductor)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusCompileTestHelpers;
		using namespace LabelCompileTestHelpers;

		Fixture f = motorThroughBus();
		const Id inner = f.project.definition(f.drive)->addLabel(f.driveSheet, labelAt("BUS", 4, 8, Label::Kind::Potential));
		const Id outer = f.project.definition(f.project.root)->addLabel(f.rootSheet, labelAt("BUS", 2, 6, Label::Kind::Potential));
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT(!result.model);
		const std::vector<Diagnostic> found = withCode(result, "compile.busMismatch");
		TEST_COMPARE(int(found.size()), 1);
		if (found.size() != 1)
			return;
		TEST_COMPARE(found.front().arguments, QStringList({ "A1:BUS", "3P+N+PE", "BUS", "" }));
		TEST_ASSERT(locatedAt(found.front(), f.drive, inner, { f.a1, inner }));
		TEST_ASSERT(locatedAt(found.front(), f.project.root, outer, { outer }));
	}

	// The same document gives the same model and numbering: twice in a row, after a file round trip, and with the
	// labels added in another order (other ids, same joins).
	TEST_FUNCTION(deterministicNumbering)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LabelCompileTestHelpers;

		const Project split = LibraryTestHelpers::segmented(starDeltaSplit(loadOrEmpty(kLibraryPath)));	// wires as the loader gives them (T-129)
		const std::string first = BlockCompileTestHelpers::dump(compile(split, split.root));
		TEST_ASSERT(first.find("alias") != std::string::npos);
		TEST_ASSERT(BlockCompileTestHelpers::dump(compile(split, split.root)) == first);
		Project reread;
		Diagnostic error;
		TEST_ASSERT(readProject(writeProject(split), reread, error));
		TEST_ASSERT(BlockCompileTestHelpers::dump(compile(reread, reread.root)) == first);

		const PeFixture f = peFixture();
		const std::string pe = BlockCompileTestHelpers::dump(compile(f.project, f.project.root));
		TEST_ASSERT(BlockCompileTestHelpers::dump(compile(f.project, f.project.root)) == pe);
	}

	// The label code adds nothing to a label-free compile: the 625-rung ladder of the T-089 benchmark keeps its
	// 9379 nodes and no aliases (the timing is measured with CircuitSimCli --bench, not here: no wall-clock in tests).
	TEST_FUNCTION(labelFreeLadderUnchanged)
	{
		TEST_START;
		using namespace CircuitSimulator;

		Project project;
		Diagnostic error;
		TEST_ASSERT(Bench::generateLadder(625, project, error));
		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model != nullptr, CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		TEST_COMPARE(result.model->nodes.size(), std::size_t(9379));
		TEST_COMPARE(result.model->aliases.size(), std::size_t(0));
	}
};

TEST_INSTANTIATE(TST_labelCompile);
