// @file TST_logicEngine.h
// @brief Tests of the logic engine (T-197, D-065 Q1-Q3): value resolution, the truth tables of every gate kind with
// X and Z, a NOR latch that settles in delta cycles, an inverter ring that raises runtime.logicOscillation and runs
// on, two drivers that give X and runtime.logicConflict, independence of the component order, threaded = unthreaded,
// a snapshot round trip, the recording of every logic net (valueAt(frame.time) == frame.value) and the notation of
// logic pins. No sleeps, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_runner.h"
#include "tests/TST_snapshots.h"
#include <algorithm>
#include <functional>
#include <numeric>
#include <random>
#include <set>

namespace LogicEngineTestHelpers
{
	using namespace CircuitSimulator;

	inline const QUuid kGate1 = QUuid("00000000-0000-0000-0000-0000000197a1");	// one input
	inline const QUuid kGate2 = QUuid("00000000-0000-0000-0000-0000000197a2");	// two inputs
	inline const QUuid kGate3 = QUuid("00000000-0000-0000-0000-0000000197a3");	// three inputs
	inline const QUuid kClockPart = QUuid("00000000-0000-0000-0000-0000000197b1");
	inline const QUuid kRoot = QUuid("00000000-0000-0000-0000-0000000197c1");

	inline PinDecl logicPin(const QString& name, int x, int y)
	{
		PinDecl pin;
		pin.name = name;
		pin.designation = name;	// addressable by notation (U1.OUT)
		pin.position = QPoint(x, y);
		pin.domain = Keys::kLogic;
		pin.signalType = Keys::kBit;
		return pin;
	}

	// The y offset of input k (1-based) of a gate with `inputs` inputs: 1 input at 0; 2 at -1, 1; 3 at -2, 0, 2.
	inline int inputY(int k, int inputs)
	{
		return 2 * k - inputs - 1;
	}

	inline QUuid gateId(int inputs)
	{
		return inputs == 1 ? kGate1 : inputs == 2 ? kGate2 : kGate3;
	}

	// A gate part with `inputs` inputs IN1.. at (-2, inputY) and OUT at (2, 0); parameter kind (default and).
	inline Definition gateDefinition(int inputs)
	{
		Definition part(Definition::Kind::Part, gateId(inputs));
		part.behaviour = Keys::kGate;
		part.name = { { "en", QStringLiteral("Gate %1").arg(inputs) } };
		for (int k = 1; k <= inputs; ++k)
			part.addPin(logicPin(QStringLiteral("IN%1").arg(k), -2, inputY(k, inputs)));
		part.addPin(logicPin(QStringLiteral("OUT"), 2, 0));
		ParameterDecl kind;
		kind.key = Keys::kKind;
		kind.defaultValue = Keys::kAnd;
		part.parameters.push_back(kind);
		return part;
	}

	// A clock part: OUT at (2, 0), an optional enable EN at (-2, 0); tunable period and duty.
	inline Definition clockDefinition()
	{
		Definition part(Definition::Kind::Part, kClockPart);
		part.behaviour = Keys::kClock;
		part.name = { { "en", "Clock" } };
		part.addPin(logicPin(QStringLiteral("OUT"), 2, 0));
		for (const auto& [key, value] : { std::pair{ Keys::kPeriod, 1.0 }, std::pair{ Keys::kDuty, 0.5 } })
		{
			ParameterDecl parameter;
			parameter.key = key;
			parameter.defaultValue = value;
			parameter.tunable = true;
			part.parameters.push_back(parameter);
		}
		return part;
	}

	// A logic circuit on one root sheet. Parts are placed in call order (the component order of compile follows it).
	struct Circuit
	{
		Project project;
		Definition root{ Definition::Kind::Block, kRoot };
		Id sheet = 0;

		Circuit()
		{
			for (int inputs = 1; inputs <= 3; ++inputs)
				project.addDefinition(gateDefinition(inputs));
			project.addDefinition(clockDefinition());
			root.name = { { "en", "Logic" } };
			sheet = root.addSheet("Main");
		}

		Id place(const QUuid& part, int x, int y, const QString& tag)
		{
			Instance instance;
			instance.definition = part;
			instance.position = QPoint(x, y);
			const Id id = root.addInstance(sheet, instance);
			root.setDevice(id, root.addDevice(tag));
			return id;
		}

		// A gate at (x, y): IN k at (x - 2, y + inputY(k)), OUT at (x + 2, y).
		Id gate(const QString& kind, int inputs, int x, int y, const QString& tag)
		{
			const Id id = place(gateId(inputs), x, y, tag);
			root.instance(id)->parameters[Keys::kKind] = kind;
			return id;
		}

