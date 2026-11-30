// @file TST_reference.h
// @brief The reference tests of T-020: one test per acceptance item (latch, wire stubs, terminal numbers,
// star-delta, short circuit, transformer) and the CLI replay of the examples; T-024 adds AC, registry and
// edit-layer variants of the items. Headless, fixed step.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_behaviours.h"
#include "tests/TST_commands.h"
#include "tests/TST_compile.h"

namespace ReferenceTestHelpers
{
	using namespace CircuitSimulator;
	using namespace BehaviourTestHelpers;

	// The web app's star-delta stimuli, for the parity fixture kStarDeltaPath (TST_library); the shipped example's own
	// file also switches on its motor protection switch Q0 (T-195).
	const QString kStarDeltaStimuliPath = QStringLiteral(CS_FIXTURES_DIR "/stardelta-webapp.stim.json");
	const QString kStarDeltaExampleStimuliPath = QStringLiteral(":/examples/stardelta.stim.json");
	const QString kNestedStimuliPath = QStringLiteral(":/examples/nested.stim.json");

	inline NetworkSolver::Value potential(const Frame& frame, const Project& project, const char* pin)
	{
		const int node = frame.model->node(partOf(project, pin), refOf(project, pin).pin);
		return node >= 0 ? frame.electrical->nodes[std::size_t(node)] : NetworkSolver::Value{ std::nan(""), {} };
	}

	// RMS voltage between two pins: the difference of the potentials as phasors (not of their RMS readings).
	inline double across(const Simulation& simulation, const Project& project, const char* a, const char* b)
	{
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const NetworkSolver::Value va = potential(*frame, project, a);
		const NetworkSolver::Value vb = potential(*frame, project, b);
		return std::hypot(va.dc - vb.dc, std::abs(va.ac - vb.ac));
	}

	// The designations of every pin of instance `index` (sheet order), joined with '-'.
	inline QString terminalsOf(const Project& project, std::size_t index)
	{
		const Definition* root = project.definition(project.root);
		const Instance& instance = root->sheets().front().instances()[index];
		QStringList shown;
		if (const Definition* part = project.definition(instance.definition))
			for (const PinDecl& pin : part->pins())
				shown << root->terminal(project, { instance.id(), pin.id() });
		return shown.join('-');
	}

	inline PinRef pinOf(const Project& project, std::size_t index, std::size_t pin)
	{
		const Instance& instance = project.definition(project.root)->sheets().front().instances()[index];
		return { instance.id(), project.definition(instance.definition)->pins()[pin].id() };
	}

	inline Id deviceTagged(const Project& project, const QString& tag)
	{
		for (const Device& device : project.definition(project.root)->devices())
			if (device.tag == tag)
				return device.id();
		return 0;
	}

	// The wire of the root sheet that runs from `from` to `to`.
	inline Wire* wireBetween(Project& project, QPoint from, QPoint to)
	{
		Definition& root = *project.definition(project.root);
		for (const Wire& wire : root.sheets().front().wires())
			if (wire.points.front() == from && wire.points.back() == to)
				return root.wire(wire.id());
		return nullptr;
	}

	// The star-delta example with L1 and L2 swapped at the infeed: the rails start at x = 7 and two wires cross
	// over at (5,6) (a crossing, no junction): X1.L1 (4,6) -> L2 rail (7,8), X1.L2 (4,8) -> L1 rail (7,6).
	inline Project starDeltaSwapped()
	{
		Project project = loadOrEmpty(kStarDeltaPath);
		Wire* l1 = wireBetween(project, { 4, 6 }, { 8, 6 });	// the rails' first segments, up to K1's leads (T-129)
		Wire* l2 = wireBetween(project, { 4, 8 }, { 10, 8 });
		if (!l1 || !l2)
			return Project();
		l1->points.front() = QPoint(7, 6);
		l2->points.front() = QPoint(7, 8);
		Definition& root = *project.definition(project.root);
		const Id sheet = root.sheets().front().id();
		root.addWire(sheet, { {}, { { 4, 6 }, { 6, 6 }, { 6, 8 }, { 7, 8 } } });
		root.addWire(sheet, { {}, { { 4, 8 }, { 5, 8 }, { 5, 4 }, { 7, 4 }, { 7, 6 } } });
		return project;
	}

	// The star-delta example with two phases swapped at the motor terminals, consistently for both contactors:
	// K1's L1 / L2 outputs go to V1 / U1 (crossing at (8,24)) and K3's L1 / L2 outputs to U2 / W2 (crossing at
	// (8,39)), so U1 = W2 = L2, V1 = U2 = L1, W1 = V2 = L3 stays a delta. K2's star bridge is symmetric.
	inline Project starDeltaMotorSwapped()
	{
		Project project = loadOrEmpty(kStarDeltaPath);
		const std::vector<std::pair<std::pair<QPoint, QPoint>, std::vector<QPoint>>> rerouted = {
			{ { { 8, 22 }, { 8, 32 } }, { { 8, 22 }, { 8, 26 }, { 10, 26 }, { 10, 32 } } },					// K1.2 -> V1
			{ { { 10, 22 }, { 10, 32 } }, { { 10, 22 }, { 10, 24 }, { 7, 24 }, { 7, 30 }, { 8, 30 }, { 8, 32 } } },	// K1.4 -> U1
			{ { { 12, 40 }, { 12, 36 } }, { { 12, 40 }, { 12, 39 }, { 7, 39 }, { 7, 37 }, { 8, 37 }, { 8, 36 } } },	// K3.2 -> U2
			{ { { 8, 42 }, { 8, 36 } }, { { 8, 42 }, { 8, 38 }, { 13, 38 }, { 13, 37 }, { 12, 37 }, { 12, 36 } } },	// K3.4 -> W2
		};
		for (const auto& [ends, points] : rerouted)
		{
			Wire* wire = wireBetween(project, ends.first, ends.second);
			if (!wire)
				return Project();
			wire->points = points;
		}
		return project;
	}
	// The id of the root sheet's wire that runs from `from` to `to`; 0 when there is none.
	inline Id wireId(const Project& project, QPoint from, QPoint to)
	{
		for (const Wire& wire : project.definition(project.root)->sheets().front().wires())
			if (wire.points.front() == from && wire.points.back() == to)
				return wire.id();
		return 0;
	}

	// Mains X1 at (0,10) feeding a lamp at (8,10) (X1 (8,8), X2 (8,12)): the live pin at (2,8), N joined to the
	// bottom rail. grid3: L2 (2,8), N (2,12); grid1: L (2,8), N (2,10) -> (3,10) -> (3,12).
	inline std::vector<WireAt> acRails(bool threePhase)
	{
		if (threePhase)
			return { { 2, 8, 8, 8 }, { 2, 12, 8, 12 } };
		return { { 2, 8, 8, 8 }, { 2, 10, 3, 10 }, { 3, 10, 3, 12 }, { 3, 12, 8, 12 } };
	}