		// A clock at (x, y): OUT at (x + 2, y). duty 1 is a constant 1, duty 0 a constant 0.
		Id clock(int x, int y, const QString& tag, double period, double duty)
		{
			const Id id = place(kClockPart, x, y, tag);
			root.instance(id)->parameters[Keys::kPeriod] = period;
			root.instance(id)->parameters[Keys::kDuty] = duty;
			return id;
		}

		void label(const QString& name, QPoint at)
		{
			Label made;
			made.kind = Label::Kind::Net;
			made.name = name;
			made.position = at;
			root.addLabel(sheet, made);
		}

		void wire(std::vector<QPoint> points) { root.addWire(sheet, { {}, std::move(points) }); }

		Project finish() const
		{
			Project done = project;
			done.root = root.id();
			done.addDefinition(root);
			return done;
		}
	};

	// One step, then the frame published (step() alone does not publish).
	inline void stepOnce(Simulation& simulation)
	{
		simulation.step();
		simulation.advance(0);
	}

	// "0", "1", "X", "Z" or a number of a logic pin's value by notation; "none" when it names nothing.
	inline std::string valueText(const Frame& frame, const Project& project, const QString& notation)
	{
		const std::optional<SignalValue> value = frame.value(project, project.root, notation);
		if (!value)
			return "none";
		if (const bool* bit = std::get_if<bool>(&*value))
			return *bit ? "1" : "0";
		if (const QString* text = std::get_if<QString>(&*value))
			return text->toStdString();
		return std::to_string(std::get<double>(*value));
	}

	inline std::string valueText(const Frame& frame, const Project& project, const char* notation)
	{
		return valueText(frame, project, QString::fromLatin1(notation));
	}

	// Truth tables over the input values 0, 1, X and Z (an input reads Z as 0).
	inline std::string expected(const QString& kind, const std::vector<char>& inputs)
	{
		bool anyZero = false;
		bool anyOne = false;
		bool anyX = false;
		bool parity = false;
		for (char in : inputs)
		{
			if (in == 'X')
				anyX = true;
			else if (in == '1')
			{
				anyOne = true;
				parity = !parity;
			}
			else
				anyZero = true;	// 0 or Z
		}
		std::string result;
		if (kind == Keys::kAnd || kind == Keys::kNand)
			result = anyZero ? "0" : anyX ? "X" : "1";
		else if (kind == Keys::kOr || kind == Keys::kNor)
			result = anyOne ? "1" : anyX ? "X" : "0";
		else if (kind == Keys::kXor)
			result = anyX ? "X" : parity ? "1" : "0";
		else	// not
			result = inputs.front() == 'X' ? "X" : inputs.front() == '1' ? "0" : "1";
		if ((kind == Keys::kNand || kind == Keys::kNor) && result != "X")
			result = result == "1" ? "0" : "1";
		return result;
	}

	// SetParameter stimulus.
	inline Stimulus preset(const Project& project, const char* tag, const QString& key, double amount, double time)
	{
		Stimulus stimulus;
		stimulus.time = time;
		stimulus.target = SimulationTestHelpers::partOf(project, (std::string(tag) + ".OUT").c_str());
		stimulus.action = key;
		stimulus.kind = Stimulus::Kind::SetParameter;
		stimulus.amount = amount;
		return stimulus;
	}

	inline int active(const Frame& frame, const char* code)
	{
		return int(std::count_if(frame.active.begin(), frame.active.end(), [code](const Diagnostic& d) { return d.code == code; }));
	}

	// The mixed fixture of the order and threading tests: a NOR latch (S from clock CS, R from clock CR) driving a chain
	// of every gate kind, a 5 ms clock CK into an xor with the latch output, a three-inverter ring and a conflicting net
	// (CA high, CB low) read by an and gate. `order`: the order in which the parts are placed (a permutation of 0..11).
	inline Project mixedCircuit(const std::vector<int>& order)
	{
		Circuit c;
		const std::vector<std::function<void()>> parts = {
			[&] { c.clock(0, 10, "CS", 1, 1); },	// OUT (2, 10): S
			[&] { c.clock(0, 20, "CR", 1, 0); },	// OUT (2, 20): R
			[&] { c.gate(Keys::kNor, 2, 10, 12, "Q1"); },	// IN1 (8, 11) = R, IN2 (8, 13) = QN; OUT (12, 12) = Q
			[&] { c.gate(Keys::kNor, 2, 10, 18, "Q2"); },	// IN1 (8, 17) = S, IN2 (8, 19) = Q; OUT (12, 18) = QN
			[&] { c.gate(Keys::kNand, 2, 20, 12, "U1"); },	// Q, CK
			[&] { c.gate(Keys::kXor, 2, 26, 12, "U2"); },	// U1, CK
			[&] { c.gate(Keys::kNot, 1, 32, 12, "U3"); },	// U2
			[&] { c.clock(0, 30, "CK", 0.005, 0.4); },	// OUT (2, 30): CK
			[&] { c.gate(Keys::kNot, 1, 10, 40, "R1"); },	// ring R1 -> R2 -> R3 -> R1
			[&] { c.gate(Keys::kNot, 1, 16, 40, "R2"); },
			[&] { c.gate(Keys::kNot, 1, 22, 40, "R3"); },
			[&] {
				c.clock(0, 50, "CA", 1, 1);
				c.clock(0, 54, "CB", 1, 0);
				c.gate(Keys::kAnd, 2, 10, 52, "U4");
			},
		};
		for (int k : order)
			parts[std::size_t(k)]();
		// Latch: S, R, Q, QN by labels.
		c.label("S", QPoint(2, 10));
		c.label("S", QPoint(8, 17));
		c.label("R", QPoint(2, 20));
		c.label("R", QPoint(8, 11));
		c.label("Q", QPoint(12, 12));
		c.label("Q", QPoint(8, 19));
		c.label("QN", QPoint(12, 18));
		c.label("QN", QPoint(8, 13));
		c.label("CK", QPoint(2, 30));
		c.label("Q", QPoint(18, 11));
		c.label("CK", QPoint(18, 13));
		c.label("CK", QPoint(24, 13));
		c.wire({ QPoint(22, 12), QPoint(23, 12), QPoint(23, 11), QPoint(24, 11) });
		c.wire({ QPoint(28, 12), QPoint(30, 12) });
		// Ring.
		c.wire({ QPoint(12, 40), QPoint(14, 40) });
		c.wire({ QPoint(18, 40), QPoint(20, 40) });
		c.wire({ QPoint(24, 40), QPoint(26, 40), QPoint(26, 44), QPoint(6, 44), QPoint(6, 40), QPoint(8, 40) });
		// Conflict: CA and CB on one net, read by U4.IN1; U4.IN2 = S.
		c.label("C", QPoint(2, 50));
		c.label("C", QPoint(2, 54));
		c.label("C", QPoint(8, 51));
		c.label("S", QPoint(8, 53));
		return c.finish();
	}

	// The stimuli of the mixed fixture: S released at 10 ms (the latch holds), R pulsed 20 - 30 ms (reset), S again at
	// 40 ms, CB raised to 1 at 50 ms (the conflict clears).
	inline std::vector<Stimulus> mixedStimuli(const Project& project)
	{
		return { preset(project, "CS", Keys::kDuty, 0, 0.010), preset(project, "CR", Keys::kDuty, 1, 0.020),
				 preset(project, "CR", Keys::kDuty, 0, 0.030), preset(project, "CS", Keys::kDuty, 1, 0.040),
				 preset(project, "CS", Keys::kDuty, 0, 0.045), preset(project, "CB", Keys::kDuty, 1, 0.050) };
	}

	inline const char* const kMixedPins[] = { "CS.OUT", "CR.OUT", "Q1.OUT", "Q2.OUT", "U1.OUT", "U2.OUT", "U3.OUT", "CK.OUT",
											  "R1.OUT", "R2.OUT", "R3.OUT", "CA.OUT", "CB.OUT", "U4.OUT", "U4.IN1" };

	// One line per step to `end`: the values of kMixedPins and the active conditions with their part's tag (sorted).
	inline std::vector<std::string> mixedRun(const Project& project, const std::shared_ptr<const RuntimeModel>& model, double end)
	{
		std::vector<std::string> lines;
		Simulation simulation(model);
		for (const Stimulus& stimulus : mixedStimuli(project))
			simulation.post(stimulus);
		const Definition& root = *project.definition(project.root);
		while (simulation.time() < end - 1e-9)
		{
			stepOnce(simulation);
			const std::shared_ptr<const Frame> frame = simulation.frame();
			std::string line = std::to_string(frame->time) + ":";
			for (const char* pin : kMixedPins)
				line += " " + valueText(*frame, project, pin);
			std::vector<std::string> conditions;
			for (const Diagnostic& d : frame->active)
			{
				const Instance* part = d.locations.empty() ? nullptr : root.instance(d.locations.front().element);
				const Device* device = part ? root.device(part->device()) : nullptr;
				conditions.push_back(d.code.toStdString() + "@" + (device ? device->tag.toStdString() : "?") + "(" + d.arguments.join(',').toStdString() + ")");
			}
			std::sort(conditions.begin(), conditions.end());
			for (const std::string& condition : conditions)
				line += " " + condition;
			lines.push_back(line);
		}
		return lines;
	}
}