	inline const std::map<QString, ParameterValue>& rated230()
	{
		static const std::map<QString, ParameterValue> parameters = { { Keys::kRatedVoltage, 230.0 } };
		return parameters;
	}

	// The default `tripDelay` of a library part; NaN when it has none.
	inline double tripDelayOf(const Project& library, const char* type)
	{
		const Definition* part = library.definition(stableId(type));
		const ParameterDecl* decl = part ? part->parameter(Keys::kTripDelay) : nullptr;
		const double* delay = decl ? std::get_if<double>(&decl->defaultValue) : nullptr;
		return delay ? *delay : std::nan("");
	}
}

class TST_reference : public UnitTest::Test
{
	TEST_CLASS(TST_reference)
public:
	TST_reference()
		: Test("TST_reference")
	{
		ADD_TEST(TST_reference::ref1Latch);
		ADD_TEST(TST_reference::ref2Stubs);
		ADD_TEST(TST_reference::ref2AcStubs);
		ADD_TEST(TST_reference::ref3TerminalNumbers);
		ADD_TEST(TST_reference::ref3TerminalTransaction);
		ADD_TEST(TST_reference::ref4StarDelta);
		ADD_TEST(TST_reference::ref4StarDeltaRegistry);
		ADD_TEST(TST_reference::ref5ShortCircuit);
		ADD_TEST(TST_reference::ref5AcShortCircuit);
		ADD_TEST(TST_reference::ref6Transformer);
		ADD_TEST(TST_reference::ref6MismatchedPrimary);
		ADD_TEST(TST_reference::ref7NestedDelays);
		ADD_TEST(TST_reference::refCliReplay);
	}

private:
	// Latch: all off; S2 for 100 ms latches K1 and runs M1; 3 s later T1's contact 17-18 lights H1; S1 stops all.
	TEST_FUNCTION(ref1Latch)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		Simulation simulation(compiled(project));
		const char* const outputs[] = { "K1.output", "M1.on", "T1.output", "T1.17.closed", "H1.on" };
		auto allOff = [&]()
		{
			bool off = true;
			for (const char* signal : outputs)
				off = off && !flag(simulation, project, signal);
			return off;
		};
		simulation.advance(0.050);
		TEST_ASSERT(allOff());

		press(simulation, project, "S2.closed", 0.100);
		TEST_ASSERT(flag(simulation, project, "K1.output"));
		TEST_ASSERT(flag(simulation, project, "M1.on"));

		// Step by step after the release: K1 holds; H1 lights when T1's contact closes, 3 s after K1 pulled in.
		const double pulledIn = 0.050 + 0.015;	// press + pull-in delay
		double lit = -1;
		bool held = true;
		while (simulation.time() < 4.0 && lit < 0)
		{
			simulation.advance(0.001);
			held = held && flag(simulation, project, "K1.output") && flag(simulation, project, "M1.on");
			if (flag(simulation, project, "H1.on"))
			{
				lit = simulation.time();
				TEST_ASSERT(flag(simulation, project, "T1.17.closed"));
			}
		}
		TEST_ASSERT(held);
		TEST_ASSERT_M(lit - pulledIn >= 3.0 && lit - pulledIn <= 3.05, std::to_string(lit));
		TEST_ASSERT(flag(simulation, project, "T1.output"));