class TST_logicEngine : public UnitTest::Test
{
	TEST_CLASS(TST_logicEngine)
public:
	TST_logicEngine()
		: Test("TST_logicEngine")
	{
		ADD_TEST(TST_logicEngine::resolution);
		ADD_TEST(TST_logicEngine::truthTables);
		ADD_TEST(TST_logicEngine::norLatchSettles);
		ADD_TEST(TST_logicEngine::inverterRingOscillates);
		ADD_TEST(TST_logicEngine::twoDriversConflict);
		ADD_TEST(TST_logicEngine::clock);
		ADD_TEST(TST_logicEngine::orderIndependent);
		ADD_TEST(TST_logicEngine::threadedSameAsUnthreaded);
		ADD_TEST(TST_logicEngine::snapshotRoundTrip);
		ADD_TEST(TST_logicEngine::recordingMatchesFrames);
		ADD_TEST(TST_logicEngine::notation);
	}

private:
	// Resolve (D-065 Q3): Z drivers do not count, none left is Z; equal known values give the value; an X driver gives X
	// without a conflict; two different known values give X with a conflict. Read: Z as 0 of the type. toSignal.
	TEST_FUNCTION(resolution)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using V = LogicValue;

		bool conflict = true;
		TEST_ASSERT(Logic::resolve(std::vector<V>{}, &conflict).isZ() && !conflict);
		TEST_ASSERT(Logic::resolve({ V::z(), V::z() }, &conflict).isZ() && !conflict);
		TEST_ASSERT(Logic::resolve({ V::z(), V::bit(true) }, &conflict) == V::bit(true) && !conflict);
		TEST_ASSERT(Logic::resolve({ V::bit(true), V::bit(true) }, &conflict) == V::bit(true) && !conflict);
		TEST_ASSERT(Logic::resolve({ V::bit(true), V::x() }, &conflict).isX() && !conflict);
		TEST_ASSERT(Logic::resolve({ V::bit(true), V::bit(false) }, &conflict).isX() && conflict);
		TEST_ASSERT(Logic::resolve({ V::fromInt(3), V::z(), V::fromInt(4) }, &conflict).isX() && conflict);
		TEST_ASSERT(Logic::resolve({ V::fromReal(2.5), V::fromReal(2.5) }, &conflict) == V::fromReal(2.5) && !conflict);
		TEST_ASSERT(V::fromReal(std::nan("")) == V::fromReal(std::nan("")));
		TEST_ASSERT(V::bit(true) != V::fromInt(1));

		TEST_ASSERT(Logic::read(V::z(), Keys::kBit) == V::bit(false));
		TEST_ASSERT(Logic::read(V::z(), Keys::kInt) == V::fromInt(0));
		TEST_ASSERT(Logic::read(V::z(), Keys::kReal) == V::fromReal(0));
		TEST_ASSERT(Logic::read(V::x(), Keys::kBit).isX());