		press(simulation, project, "S1.closed", 0.100);
		simulation.advance(0.050);
		TEST_ASSERT(allOff());
		TEST_ASSERT(simulation.frame()->log.empty());
	}

	// A dangling stub on a live net changes no voltage; a T-junction connects, a crossing does not; an unconnected
	// part is inert and gives no solver error.
	TEST_FUNCTION(ref2Stubs)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const std::vector<PartAt> lampOnSupply = { { "supply", 2, 10, "G1" }, { "lamp", 8, 10, "H1" } };
		const std::vector<WireAt> rails = { { 2, 8, 8, 8 }, { 2, 12, 8, 12 } };
		const Project base = buildCircuit(library, lampOnSupply, rails);
		Simulation reference(compiled(base));
		reference.advance(0.005);
		TEST_ASSERT(flag(reference, base, "H1.on"));
		TEST_COMPARE_F(across(reference, base, "H1.X1", "H1.X2"), 24.0, 0.01);

		// Stub from a T-junction on the top rail to nowhere.
		std::vector<WireAt> stubbed = rails;
		stubbed.push_back({ 5, 8, 5, 4 });
		const Project stub = buildCircuit(library, lampOnSupply, stubbed);
		const std::shared_ptr<const RuntimeModel> stubModel = compiled(stub);
		Simulation withStub(stubModel);
		withStub.advance(0.005);
		// The stub carries no current and its free end sits at the junction's potential.
		const int stubSegment = segmentFrom(*stubModel, { 5, 8 }, { 5, 4 });
		TEST_ASSERT(stubSegment >= 0);
		if (stubSegment >= 0)
		{
			const RuntimeModel::WireSegment& piece = stubModel->segments[std::size_t(stubSegment)];
			const ElectricalSolution& solution = *withStub.frame()->electrical;
			TEST_COMPARE_F(solution.currents[std::size_t(stubSegment)].dc, 0.0, 1e-6);
			TEST_COMPARE_F(solution.nodes[std::size_t(piece.a)].dc - solution.nodes[std::size_t(piece.b)].dc, 0.0, 1e-6);
		}
		for (const char* pin : { "H1.X1", "H1.X2", "G1.L+", "G1.M", "H1.X1.i" })
		{
			const double change = number(withStub, stub, pin) - number(reference, base, pin);
			// Wires are ideal (D-053; before: the pieces of a split segment shared its resistance, I-003), so the
			// junction changes nothing.
			TEST_ASSERT_M(std::abs(change) < 1e-6, std::string(pin) + " changed by " + std::to_string(change));
		}
		TEST_ASSERT(flag(withStub, stub, "H1.on"));
		TEST_ASSERT(withStub.frame()->active.empty() && withStub.frame()->log.empty());

		// H2 hangs on T-junctions in the middle of the rails; H3's feed only crosses H2's feed at (11,6).
		std::vector<WireAt> wires = rails;
		wires.insert(wires.end(), { { 5, 8, 5, 6 }, { 5, 6, 14, 6 }, { 14, 6, 14, 8 }, { 5, 12, 5, 14 }, { 5, 14, 14, 14 }, { 14, 14, 14, 12 },
									{ 11, 8, 11, 4 }, { 11, 4, 20, 4 }, { 20, 4, 20, 8 }, { 20, 12, 20, 16 }, { 20, 16, 2, 16 }, { 2, 16, 2, 12 } });
		const Project junctions = buildCircuit(library, { lampOnSupply[0], lampOnSupply[1], { "lamp", 14, 10, "H2" }, { "lamp", 20, 10, "H3" } }, wires);
		Simulation joined(compiled(junctions));
		joined.advance(0.005);
		TEST_ASSERT(flag(joined, junctions, "H2.on"));
		TEST_COMPARE_F(across(joined, junctions, "H2.X1", "H2.X2"), 24.0, 0.05);	// ideal wires: no drop on the 8 wire segments
		TEST_ASSERT(!flag(joined, junctions, "H3.on"));
		TEST_ASSERT_M(across(joined, junctions, "H3.X1", "H3.X2") < 0.1, std::to_string(across(joined, junctions, "H3.X1", "H3.X2")));
		TEST_COMPARE_F(number(joined, junctions, "H3.X1.i"), 0.0, 1e-6);

		// A lamp and a coil without a single wire: compiled with ERC warnings only (and the info that K9 switches no
		// contacts, T-108), off, no runtime finding.
		std::vector<PartAt> loose = lampOnSupply;
		loose.insert(loose.end(), { { "lamp", 30, 10, "H9" }, { "coil", 36, 10, "K9" } });
		const Project unconnected = buildCircuit(library, loose, rails);
		const CompileResult result = compile(unconnected, unconnected.root);
		TEST_ASSERT(result.model != nullptr);
		bool onlyOpenPins = result.diagnostics.size() == 5;
		for (const Diagnostic& d : result.diagnostics)
			onlyOpenPins = onlyOpenPins
				&& ((d.code == "erc.unconnectedPin" && d.severity == Diagnostic::Severity::Warning)
					|| (d.code == "erc.coilWithoutContacts" && d.severity == Diagnostic::Severity::Info));
		TEST_ASSERT(onlyOpenPins);
		if (!result.model)
			return;
		Simulation inert(result.model);
		inert.advance(0.050);
		TEST_ASSERT(!flag(inert, unconnected, "H9.on") && !flag(inert, unconnected, "K9.on") && !flag(inert, unconnected, "K9.output"));
		TEST_ASSERT(flag(inert, unconnected, "H1.on"));
		TEST_COMPARE_F(across(inert, unconnected, "H1.X1", "H1.X2"), across(reference, base, "H1.X1", "H1.X2"), 1e-9);
		TEST_ASSERT(inert.frame()->active.empty() && inert.frame()->log.empty());
	}

	// Item 2 on AC: on mains 1~ and on a grid3 line a stub changes no voltage, a T-junction connects and a crossing
	// does not (the geometry of ref2Stubs, lamps rated 230 V).
	TEST_FUNCTION(ref2AcStubs)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const bool threePhase : { false, true })
		{
			const std::string name = threePhase ? "grid3" : "grid1";
			const std::vector<PartAt> lampOnMains = { { threePhase ? "grid3" : "grid1", 0, 10, "X1" }, { "lamp", 8, 10, "H1", rated230() } };
			const std::vector<WireAt> rails = acRails(threePhase);
			const Project base = buildCircuit(library, lampOnMains, rails);
			Simulation reference(compiled(base));
			reference.advance(0.005);
			TEST_ASSERT_M(flag(reference, base, "H1.on"), name);
			const double mains = threePhase ? 400.0 / std::sqrt(3.0) : 230.0;
			TEST_ASSERT_M(std::abs(across(reference, base, "H1.X1", "H1.X2") - mains) < 0.5, name + " " + std::to_string(across(reference, base, "H1.X1", "H1.X2")));

			std::vector<WireAt> stubbed = rails;
			stubbed.push_back({ 5, 8, 5, 4 });
			const Project stub = buildCircuit(library, lampOnMains, stubbed);
			const std::shared_ptr<const RuntimeModel> stubModel = compiled(stub);
			Simulation withStub(stubModel);
			withStub.advance(0.005);
			const int stubSegment = segmentFrom(*stubModel, { 5, 8 }, { 5, 4 });
			TEST_ASSERT_M(stubSegment >= 0, name);
			if (stubSegment >= 0)
			{
				const NetworkSolver::Value& current = withStub.frame()->electrical->currents[std::size_t(stubSegment)];
				TEST_ASSERT_M(std::hypot(current.dc, std::abs(current.ac)) < 1e-6, name);
			}
			for (const char* pin : { "H1.X1", "H1.X2", "X1.N", "H1.X1.i" })
			{
				const double change = number(withStub, stub, pin) - number(reference, base, pin);
				TEST_ASSERT_M(std::abs(change) < 1e-6, name + " " + pin + " changed by " + std::to_string(change));
			}
			TEST_ASSERT_M(withStub.frame()->active.empty() && withStub.frame()->log.empty(), name);

			// H2 on T-junctions in the middle of both rails; H3's live feed only crosses H2's at (11,6).
			std::vector<WireAt> wires = rails;
			wires.insert(wires.end(), { { 5, 8, 5, 6 }, { 5, 6, 14, 6 }, { 14, 6, 14, 8 }, { 5, 12, 5, 14 }, { 5, 14, 14, 14 }, { 14, 14, 14, 12 },
										{ 11, 8, 11, 4 }, { 11, 4, 20, 4 }, { 20, 4, 20, 8 }, { 20, 12, 20, 16 }, { 20, 16, 3, 16 }, { 3, 16, 3, 12 } });
			const Project junctions = buildCircuit(library,
				{ lampOnMains[0], lampOnMains[1], { "lamp", 14, 10, "H2", rated230() }, { "lamp", 20, 10, "H3", rated230() } }, wires);
			Simulation joined(compiled(junctions));
			joined.advance(0.005);
			TEST_ASSERT_M(flag(joined, junctions, "H2.on"), name);
			TEST_ASSERT_M(std::abs(across(joined, junctions, "H2.X1", "H2.X2") - mains) < 0.5, name + " " + std::to_string(across(joined, junctions, "H2.X1", "H2.X2")));
			TEST_ASSERT_M(!flag(joined, junctions, "H3.on"), name);
			TEST_ASSERT_M(across(joined, junctions, "H3.X1", "H3.X2") < 0.1, name + " " + std::to_string(across(joined, junctions, "H3.X1", "H3.X2")));
			TEST_ASSERT_M(std::abs(number(joined, junctions, "H3.X1.i")) < 1e-6, name);
			TEST_ASSERT_M(joined.frame()->active.empty() && joined.frame()->log.empty(), name);
		}
	}

	// Automatic terminal numbers of the library parts (02 section 6) and the overrides (D-031).
	TEST_FUNCTION(ref3TerminalNumbers)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "coil", 0, 10, "K1" }, { "no", 4, 10, "K1" }, { "nc", 8, 10, "K1" }, { "main3", 14, 10, "K1" }, { "no", 20, 10, "K1" },
			  { "ton", 0, 20, "T1" }, { "no", 4, 20, "T1" }, { "nc", 8, 20, "T1" }, { "pb_no", 0, 30, "S2" }, { "pb_nc", 4, 30, "S1" },
			  { "no", 8, 30, "" } },
			{});
		const std::vector<std::pair<std::size_t, const char*>> expected = {
			{ 0, "A1-A2" }, { 1, "13-14" }, { 2, "21-22" }, { 3, "1-2-3-4-5-6" }, { 4, "33-34" },	// K1: coil, NO, NC, main, NO
			{ 5, "A1-A2" }, { 6, "17-18" }, { 7, "25-26" },											// timer T1: NO, NC
			// Deliberate exception to web-app parity (T-216, Review 3 item 6): the web app numbers the pushbuttons
			// 13-14 / 11-12; a device operated only by hand now numbers its poles in order, so each shows 1-2.
			{ 8, "1-2" }, { 9, "1-2" },																// pushbuttons NO, NC
			{ 10, "-" },																			// unbound: none
		};
		for (const auto& [index, terminals] : expected)
			TEST_ASSERT_M(terminalsOf(project, index) == QLatin1String(terminals), "part " + std::to_string(index) + ": " + terminalsOf(project, index).toStdString());

		Definition& root = *project.definition(project.root);
		// Free: accepted, the other pin keeps its number. Colliding with what K1 shows: refused.
		TEST_ASSERT(root.setTerminalOverride(project, pinOf(project, 1, 0), "43"));
		TEST_COMPARE(terminalsOf(project, 1), QString("43-14"));
		TEST_ASSERT(!root.setTerminalOverride(project, pinOf(project, 1, 0), "22"));
		TEST_ASSERT(!root.setTerminalOverride(project, pinOf(project, 1, 0), "A2"));
		TEST_ASSERT(!root.setTerminalOverride(project, pinOf(project, 1, 0), "5"));
		TEST_COMPARE(terminalsOf(project, 1), QString("43-14"));
		TEST_ASSERT(root.setTerminalOverride(project, pinOf(project, 1, 0), QString()));
		TEST_COMPARE(terminalsOf(project, 1), QString("13-14"));

		// The unbound NO numbered 13-14 by hand joins K1: the automatic numbers skip ordinal 1.
		TEST_ASSERT(root.setTerminalOverride(project, pinOf(project, 10, 0), "13"));
		TEST_ASSERT(root.setTerminalOverride(project, pinOf(project, 10, 1), "14"));
		TEST_ASSERT(root.setDevice(pinOf(project, 10, 0).instance, deviceTagged(project, "K1")));
		TEST_COMPARE(terminalsOf(project, 10), QString("13-14"));
		TEST_COMPARE(terminalsOf(project, 1), QString("23-24"));
		TEST_COMPARE(terminalsOf(project, 2), QString("31-32"));
		TEST_COMPARE(terminalsOf(project, 4), QString("43-44"));
		TEST_COMPARE(terminalsOf(project, 3), QString("1-2-3-4-5-6"));
		TEST_COMPARE(terminalsOf(project, 0), QString("A1-A2"));
	}

	// Item 3 through the edit layer on library parts: overrides go through a Transaction, a collision is refused with
	// its code, the automatic numbers skip a manual one, and the committed snapshots undo and redo it. (The undo
	// stack comes with M2; undo here puts DefinitionChange::before back, redo puts `after` back.)
	TEST_FUNCTION(ref3TerminalTransaction)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;
		using namespace CommandTestHelpers;

		Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "coil", 0, 10, "K1" }, { "no", 4, 10, "K1" }, { "nc", 8, 10, "K1" }, { "no", 12, 10, "K1" }, { "no", 16, 10, "" } }, {});
		const QUuid root = project.root;
		auto shown = [&project]()
		{
			QStringList all;
			for (std::size_t k = 0; k < 5; ++k)
				all << terminalsOf(project, k);
			return all.join(' ');
		};
		const QString automatic = QStringLiteral("A1-A2 13-14 21-22 33-34 -");
		const QString overridden = QStringLiteral("A1-A2 43-14 21-22 33-34 -");
		TEST_COMPARE(shown(), automatic);

		// Free: accepted, one change.
		Transaction accept(project, QStringLiteral("override"));
		TEST_ASSERT(setTerminalOverride(accept, root, pinOf(project, 1, 0), QStringLiteral("43")));
		const CommitResult accepted = accept.commit();
		TEST_ASSERT(accepted.errors.empty() && accepted.changes.size() == 1);
		TEST_COMPARE(shown(), overridden);
		if (accepted.changes.size() != 1)
			return;

		// Colliding with the NC's 22: refused, nothing changes.
		Transaction clash(project, QStringLiteral("override"));
		TEST_ASSERT(!setTerminalOverride(clash, root, pinOf(project, 1, 0), QStringLiteral("22")));
		TEST_ASSERT(clash.commit().changes.empty());
		TEST_COMPARE(shown(), overridden);
		TEST_ASSERT(clash.refusal() && clash.refusal()->code == "edit.terminalCollision"
					&& clash.refusal()->arguments == QStringList({ "22", "K1" }));

		// Through edit.setTerminal the refusal carries the same code and arguments.
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		context.project = project;
		context.block = root;
		context.sheet = project.definition(root)->sheets().front().id();
		const PinRef first = pinOf(project, 1, 0);
		const CommandResult refused = registry.run(QStringLiteral("edit.setTerminal"), context,
			{ { "instance", qulonglong(first.instance) }, { "pin", qulonglong(first.pin) }, { "designation", "22" } });
		TEST_ASSERT(!refused.ok);
		TEST_COMPARE(firstCode(refused), QString("edit.terminalCollision"));
		TEST_ASSERT(!refused.diagnostics.empty() && refused.diagnostics.front().arguments == QStringList({ "22", "K1" })
					&& refused.diagnostics.front().source == Diagnostic::Source::Edit);
		TEST_ASSERT(registry.run(QStringLiteral("edit.setTerminal"), context,
			{ { "instance", qulonglong(first.instance) }, { "pin", qulonglong(first.pin) }, { "designation", "53" } }).ok);

		// Undo and redo.
		*project.definition(root) = accepted.changes.front().before;
		TEST_COMPARE(shown(), automatic);
		*project.definition(root) = accepted.changes.front().after;
		TEST_COMPARE(shown(), overridden);
		*project.definition(root) = accepted.changes.front().before;

		// The unbound NO numbered 13-14 by hand joins K1 in one transaction: the automatic numbers skip ordinal 1.
		Transaction join(project, QStringLiteral("join"));
		TEST_ASSERT(setTerminalOverride(join, root, pinOf(project, 4, 0), QStringLiteral("13")));
		TEST_ASSERT(setTerminalOverride(join, root, pinOf(project, 4, 1), QStringLiteral("14")));
		TEST_ASSERT(bindToDevice(join, root, pinOf(project, 4, 0).instance, deviceTagged(project, "K1")));
		const CommitResult joined = join.commit();
		TEST_ASSERT(joined.errors.empty() && joined.changes.size() == 1);
		const QString skipped = QStringLiteral("A1-A2 23-24 31-32 43-44 13-14");
		TEST_COMPARE(shown(), skipped);
		if (joined.changes.size() != 1)
			return;
		*project.definition(root) = joined.changes.front().before;
		TEST_COMPARE(shown(), automatic);
		*project.definition(root) = joined.changes.front().after;
		TEST_COMPARE(shown(), skipped);
	}

	// Star-delta: S1 starts K1 + K2 (star); 3 s later K2 drops, then K3 pulls in (delta); K2 and K3 never together;
	// two phases swapped, at the infeed or at the motor terminals, reverse the motor in star and delta; S0 stops all.
	TEST_FUNCTION(ref4StarDelta)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		struct Variant
		{
			std::string name;
			Project project;
			double direction;
		};
		const Variant variants[] = {
			{ "example", loadOrEmpty(kStarDeltaPath), 1.0 },
			{ "L1/L2 swapped at the infeed", starDeltaSwapped(), -1.0 },
			{ "two phases swapped at the motor terminals", starDeltaMotorSwapped(), -1.0 },
		};
		for (const Variant& variant : variants)
		{
			const Project& project = variant.project;
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, variant.name);
			if (!model)
				continue;
			const std::string& name = variant.name;
			const double direction = variant.direction;
			Simulation simulation(model);
			const char* const outputs[] = { "K1.output", "K2.output", "K3.output", "T1.output", "M1.on" };
			auto allOff = [&]()
			{
				bool off = true;
				for (const char* signal : outputs)
					off = off && !flag(simulation, project, signal);
				return off;
			};
			simulation.advance(0.050);
			TEST_ASSERT_M(allOff(), name);

			// S1 held from 0.05 to 0.15 s, then every step to 3.5 s.
			post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
			post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::SetInput, false, 0.150);
			double k1On = -1, k2Off = -1, k3On = -1;
			bool exclusive = true;
			bool star = false;
			bool k2Main = false, k3Main = false;
			for (int step = 1; step <= 3450; ++step)
			{
				simulation.advance(0.001);
				const bool k2 = flag(simulation, project, "K2.output");
				const bool k3 = flag(simulation, project, "K3.output");
				const bool k2Closed = flag(simulation, project, "K2.1.closed");
				const bool k3Closed = flag(simulation, project, "K3.1.closed");
				exclusive = exclusive && !(k2 && k3) && !(k2Closed && k3Closed);
				k2Main = k2Main || k2Closed;
				k3Main = k3Main || k3Closed;
				if (k1On < 0 && flag(simulation, project, "K1.output"))
					k1On = simulation.time();
				if (k1On >= 0 && k2Off < 0 && !k2)
					k2Off = simulation.time();
				if (k3On < 0 && k3)
					k3On = simulation.time();
				if (step == 250)	// 0.3 s
				{
					star = flag(simulation, project, "K1.output") && k2 && !k3 && flag(simulation, project, "M1.on")
						&& choice(simulation, project, "M1.mode") == "star" && number(simulation, project, "M1.speed") == direction;
				}
			}
			TEST_ASSERT_M(star, name);
			TEST_ASSERT_M(exclusive, name);
			TEST_ASSERT_M(k2Main && k3Main, name);	// the main contacts were read
			TEST_ASSERT_M(k1On > 0 && k2Off - k1On >= 3.0 && k2Off - k1On <= 3.05, name + " K2 off " + std::to_string(k2Off));
			TEST_ASSERT_M(k3On > k2Off, name + " K3 on " + std::to_string(k3On));
			TEST_ASSERT_M(flag(simulation, project, "K1.output") && flag(simulation, project, "M1.on"), name);
			TEST_ASSERT_M(choice(simulation, project, "M1.mode") == "delta", name);
			TEST_ASSERT_M(number(simulation, project, "M1.speed") == direction, name);

			press(simulation, project, "S0.closed", 0.100);
			simulation.advance(0.050);
			TEST_ASSERT_M(allOff(), name);
			TEST_ASSERT_M(simulation.frame()->active.empty(), name);
			TEST_ASSERT_M(simulation.frame()->log.empty(), name);
		}
	}

	// The star-delta through the registry (file.open, sim.start, sim.input, sim.advance) gives the frames of a
	// Simulation driven directly from 0 to 4 s, compared around every state change and every 10 ms in between
	// (latchMatchesDirect does it for the latch).
	TEST_FUNCTION(ref4StarDeltaRegistry)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;
		using namespace CommandTestHelpers;

		const Project project = loadOrEmpty(kStarDeltaPath);
		Simulation direct(compiled(project));
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kStarDeltaPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		if (!context.runner)
			return;

		const struct
		{
			const char* target;
			bool value;
			double time;
		} inputs[] = { { "S1.switchManual", true, 0.1 }, { "S1.switchManual", false, 0.2 }, { "S0.switchManual", true, 3.6 }, { "S0.switchManual", false, 3.7 } };
		for (const auto& input : inputs)
		{
			TEST_ASSERT(registry.run(QStringLiteral("sim.input"), context, { { "target", input.target }, { "value", input.value }, { "time", input.time } }).ok);
			post(direct, project, input.target, Keys::kSwitchManual, Stimulus::Kind::SetInput, input.value, input.time);
		}

		// The full frame dump was most of the test's time (T-027), so it compares every 10th step and every step around
		// a state change: the step before a change of a discrete signal (bool or text) or of the log, the change
		// itself and the step after. Numbers in between (timer progress, speed) follow from the same state, and a
		// difference there still shows within 10 steps.
		int differs = 0;
		int compared = 0;
		QStringList modes;
		std::shared_ptr<const Frame> lastRunner = context.runner->frame();
		std::shared_ptr<const Frame> lastDirect = direct.frame();
		int lastStep = 0;
		int lastCompared = 0;
		bool afterChange = false;
		const auto same = [&compared](const Frame& a, const Frame& b)
		{
			++compared;
			return dump(a) == dump(b);
		};
		const auto stateChanged = [](const Frame& before, const Frame& after)
		{
			if (before.log.size() != after.log.size() || before.signalValues.size() != after.signalValues.size())
				return true;
			for (std::size_t k = 0; k < after.signalValues.size(); ++k)
				if (!std::holds_alternative<double>(after.signalValues[k]) && after.signalValues[k] != before.signalValues[k])
					return true;
			return false;
		};
		for (int step = 1; step <= 4000 && differs == 0; ++step)
		{
			const CommandResult advanced = registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.001 } });
			direct.advance(0.001);
			const std::shared_ptr<const Frame> runnerFrame = context.runner->frame();
			const std::shared_ptr<const Frame> directFrame = direct.frame();
			const bool changed = stateChanged(*lastDirect, *directFrame);
			if (changed && lastCompared != lastStep && lastStep > 0 && !same(*lastRunner, *lastDirect))
				differs = lastStep;
			else if (!advanced.ok || ((changed || afterChange || step % 10 == 0) && !same(*runnerFrame, *directFrame)))
				differs = step;
			if (changed || afterChange || step % 10 == 0)
				lastCompared = step;
			afterChange = changed;
			lastRunner = runnerFrame;
			lastDirect = directFrame;
			lastStep = step;
			if (step == 300 || step == 3300 || step == 4000)
				modes << registry.run(QStringLiteral("query.signal"), context, { { "signal", "M1.mode" } }).data.toString();
		}
		TEST_ASSERT_M(differs == 0, "frames differ from step " + std::to_string(differs));
		TEST_ASSERT_M(compared > 400 && compared < 1000, std::to_string(compared) + " frames compared");	// 400 regular, plus changes
		TEST_COMPARE(modes.join('|'), QString("star|delta|"));
		TEST_ASSERT(registry.run(QStringLiteral("query.signal"), context, { { "signal", "K1.output" } }).data == QVariant(false));
		TEST_ASSERT(context.runner->frame()->log.empty());
	}

	// A wire straight across G1: G1 trips after 10 ms, the error names G1 and marks the wire, H1 is off, G2 and H2
	// keep running, reset with the short still there trips again.
	TEST_FUNCTION(ref5ShortCircuit)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		const Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "supply", 2, 10, "G1" }, { "lamp", 10, 10, "H1" }, { "supply", 2, 30, "G2" }, { "lamp", 10, 30, "H2" } },
			{ { 2, 8, 10, 8 }, { 2, 12, 10, 12 }, { 2, 8, 2, 12 }, { 2, 28, 10, 28 }, { 2, 32, 10, 32 } });
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		const int shortWire = segmentFrom(*model, { 2, 8 }, { 2, 12 });
		TEST_ASSERT(shortWire >= 0);
		const Id shortWireId = project.definition(project.root)->sheets().front().wires()[2].id();

		Simulation simulation(model);
		simulation.advance(0.009);
		TEST_ASSERT(!flag(simulation, project, "G1.tripped"));
		simulation.advance(0.001);	// 10 ms over the limit
		TEST_ASSERT(flag(simulation, project, "G1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "G2.tripped"));
		TEST_ASSERT(simulation.frame()->overCurrentSegments == std::vector<int>{ shortWire });

		const std::shared_ptr<const Frame> tripped = simulation.frame();
		TEST_COMPARE(count(*tripped, LogEntry::Kind::Event, "runtime.shortCircuit"), 1);
		const auto event = std::find_if(tripped->log.begin(), tripped->log.end(), [](const LogEntry& e) { return e.diagnostic.code == "runtime.shortCircuit"; });
		TEST_ASSERT(event != tripped->log.end());
		if (event != tripped->log.end())
		{
			const Diagnostic& d = event->diagnostic;
			TEST_ASSERT(d.severity == Diagnostic::Severity::Error);
			TEST_ASSERT(d.locations.size() == 2);	// G1, then the wire
			TEST_ASSERT(!d.locations.empty() && d.locations.front().element == partOf(project, "G1.tripped").back());
			TEST_ASSERT(d.locations.size() == 2 && d.locations.back().element == shortWireId);
		}

		simulation.advance(0.010);
		TEST_ASSERT(flag(simulation, project, "G1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "H1.on"));
		TEST_COMPARE_F(across(simulation, project, "H1.X1", "H1.X2"), 0.0, 1e-3);
		TEST_ASSERT(flag(simulation, project, "H2.on") && !flag(simulation, project, "G2.tripped"));
		TEST_COMPARE_F(across(simulation, project, "H2.X1", "H2.X2"), 24.0, 0.01);

		post(simulation, project, "G1.tripped", Keys::kReset, Stimulus::Kind::SetInput, true);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "G1.tripped"));
		post(simulation, project, "G1.tripped", Keys::kReset, Stimulus::Kind::SetInput, false);
		simulation.advance(0.008);
		TEST_ASSERT(!flag(simulation, project, "G1.tripped"));
		simulation.advance(0.001);
		TEST_ASSERT(flag(simulation, project, "G1.tripped"));
		TEST_ASSERT(!flag(simulation, project, "G2.tripped") && flag(simulation, project, "H2.on"));
		TEST_COMPARE(count(*simulation.frame(), LogEntry::Kind::Event, "runtime.shortCircuit"), 2);
	}

	// Item 5 on AC: a wire across mains 1~ X1 (L-N) or across two lines of grid3 X1 (L1-L2) trips X1 after its
	// tripDelay, marks the wire and names X1; H1 on X1 goes off; X2 (mains 1~ with H2) keeps running; reset re-trips.
	TEST_FUNCTION(ref5AcShortCircuit)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const bool threePhase : { false, true })
		{
			const std::string name = threePhase ? "grid3" : "grid1";
			const double delay = tripDelayOf(library, threePhase ? "grid3" : "grid1");
			TEST_ASSERT_M(delay > 0.002, name + " tripDelay " + std::to_string(delay));
			if (!(delay > 0.002))
				continue;
			const int delaySteps = int(std::lround(delay / Simulation::defaultStep));

			// grid1: L (2,8) - N (2,10); grid3: L1 (2,6) - L2 (2,8). X2 at (0,30) feeds H2 at (8,30) like acRails(false).
			const WireAt shorting = threePhase ? WireAt{ 2, 6, 2, 8 } : WireAt{ 2, 8, 2, 10 };
			std::vector<WireAt> wires = acRails(threePhase);
			wires.insert(wires.end(), { shorting, { 2, 28, 8, 28 }, { 2, 30, 3, 30 }, { 3, 30, 3, 32 }, { 3, 32, 8, 32 } });
			const Project project = buildCircuit(library,
				{ { threePhase ? "grid3" : "grid1", 0, 10, "X1" }, { "lamp", 8, 10, "H1", rated230() }, { "grid1", 0, 30, "X2" }, { "lamp", 8, 30, "H2", rated230() } },
				wires);
			const std::shared_ptr<const RuntimeModel> model = compiled(project);
			TEST_ASSERT_M(model != nullptr, name);
			if (!model)
				continue;
			const QPoint from(shorting.x1, shorting.y1);
			const QPoint to(shorting.x2, shorting.y2);
			const int shortSegment = segmentFrom(*model, from, to);
			const Id shortWire = wireId(project, from, to);
			TEST_ASSERT_M(shortSegment >= 0 && shortWire != 0, name);

			Simulation simulation(model);
			simulation.advance(Simulation::defaultStep * (delaySteps - 1));
			TEST_ASSERT_M(!flag(simulation, project, "X1.tripped"), name);
			simulation.advance(Simulation::defaultStep);	// tripDelay over the limit
			TEST_ASSERT_M(flag(simulation, project, "X1.tripped"), name);
			TEST_ASSERT_M(!flag(simulation, project, "X2.tripped"), name);
			TEST_ASSERT_M(simulation.frame()->overCurrentSegments == std::vector<int>{ shortSegment }, name);

			const std::shared_ptr<const Frame> tripped = simulation.frame();
			TEST_ASSERT_M(count(*tripped, LogEntry::Kind::Event, "runtime.shortCircuit") == 1, name);
			const auto event = std::find_if(tripped->log.begin(), tripped->log.end(), [](const LogEntry& e) { return e.diagnostic.code == "runtime.shortCircuit"; });
			if (event != tripped->log.end())
			{
				const std::vector<Diagnostic::Location>& at = event->diagnostic.locations;
				TEST_ASSERT_M(event->diagnostic.severity == Diagnostic::Severity::Error, name);
				TEST_ASSERT_M(at.size() == 2 && at.front().element == partOf(project, "X1.tripped").back() && at.back().element == shortWire, name);
			}

			simulation.advance(0.010);
			TEST_ASSERT_M(flag(simulation, project, "X1.tripped") && !flag(simulation, project, "H1.on"), name);
			TEST_ASSERT_M(across(simulation, project, "H1.X1", "H1.X2") < 1e-3, name);
			TEST_ASSERT_M(flag(simulation, project, "H2.on") && !flag(simulation, project, "X2.tripped"), name);
			TEST_ASSERT_M(std::abs(across(simulation, project, "H2.X1", "H2.X2") - 230.0) < 0.5, name);

			post(simulation, project, "X1.tripped", Keys::kReset, Stimulus::Kind::SetInput, true);
			simulation.advance(Simulation::defaultStep);
			TEST_ASSERT_M(!flag(simulation, project, "X1.tripped"), name);
			post(simulation, project, "X1.tripped", Keys::kReset, Stimulus::Kind::SetInput, false);
			simulation.advance(Simulation::defaultStep * (delaySteps - 2));
			TEST_ASSERT_M(!flag(simulation, project, "X1.tripped"), name);
			simulation.advance(Simulation::defaultStep);
			TEST_ASSERT_M(flag(simulation, project, "X1.tripped"), name);
			TEST_ASSERT_M(!flag(simulation, project, "X2.tripped") && flag(simulation, project, "H2.on"), name);
			TEST_ASSERT_M(count(*simulation.frame(), LogEntry::Kind::Event, "runtime.shortCircuit") == 2, name);
		}
	}

	// Mains 230 V -> T1 230/24 V -> a 24 V lamp gets 24 V +- 1 % across it, no warning; the same lamp straight on
	// the mains warns of overvoltage.
	TEST_FUNCTION(ref6Transformer)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		std::vector<WireAt> wires = transformerFeed();
		wires.insert(wires.end(), { { 10, 13, 10, 15 }, { 10, 19, 12, 19 }, { 12, 19, 12, 13 } });
		const Project project = buildCircuit(library, { { "grid1", 0, 10, "X1" }, { "tr1", 11, 10, "T1" }, { "lamp", 10, 17, "H1" } }, wires);
		Simulation simulation(compiled(project));
		simulation.advance(0.005);
		const double volts = across(simulation, project, "H1.X1", "H1.X2");
		TEST_ASSERT_M(std::abs(volts - 24.0) <= 0.24, std::to_string(volts));
		// The anchored secondary reads 24 V and 0 V at the pins (I-002), so the readings subtract to the voltage across.
		TEST_COMPARE_F(number(simulation, project, "H1.X1"), 24.0, 0.24);
		TEST_COMPARE_F(number(simulation, project, "H1.X2"), 0.0, 0.24);
		TEST_COMPARE_F(number(simulation, project, "H1.X1") - number(simulation, project, "H1.X2"), volts, 1e-6);
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_ASSERT(!flag(simulation, project, "H1.warning"));
		TEST_ASSERT(simulation.frame()->active.empty() && simulation.frame()->log.empty());

		// Mains 1~ at (0,10): L (2,8), N (2,10); H1 at (6,10): X1 (6,8), X2 (6,12).
		const Project direct = buildCircuit(library, { { "grid1", 0, 10, "X1" }, { "lamp", 6, 10, "H1" } },
			{ { 2, 8, 6, 8 }, { 2, 10, 4, 10 }, { 4, 10, 4, 12 }, { 4, 12, 6, 12 } });
		Simulation mains(compiled(direct));
		mains.advance(0.005);
		const double mainsVolts = across(mains, direct, "H1.X1", "H1.X2");
		TEST_ASSERT_M(std::abs(mainsVolts - 230.0) <= 2.3, std::to_string(mainsVolts));
		TEST_ASSERT(flag(mains, direct, "H1.warning"));
		const std::vector<Diagnostic>& active = mains.frame()->active;
		TEST_ASSERT(active.size() == 1 && active.front().code == "runtime.overvoltage" && active.front().arguments == QStringList({ "230", "24" }));
		TEST_ASSERT(!active.empty() && active.front().locations.front().element == partOf(direct, "H1.on").back());
	}

	// 400 V (grid3 L2-L3) on the 230 V primary of T1 230/24 V gives 400 x 24 / 230 = 41.7 V on the secondary; the
	// 24 V lamp there warns of overvoltage.
	TEST_FUNCTION(ref6MismatchedPrimary)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		// transformerFeed() takes (2,8) and (2,10): L2 and L3 of grid3 at (0,10).
		std::vector<WireAt> wires = transformerFeed();
		wires.insert(wires.end(), { { 10, 13, 10, 15 }, { 10, 19, 12, 19 }, { 12, 19, 12, 13 } });
		const Project project = buildCircuit(loadOrEmpty(kLibraryPath), { { "grid3", 0, 10, "X1" }, { "tr1", 11, 10, "T1" }, { "lamp", 10, 17, "H1" } }, wires);
		Simulation simulation(compiled(project));
		simulation.advance(0.005);
		const double primary = across(simulation, project, "T1.1U1", "T1.1U2");
		const double volts = across(simulation, project, "H1.X1", "H1.X2");
		TEST_ASSERT_M(std::abs(primary - 400.0) <= 4.0, std::to_string(primary));
		TEST_ASSERT_M(std::abs(volts - 400.0 * 24.0 / 230.0) <= 0.42, std::to_string(volts));
		TEST_ASSERT(flag(simulation, project, "H1.on"));
		TEST_ASSERT(flag(simulation, project, "H1.warning"));
		const std::vector<Diagnostic>& active = simulation.frame()->active;
		const Id lamp = partOf(project, "H1.on").back();
		const auto warning = std::find_if(active.begin(), active.end(), [lamp](const Diagnostic& d)
			{ return d.code == "runtime.overvoltage" && !d.locations.empty() && d.locations.front().element == lamp; });
		TEST_ASSERT(warning != active.end());
		if (warning != active.end())
		{
			TEST_COMPARE(warning->arguments, QStringList({ "42", "24" }));
		}
		TEST_ASSERT(!flag(simulation, project, "T1.tripped") && !flag(simulation, project, "X1.tripped"));
	}

	// Nested example (T-088, M3 done-when): one block "Delayed light" placed as A1 (delay 2 s) and A2 (delay 5 s), its
	// nested "Timer stage" timing with preset =delay. S1 on at 0.5 s: A1's timer output comes `delay` (2 s) after its
	// coil pulled in (the timer part's pull-in delay after S1), +-1 step, and A2's lamp stays off; S2 on at 1 s: A2's
	// timer output 5 s after its pull-in. Each lamp lights at most 2 steps after its timer output (contact, then lamp).
	// Step by step, 1 ms.
	TEST_FUNCTION(ref7NestedDelays)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ReferenceTestHelpers;

		const Project project = loadOrEmpty(kNestedPath);
		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model && result.diagnostics.empty(), CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		const Definition* timer = project.definition(stableId("ton"));
		const ParameterDecl* pullInDecl = timer ? timer->parameter(Keys::kPullInDelay) : nullptr;
		const double* pullIn = pullInDecl ? std::get_if<double>(&pullInDecl->defaultValue) : nullptr;
		TEST_ASSERT(pullIn != nullptr);
		if (!pullIn)
			return;

		Simulation simulation(result.model);
		const double step = 0.001;	// the project's default simulation step
		simulation.advance(0.5);
		TEST_ASSERT(!flag(simulation, project, "A1/H1.on") && !flag(simulation, project, "A2/H1.on"));
		post(simulation, project, "S1.switchManual", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		const double s1 = simulation.time();
		double s2 = -1;
		double a1Lit = -1;
		double a2Lit = -1;
		double a1Timed = -1;
		double a2Timed = -1;
		bool a2OffBeforeS2 = true;
		while (simulation.time() < 7.0 && a2Lit < 0)
		{
			if (s2 < 0 && simulation.time() >= 1.0 - step / 2)
			{
				post(simulation, project, "S2.switchManual", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
				s2 = simulation.time();
			}
			simulation.advance(step);
			if (a1Timed < 0 && flag(simulation, project, "A1/A3/T1.output"))
				a1Timed = simulation.time();
			if (a2Timed < 0 && flag(simulation, project, "A2/A3/T1.output"))
				a2Timed = simulation.time();
			if (a1Lit < 0 && flag(simulation, project, "A1/H1.on"))
				a1Lit = simulation.time();
			if (a2Lit < 0 && flag(simulation, project, "A2/H1.on"))
				a2Lit = simulation.time();
			a2OffBeforeS2 = a2OffBeforeS2 && (s2 >= 0 || !flag(simulation, project, "A2/H1.on"));
		}
		TEST_ASSERT(a2OffBeforeS2);
		TEST_ASSERT_M(std::abs(a1Timed - s1 - (2.0 + *pullIn)) <= step * 1.5, "A1 timed " + std::to_string(a1Timed - s1) + " s after S1");
		TEST_ASSERT_M(std::abs(a2Timed - s2 - (5.0 + *pullIn)) <= step * 1.5, "A2 timed " + std::to_string(a2Timed - s2) + " s after S2");
		TEST_ASSERT_M(a1Lit >= a1Timed && a1Lit - a1Timed <= step * 2.5, "A1 lit " + std::to_string(a1Lit - s1) + " s after S1");
		TEST_ASSERT_M(a2Lit >= a2Timed && a2Lit - a2Timed <= step * 2.5, "A2 lit " + std::to_string(a2Lit - s2) + " s after S2");
		TEST_ASSERT(a2Lit > a1Lit);
		TEST_ASSERT(flag(simulation, project, "A1/H1.on") && flag(simulation, project, "A1/A3/T1.output"));
		TEST_ASSERT(number(simulation, project, "A1/H1.X1") > 23.9);	// the supply's 24 V less the drop over two contacts
		TEST_ASSERT(simulation.frame()->log.empty());
	}

	// The examples replay their stimulus files through runCli: every expectation passes, and a second run
	// prints the identical result (same frames at every checkpoint and at the end).
	TEST_FUNCTION(refCliReplay)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace ReferenceTestHelpers;

		struct Run
		{
			QString project;
			QString stimuli;
			int expectations;
			QStringList watch;
		};
		const Run runs[] = {
			{ kLatchPath, kLatchStimuliPath, 10, { "K1.output", "M1.on", "T1.progress", "H1.on", "H1.X1", "G1.L+.i" } },
			{ kStarDeltaPath, kStarDeltaStimuliPath, 23, { "K1.output", "K2.output", "K3.output", "M1.on", "M1.mode", "M1.speed", "T1.progress", "M1.U1.i" } },
			{ kStarDeltaExamplePath, kStarDeltaExampleStimuliPath, 26, { "Q0.closed", "K1.output", "K3.output", "M1.mode", "M1.U1.i" } },
			// The T-195 demos: protective devices, AC measurement, timer relays.
			{ ":/examples/protection.csim", ":/examples/protection.stim.json", 28, { "F2.tripped", "F3.cause", "F4.cause", "M1.current" } },
			{ ":/examples/measurement.csim", ":/examples/measurement.stim.json", 19, { "P1.value", "P2.value", "M1.pf" } },
			{ ":/examples/timing.csim", ":/examples/timing.stim.json", 17, { "K1.output", "K2.output", "P3.on" } },
			// The M6 done-when (T-208): start, self-hold, the 2 s timer, stop, start and stop together.
			{ ":/examples/logic-contactor.csim", ":/examples/logic-contactor.stim.json", 14, { "Q1.output", "M1.on", "P1.on", "Q0.closed" } },
			// The T-209 logic examples: the truth table, five pulses and a reset, star then delta, one light cycle.
			{ ":/examples/logic-gates.csim", ":/examples/logic-gates.stim.json", 24, { "P1.on", "P5.on", "K6.OUT" } },
			{ ":/examples/logic-counter.csim", ":/examples/logic-counter.stim.json", 10, { "K3.CV", "K3.Q", "P1.on" } },
			{ ":/examples/logic-stardelta.csim", ":/examples/logic-stardelta.stim.json", 18, { "K1.output", "K2.output", "K3.output", "M1.mode", "K8.ET" } },
			{ ":/examples/logic-traffic.csim", ":/examples/logic-traffic.stim.json", 21, { "P1.on", "P2.on", "P3.on", "G1.OUT" } },
			{ kNestedPath, kNestedStimuliPath, 12, { "A1/H1.on", "A2/H1.on", "A1/A3/T1.progress", "A2/A3/T1.progress", "A2/H1.X1" } },
		};
		for (const Run& run : runs)
		{
			CliOptions options;
			options.project = run.project;
			options.stimuli = run.stimuli;
			options.time = 4.0;
			options.watch = run.watch;
			int exitCode = -1;
			const QString first = cliOutput(options, exitCode);
			TEST_ASSERT_M(exitCode == 0, first.toStdString());
			const QStringList lines = first.split('\n', Qt::SkipEmptyParts);
			TEST_COMPARE(int(lines.filter(QRegularExpression("^expect .*: pass$")).size()), run.expectations);
			TEST_ASSERT_M(!first.contains("FAIL") && first.endsWith("result pass\n"), first.toStdString());
			TEST_COMPARE(int(lines.filter(QRegularExpression("^signal ")).size()), int(run.watch.size()));
			int again = -1;
			TEST_ASSERT_M(cliOutput(options, again) == first && again == 0, run.project.toStdString());
		}
	}
};

TEST_INSTANTIATE(TST_reference);