		TEST_ASSERT(Logic::toSignal(V::bit(true)) == LiteralValue(true));
		TEST_ASSERT(Logic::toSignal(V::fromInt(-7)) == LiteralValue(-7.0));
		TEST_ASSERT(Logic::toSignal(V::x()) == LiteralValue(QStringLiteral("X")));
		TEST_ASSERT(Logic::toSignal(V::z()) == LiteralValue(QStringLiteral("Z")));
	}

	// Every gate kind over every pair of 0, 1, X and Z (not: each single value), and three-input gates over 0 and 1:
	// the output as the truth table says, settled in the first step. The constant nets come from clocks (duty 1 or 0),
	// X from two clocks that clash, Z from a net nobody drives.
	TEST_FUNCTION(truthTables)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		Circuit c;
		c.clock(0, 2, "C0", 1, 0);
		c.clock(0, 6, "C1", 1, 1);
		c.clock(0, 10, "XA", 1, 1);
		c.clock(0, 14, "XB", 1, 0);
		c.label("V0", QPoint(2, 2));
		c.label("V1", QPoint(2, 6));
		c.label("VX", QPoint(2, 10));
		c.label("VX", QPoint(2, 14));
		const auto netOf = [](char value) { return QStringLiteral("V") + QChar::fromLatin1(value); };	// VZ: undriven

		struct Row
		{
			QString tag;
			QString kind;
			std::vector<char> inputs;
		};
		std::vector<Row> rows;
		const char values[] = { '0', '1', 'X', 'Z' };
		const QString kinds[] = { Keys::kAnd, Keys::kOr, Keys::kXor, Keys::kNand, Keys::kNor };
		int y = 20;
		for (const QString& kind : kinds)
			for (char a : values)
				for (char b : values)
					rows.push_back({ QStringLiteral("U%1").arg(rows.size() + 1), kind, { a, b } });
		for (char a : values)
			rows.push_back({ QStringLiteral("U%1").arg(rows.size() + 1), Keys::kNot, { a } });
		for (const QString& kind : kinds)
			for (int bits = 0; bits < 8; ++bits)
				rows.push_back({ QStringLiteral("U%1").arg(rows.size() + 1), kind,
								 { bits & 1 ? '1' : '0', bits & 2 ? '1' : '0', bits & 4 ? '1' : '0' } });
		for (const Row& row : rows)
		{
			const int inputs = int(row.inputs.size());
			c.gate(row.kind, inputs, 10, y, row.tag);
			for (int k = 1; k <= inputs; ++k)
				c.label(netOf(row.inputs[std::size_t(k - 1)]), QPoint(8, y + inputY(k, inputs)));
			y += 8;
		}
		const Project project = c.finish();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		stepOnce(simulation);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		for (const Row& row : rows)
		{
			const std::string got = valueText(*frame, project, row.tag + ".OUT");
			const std::string want = expected(row.kind, row.inputs);
			TEST_ASSERT_M(got == want, row.kind.toStdString() + "(" + std::string(row.inputs.begin(), row.inputs.end()) + ") = " + got + ", want " + want);
		}
		// The nets as they are: VZ is Z (no driver), VX is X.
		const Row& zz = rows[15];	// and(Z, Z)
		TEST_COMPARE(valueText(*frame, project, zz.tag + ".IN1"), std::string("Z"));
		TEST_COMPARE(valueText(*frame, project, "XA.OUT"), std::string("X"));
		// A second step changes nothing.
		stepOnce(simulation);
		for (const Row& row : rows)
			TEST_ASSERT(valueText(*simulation.frame(), project, row.tag + ".OUT") == expected(row.kind, row.inputs));
	}

	// A NOR latch: set (S) at the start, released at 10 ms (holds), reset (R) at 20 ms, released at 30 ms (holds).
	// Every change settles through the delta cycles of the step that applies it: Q and QN change at the same trace
	// time as the input; no oscillation, no conflict.
	TEST_FUNCTION(norLatchSettles)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		Circuit c;
		c.clock(0, 10, "CS", 1, 1);
		c.clock(0, 20, "CR", 1, 0);
		c.gate(Keys::kNor, 2, 10, 12, "Q1");	// R, QN -> Q
		c.gate(Keys::kNor, 2, 10, 18, "Q2");	// S, Q -> QN
		c.label("S", QPoint(2, 10));
		c.label("S", QPoint(8, 17));
		c.label("R", QPoint(2, 20));
		c.label("R", QPoint(8, 11));
		c.label("Q", QPoint(12, 12));
		c.label("Q", QPoint(8, 19));
		c.label("QN", QPoint(12, 18));
		c.label("QN", QPoint(8, 13));
		const Project project = c.finish();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		for (const Stimulus& stimulus : { preset(project, "CS", Keys::kDuty, 0, 0.010), preset(project, "CR", Keys::kDuty, 1, 0.020),
										  preset(project, "CR", Keys::kDuty, 0, 0.030) })
			simulation.post(stimulus);

		stepOnce(simulation);
		TEST_COMPARE(valueText(*simulation.frame(), project, "Q1.OUT"), std::string("1"));	// set in the first step
		TEST_COMPARE(valueText(*simulation.frame(), project, "Q2.OUT"), std::string("0"));
		simulation.advance(0.015 - simulation.time());
		TEST_COMPARE(valueText(*simulation.frame(), project, "CS.OUT"), std::string("0"));
		TEST_COMPARE(valueText(*simulation.frame(), project, "Q1.OUT"), std::string("1"));	// holds
		simulation.advance(0.025 - simulation.time());
		TEST_COMPARE(valueText(*simulation.frame(), project, "Q1.OUT"), std::string("0"));	// reset
		TEST_COMPARE(valueText(*simulation.frame(), project, "Q2.OUT"), std::string("1"));
		simulation.advance(0.040 - simulation.time());
		const std::shared_ptr<const Frame> frame = simulation.frame();
		TEST_COMPARE(valueText(*frame, project, "Q1.OUT"), std::string("0"));	// holds
		TEST_COMPARE(valueText(*frame, project, "Q2.OUT"), std::string("1"));
		TEST_ASSERT(frame->active.empty());
		TEST_COMPARE(SimulationTestHelpers::count(*frame, LogEntry::Kind::Raised, "runtime.logicOscillation"), 0);

		// Same step: R rose in the step to 21 ms, Q fell and QN rose in that step too.
		const Trace* r = frame->trace(SimulationTestHelpers::refOf(project, "CR.OUT"));
		const Trace* q = frame->trace(SimulationTestHelpers::refOf(project, "Q1.OUT"));
		const Trace* qn = frame->trace(SimulationTestHelpers::refOf(project, "Q2.OUT"));
		TEST_ASSERT(r && q && qn);
		if (!r || !q || !qn)
			return;
		const auto changeAfter = [](const Trace& trace, double time) {
			const TracePoint* point = trace.after(time);
			return point != trace.end() ? point->time : -1.0;
		};
		TEST_ASSERT(changeAfter(*r, 0.015) > 0.019);
		TEST_COMPARE_F(changeAfter(*q, 0.015), changeAfter(*r, 0.015), 1e-12);
		TEST_COMPARE_F(changeAfter(*qn, 0.015), changeAfter(*r, 0.015), 1e-12);
	}

	// A ring of three inverting gates (R1 a nand enabled by EN, R2 and R3 inverters) settles while EN is 0. From 5 ms
	// (EN 1) it never settles: after 64 delta cycles each step ends with the last values, runtime.logicOscillation is
	// raised once (error, argument 64) at each of the three ring members and stays active, and the run goes on: time
	// advances and the ring's values move from step to step.
	TEST_FUNCTION(inverterRingOscillates)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		Circuit c;
		c.gate(Keys::kNand, 2, 10, 10, "R1");	// IN1 (8, 9) = R3, IN2 (8, 11) = EN
		c.gate(Keys::kNot, 1, 16, 10, "R2");
		c.gate(Keys::kNot, 1, 22, 10, "R3");
		c.clock(0, 20, "CE", 1, 0);
		c.wire({ QPoint(12, 10), QPoint(14, 10) });
		c.wire({ QPoint(18, 10), QPoint(20, 10) });
		c.wire({ QPoint(24, 10), QPoint(26, 10), QPoint(26, 14), QPoint(6, 14), QPoint(6, 9), QPoint(8, 9) });
		c.label("EN", QPoint(2, 20));
		c.label("EN", QPoint(8, 11));
		const Project project = c.finish();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		simulation.post(preset(project, "CE", Keys::kDuty, 1, 0.005));
		simulation.advance(0.005);
		std::shared_ptr<const Frame> frame = simulation.frame();
		TEST_ASSERT(frame->active.empty());
		TEST_COMPARE(valueText(*frame, project, "R1.OUT") + valueText(*frame, project, "R2.OUT") + valueText(*frame, project, "R3.OUT"), std::string("101"));

		stepOnce(simulation);
		frame = simulation.frame();
		TEST_COMPARE(active(*frame, "runtime.logicOscillation"), 3);
		for (const Diagnostic& d : frame->active)
		{
			TEST_COMPARE(d.code, QString("runtime.logicOscillation"));
			TEST_ASSERT(d.severity == Diagnostic::Severity::Error);
			TEST_COMPARE(d.arguments, QStringList({ "64" }));
		}
		std::set<std::string> seen;
		for (int k = 0; k < 20; ++k)
		{
			stepOnce(simulation);
			const std::shared_ptr<const Frame> now = simulation.frame();
			seen.insert(valueText(*now, project, "R1.OUT") + valueText(*now, project, "R2.OUT") + valueText(*now, project, "R3.OUT"));
			TEST_ASSERT(active(*now, "runtime.logicOscillation") == 3);
		}
		frame = simulation.frame();
		TEST_COMPARE_F(frame->time, 0.026, 1e-9);
		TEST_ASSERT_M(seen.size() > 1, "the ring stopped changing");
		TEST_COMPARE(SimulationTestHelpers::count(*frame, LogEntry::Kind::Raised, "runtime.logicOscillation"), 3);	// once each, not per step
		TEST_COMPARE(SimulationTestHelpers::count(*frame, LogEntry::Kind::Cleared, "runtime.logicOscillation"), 0);
	}


	// Two clocks drive one net, one 1, one 0: the net is X, runtime.logicConflict (error, the two values) is active at
	// both clocks, a reader sees X. When the low clock goes to 1 the conflict clears at both and the net is 1.
	TEST_FUNCTION(twoDriversConflict)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		Circuit c;
		c.clock(0, 10, "CA", 1, 1);
		c.clock(0, 14, "CB", 1, 0);
		c.gate(Keys::kOr, 2, 10, 12, "U1");	// IN1 = the net, IN2 open (0)
		c.label("N", QPoint(2, 10));
		c.label("N", QPoint(2, 14));
		c.label("N", QPoint(8, 11));
		const Project project = c.finish();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		simulation.post(preset(project, "CB", Keys::kDuty, 1, 0.005));
		stepOnce(simulation);
		std::shared_ptr<const Frame> frame = simulation.frame();
		TEST_COMPARE(valueText(*frame, project, "CA.OUT"), std::string("X"));
		TEST_COMPARE(valueText(*frame, project, "U1.OUT"), std::string("X"));	// or(X, 0)
		TEST_COMPARE(active(*frame, "runtime.logicConflict"), 2);
		for (const Diagnostic& d : frame->active)
		{
			TEST_ASSERT(d.severity == Diagnostic::Severity::Error);
			TEST_ASSERT_M(d.arguments == QStringList({ "0", "1" }), d.arguments.join(',').toStdString());
		}
		simulation.advance(0.010 - simulation.time());
		frame = simulation.frame();
		TEST_COMPARE(valueText(*frame, project, "CA.OUT"), std::string("1"));
		TEST_COMPARE(valueText(*frame, project, "U1.OUT"), std::string("1"));
		TEST_COMPARE(active(*frame, "runtime.logicConflict"), 0);
		TEST_COMPARE(SimulationTestHelpers::count(*frame, LogEntry::Kind::Raised, "runtime.logicConflict"), 2);
		TEST_COMPARE(SimulationTestHelpers::count(*frame, LogEntry::Kind::Cleared, "runtime.logicConflict"), 2);
	}

	// The clock: high for duty x period of each period in whole steps, starting high; a tunable period.
	TEST_FUNCTION(clock)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		Circuit c;
		c.clock(0, 10, "CK", 0.004, 0.25);	// 4 steps: 1 high, 3 low
		const Project project = c.finish();
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		simulation.post(preset(project, "CK", Keys::kPeriod, 0.002, 0.008));	// from step 9: 2 steps, 0.5 step high -> rounds
		std::string pattern;
		for (int k = 0; k < 12; ++k)
		{
			stepOnce(simulation);
			pattern += valueText(*simulation.frame(), project, "CK.OUT");
		}
		// Steps 1-8 period 4 (1000 1000); then period 2, duty 0.25 -> llround(0.5) = 1 high step: 10 10 (the count
		// goes on modulo the new period).
		TEST_COMPARE(pattern, std::string("100010001010"));
	}

	// The same circuit with its parts placed in shuffled orders (other component numbers, other net numbers) gives the
	// same values and conditions in every step.
	TEST_FUNCTION(orderIndependent)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		std::vector<int> order(12);
		std::iota(order.begin(), order.end(), 0);
		const Project reference = mixedCircuit(order);
		const std::shared_ptr<const RuntimeModel> referenceModel = SimulationTestHelpers::compiled(reference);
		TEST_ASSERT(referenceModel != nullptr);
		if (!referenceModel)
			return;
		const std::vector<std::string> expectedLines = mixedRun(reference, referenceModel, 0.06);
		TEST_COMPARE(expectedLines.size(), std::size_t(60));
		// Sanity of the fixture: the latch resets, the ring oscillates, the conflict comes and goes.
		const auto contains = [&](const std::string& what) {
			return std::any_of(expectedLines.begin(), expectedLines.end(), [&](const std::string& line) { return line.find(what) != std::string::npos; });
		};
		TEST_ASSERT(contains("runtime.logicOscillation@R"));
		TEST_ASSERT(contains("runtime.logicConflict@CA(0,1)") && contains("runtime.logicConflict@CB(0,1)"));
		TEST_ASSERT(expectedLines.back().find("runtime.logicConflict") == std::string::npos);

		std::mt19937 random(197);
		for (int k = 0; k < 5; ++k)
		{
			std::shuffle(order.begin(), order.end(), random);
			const Project shuffled = mixedCircuit(order);
			const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(shuffled);
			TEST_ASSERT(model != nullptr);
			if (!model)
				continue;
			const std::vector<std::string> lines = mixedRun(shuffled, model, 0.06);
			TEST_ASSERT(lines.size() == expectedLines.size());
			for (std::size_t n = 0; n < lines.size() && n < expectedLines.size(); ++n)
				TEST_ASSERT_M(lines[n] == expectedLines[n], "order " + std::to_string(k) + " step " + std::to_string(n) + ": " + lines[n] + " <> " + expectedLines[n]);
		}
	}

	// The SimulationRunner gives the same frames (logic values included) threaded and unthreaded.
	TEST_FUNCTION(threadedSameAsUnthreaded)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		std::vector<int> order(12);
		std::iota(order.begin(), order.end(), 0);
		const Project project = mixedCircuit(order);
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		const auto run = [&](bool threaded) {
			std::vector<std::string> frames;
			SimulationRunner runner(model, threaded);
			runner.setListener([&frames](const std::shared_ptr<const Frame>& frame) { frames.push_back(SnapshotTestHelpers::fullDump(*frame)); });
			runner.setSpeed(SimulationRunner::asFastAsPossible);
			for (const Stimulus& stimulus : mixedStimuli(project))
				runner.post(stimulus);
			runner.runUntil(0.06);
			frames.push_back(runner.wait(RunnerTestHelpers::kTimeout) ? "until 0.06" : "timeout");
			return frames;
		};
		const std::vector<std::string> reference = run(false);
		TEST_ASSERT(!reference.empty() && reference.back() == "until 0.06");
		for (int k = 0; k < 5; ++k)
			TEST_ASSERT_M(run(true) == reference, "iteration " + std::to_string(k));
	}

	// Snapshot in the middle of the mixed run (latch reset pending, ring oscillating, conflict active), run on, restore,
	// run on again: the same frames bit for bit, logic values and traces included.
	TEST_FUNCTION(snapshotRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		std::vector<int> order(12);
		std::iota(order.begin(), order.end(), 0);
		const Project project = mixedCircuit(order);
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		for (const double at : { 0.0155, 0.0205, 0.047 })
		{
			std::shared_ptr<const Frame> last;
			const std::string failure = SnapshotTestHelpers::repeatAfterRestore(model, mixedStimuli(project), at, 0.06, &last);
			TEST_ASSERT_M(failure.empty(), std::to_string(at) + ": " + failure);
			if (last)
				TEST_COMPARE(valueText(*last, project, "Q1.OUT"), std::string("1"));	// set again at 40 ms
		}
	}

	// Every logic net is recorded from the start, one point per change: for every logic pin and every step, the trace
	// of its net at the frame's time holds the frame's value; the trace has no two equal points in a row.
	TEST_FUNCTION(recordingMatchesFrames)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		std::vector<int> order(12);
		std::iota(order.begin(), order.end(), 0);
		const Project project = mixedCircuit(order);
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		std::vector<SignalRef> refs;
		for (const char* pin : kMixedPins)
			refs.push_back(SimulationTestHelpers::refOf(project, pin));
		Simulation simulation(model);
		for (const Stimulus& stimulus : mixedStimuli(project))
			simulation.post(stimulus);
		TEST_COMPARE(simulation.frame()->logicTraces.size(), model->logicNets.size());
		int mismatches = 0;
		for (int step = 0; step < 60; ++step)
		{
			stepOnce(simulation);
			const std::shared_ptr<const Frame> frame = simulation.frame();
			TEST_COMPARE(frame->logicValues.size(), model->logicNets.size());
			for (std::size_t k = 0; k < refs.size(); ++k)
			{
				const Trace* trace = frame->trace(refs[k]);
				const std::optional<SignalValue> value = frame->value(refs[k]);
				const std::optional<LiteralValue> recorded = trace ? trace->valueAt(frame->time) : std::nullopt;
				if (!trace || !value || !recorded || *recorded != *value)
					++mismatches;
			}
			for (std::size_t n = 0; n < frame->logicValues.size(); ++n)
				if (frame->logicTraces[n].empty() || frame->logicTraces[n].back().value != Logic::toSignal(frame->logicValues[n]))
					++mismatches;
		}
		TEST_COMPARE(mismatches, 0);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		for (const Trace& trace : frame->logicTraces)
			for (std::size_t k = 1; k < trace.size(); ++k)
				TEST_ASSERT(trace[k].value != trace[k - 1].value && trace[k].time > trace[k - 1].time);
		// The electrical traces keep their layout: one per signal-table entry, none added.
		TEST_COMPARE(frame->traces.size(), model->signalTable.size());
		TEST_ASSERT(simulation.addTrace(refs[2]));	// a logic pin is recorded already: nothing added
		stepOnce(simulation);
		TEST_COMPARE(simulation.frame()->traces.size(), model->signalTable.size());
		TEST_ASSERT(simulation.frame()->addedTraces.empty());
	}

	// Notation of logic pins: `U1.OUT` names the net value (kind Potential); `.u`, `.i` and measurements are refused on
	// a logic pin and on a part with logic pins only; signalToText gives the short form back.
	TEST_FUNCTION(notation)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicEngineTestHelpers;

		Circuit c;
		c.gate(Keys::kAnd, 2, 10, 10, "U1");
		const Project project = c.finish();
		const SignalLookup out = signalFromText(project, project.root, QStringLiteral("U1.OUT"));
		TEST_ASSERT(out.ok() && out.ref.kind == SignalRef::Kind::Potential);
		TEST_COMPARE(signalToText(project, project.root, out.ref), QString("U1.OUT"));
		for (const char* refused : { "U1.OUT.u", "U1.OUT.i", "U1.OUT.p", "U1.OUT.pf", "U1.p", "U1.i", "U1.u" })
		{
			const SignalLookup lookup = signalFromText(project, project.root, QString::fromLatin1(refused));
			TEST_ASSERT_M(!lookup.ok() && !lookup.diagnostics.empty() && lookup.diagnostics.front().code == "notation.unknownName", refused);
		}
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		stepOnce(simulation);
		TEST_COMPARE(valueText(*simulation.frame(), project, "U1.OUT"), std::string("0"));	// and(0, 0): open inputs
		TEST_COMPARE(valueText(*simulation.frame(), project, "U1.IN1"), std::string("Z"));
	}
};
TEST_INSTANTIATE(TST_logicEngine);
