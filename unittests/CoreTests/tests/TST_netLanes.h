// @file TST_netLanes.h
// @brief Nets in the Scope (T-232, D-071) on the mixed logic fixture of TST_logicDomain: the notation `@SIG` (a net
// label, case-insensitive) and `@#<wire>` (a net without one) parse and format, every wire or label of a net gives one
// ref (netSignal()), renaming the label keeps the ref on its net (the text follows), nested blocks `A1/@#8`; scopeable()
// for a logic net yes, a power net and a logic bus net no; a saved net lane (kind `net`) round-trips; the runtime value
// and trace of a net lane are its logic net's.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_logicDomain.h"
#include "tests/TST_savedScope.h"

namespace NetLanesTestHelpers
{
	using namespace CircuitSimulator;

	// The net labels named `name` of `block`, by id.
	inline std::vector<Id> labelsNamed(const Definition& block, const char* name)
	{
		std::vector<Id> found;
		for (const Sheet& sheet : block.sheets())
			for (const Label& label : sheet.labels())
				if (label.name == QLatin1String(name))
					found.push_back(label.id());
		std::sort(found.begin(), found.end());
		return found;
	}

	// The wire of `block` whose first point is `point`; 0 when none.
	inline Id wireFrom(const Definition& block, const QPoint& point)
	{
		for (const Sheet& sheet : block.sheets())
			for (const Wire& wire : sheet.wires())
				if (!wire.points.empty() && wire.points.front() == point)
					return wire.id();
		return 0;
	}

	// A wire of the lamp loop (an electrical net): the first wire of the main sheet that is not `except`.
	inline Id powerWire(const Definition& block, Id sheet, Id except)
	{
		for (const Wire& wire : block.sheet(sheet)->wires())
			if (wire.id() != except)
				return wire.id();
		return 0;
	}
}

class TST_netLanes : public UnitTest::Test
{
	TEST_CLASS(TST_netLanes)
public:
	TST_netLanes()
		: Test("TST_netLanes")
	{
		ADD_TEST(TST_netLanes::notation);
		ADD_TEST(TST_netLanes::renameFollows);
		ADD_TEST(TST_netLanes::nestedPath);
		ADD_TEST(TST_netLanes::scopeableNets);
		ADD_TEST(TST_netLanes::savedRoundTrip);
		ADD_TEST(TST_netLanes::runtimeValue);
	}

private:
	TEST_FUNCTION(notation)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NetLanesTestHelpers;

		const LogicDomainTestHelpers::Mixed f = LogicDomainTestHelpers::mixed();
		const Project& project = f.project;
		const Definition& root = *project.definition(project.root);

		// A net without a net label: `@#<wire>`.
		const std::optional<SignalRef> wire = netSignal(project, project.root, {}, f.wireA);
		TEST_ASSERT(wire && wire->kind == SignalRef::Kind::Net && wire->instance == f.wireA && wire->path.empty());
		if (!wire)
			return;
		const QString wireText = QStringLiteral("@#") + QString::number(f.wireA);
		TEST_COMPARE(signalToText(project, project.root, *wire), wireText);
		SignalLookup back = signalFromText(project, project.root, wireText);
		TEST_ASSERT(back.ok() && back.ref == *wire);
		TEST_ASSERT(!wire->sampled());

		// A net label: `@SIG`, by the first label of that name; any element of the net gives the same ref.
		const std::vector<Id> sig = labelsNamed(root, "SIG");
		TEST_COMPARE(int(sig.size()), 2);
		if (sig.size() != 2)
			return;
		back = signalFromText(project, project.root, QStringLiteral("@SIG"));
		TEST_ASSERT(back.ok() && back.ref.kind == SignalRef::Kind::Net && back.ref.instance == sig.front());
		TEST_COMPARE(signalToText(project, project.root, back.ref), QString("@SIG"));
		TEST_ASSERT(signalFromText(project, project.root, QStringLiteral("@sig")).ref == back.ref);	// case-insensitive
		TEST_ASSERT(signalFromText(project, project.root, QStringLiteral(" @SIG ").trimmed()).ref == back.ref);
		const std::optional<SignalRef> second = netSignal(project, project.root, {}, sig.back());	// the label on the other sheet
		TEST_ASSERT(second && *second == back.ref);
		// `@#<label>` names the same net.
		TEST_ASSERT(signalFromText(project, project.root, QStringLiteral("@#") + QString::number(sig.back())).ref == back.ref);

		// Errors: an unknown name, a part id, an instance as `@#`.
		TEST_COMPARE(signalFromText(project, project.root, QStringLiteral("@NOPE")).diagnostics.front().code, QString("notation.unknownName"));
		TEST_ASSERT(!signalFromText(project, project.root, QStringLiteral("@#") + QString::number(f.k1)).ok());
		TEST_ASSERT(!netSignal(project, project.root, {}, f.k1));
		TEST_ASSERT(!signalFromText(project, project.root, QStringLiteral("@")).ok());
		// `@` inside a name is no net.
		TEST_ASSERT(!signalFromText(project, project.root, QStringLiteral("K1@SIG")).ok());
	}

	TEST_FUNCTION(renameFollows)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NetLanesTestHelpers;

		LogicDomainTestHelpers::Mixed f = LogicDomainTestHelpers::mixed();
		Definition& root = *f.project.definition(f.project.root);
		const std::vector<Id> sig = labelsNamed(root, "SIG");
		TEST_ASSERT(sig.size() == 2);
		if (sig.size() != 2)
			return;
		const SignalRef lane = signalFromText(f.project, f.project.root, QStringLiteral("@SIG")).ref;
		TEST_ASSERT(lane.instance == sig.front());

		// Both labels renamed: the ref is the same, its text the new name.
		root.label(sig.front())->name = QStringLiteral("CLK");
		root.label(sig.back())->name = QStringLiteral("CLK");
		TEST_COMPARE(signalToText(f.project, f.project.root, lane), QString("@CLK"));
		TEST_ASSERT(signalFromText(f.project, f.project.root, QStringLiteral("@CLK")).ref == lane);
		TEST_ASSERT(!signalFromText(f.project, f.project.root, QStringLiteral("@SIG")).ok());

		// A ref by a wire of the net (saved before the net had a label) shows the label's name.
		SignalRef byWire = lane;
		byWire.instance = f.wireA;	// another net: wire A has no label
		TEST_COMPARE(signalToText(f.project, f.project.root, byWire), QStringLiteral("@#") + QString::number(f.wireA));
		root.addLabel(f.mainSheet, LabelCompileTestHelpers::labelAt("A", 45, 10, Label::Kind::Net));	// on wire A
		TEST_COMPARE(signalToText(f.project, f.project.root, byWire), QString("@A"));
		const std::optional<SignalRef> canonical = netSignal(f.project, f.project.root, {}, f.wireA);
		TEST_ASSERT(canonical && canonical->instance != f.wireA && root.label(canonical->instance) != nullptr);

		// A label gone: its ref names nothing.
		TEST_ASSERT(root.remove(sig.front()));
		TEST_ASSERT(signalToText(f.project, f.project.root, lane).isEmpty());
	}

	TEST_FUNCTION(nestedPath)
	{
		TEST_START;
		using namespace CircuitSimulator;

		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(QStringLiteral(":/examples/nested.csim"), project, error));
		const SignalLookup a1 = signalFromText(project, project.root, QStringLiteral("A1/H1.on"));
		TEST_ASSERT(a1.ok() && a1.ref.path.size() == 1);
		if (!a1.ok() || a1.ref.path.size() != 1)
			return;
		const Instance* block = project.definition(project.root)->instance(a1.ref.path.front());
		const Definition* inner = block ? project.definitionOf(*block) : nullptr;
		TEST_ASSERT(inner && !inner->sheets().empty() && !inner->sheets().front().wires().empty());
		if (!inner || inner->sheets().empty() || inner->sheets().front().wires().empty())
			return;
		const Id wire = inner->sheets().front().wires().front().id();
		const std::optional<SignalRef> ref = netSignal(project, project.root, a1.ref.path, wire);
		TEST_ASSERT(ref && ref->path == a1.ref.path);
		if (!ref)
			return;
		const QString text = signalToText(project, project.root, *ref);
		TEST_ASSERT_M(text.startsWith(QLatin1String("A1/@#")), text.toStdString());
		TEST_ASSERT(signalFromText(project, project.root, text).ref == *ref);
		TEST_ASSERT(!signalFromText(project, project.root, QStringLiteral("A9/@#") + QString::number(wire)).ok());
		// The same wire id in the root is another net (or nothing).
		TEST_ASSERT(!(signalFromText(project, project.root, QStringLiteral("@#") + QString::number(wire)).ref == *ref));
	}

	TEST_FUNCTION(scopeableNets)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NetLanesTestHelpers;

		const LogicDomainTestHelpers::Mixed f = LogicDomainTestHelpers::mixed();
		const Project& project = f.project;
		const Definition& root = *project.definition(project.root);
		TEST_ASSERT(scopeable(project, project.root, *netSignal(project, project.root, {}, f.wireA)));
		TEST_ASSERT(scopeable(project, project.root, signalFromText(project, project.root, QStringLiteral("@SIG")).ref));
		// The lamp loop (a power net): no.
		const Id power = powerWire(root, f.mainSheet, f.wireA);
		TEST_ASSERT(power != 0);
		const SignalLookup powerNet = signalFromText(project, project.root, QStringLiteral("@#") + QString::number(power));
		TEST_ASSERT(powerNet.ok() && powerNet.ref.kind == SignalRef::Kind::Net);
		TEST_ASSERT(!scopeable(project, project.root, powerNet.ref));
		// The logic bus between the fan-outs: no.
		const Id bus = wireFrom(root, QPoint(28, 10));
		TEST_ASSERT(bus != 0);
		TEST_ASSERT(!scopeable(project, project.root, *netSignal(project, project.root, {}, bus)));
		// Nothing.
		SignalRef nothing;
		nothing.kind = SignalRef::Kind::Net;
		nothing.instance = 999999;
		TEST_ASSERT(!scopeable(project, project.root, nothing));
	}

	TEST_FUNCTION(savedRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;

		LogicDomainTestHelpers::Mixed f = LogicDomainTestHelpers::mixed();
		ScopeTrace net;
		net.kind = ScopeTrace::Kind::Net;
		net.instance = f.wireA;
		ScopeTrace nested = net;
		nested.path = { 5 };
		nested.alias = QStringLiteral("Takt");
		f.project.scope.traces = { net, nested };
		const QByteArray written = writeProject(f.project);
		TEST_ASSERT(written.contains("\"kind\": \"net\""));
		Project reread;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, reread, error), (error.code + QLatin1Char(' ') + error.arguments.join(' ')).toStdString());
		TEST_ASSERT(reread.scope == f.project.scope);
		// A net lane without its element is file.invalid.
		const QByteArray golden = SavedScopeTestHelpers::contentOf(SavedScopeTestHelpers::goldenPath());
		TEST_ASSERT(SavedScopeTestHelpers::refusal(SavedScopeTestHelpers::withScope(golden, "{ \"traces\": [ { \"kind\": \"net\" } ] }"))
						.startsWith(QLatin1String("file.invalid")));
		TEST_ASSERT(SavedScopeTestHelpers::refusal(SavedScopeTestHelpers::withScope(golden, "{ \"traces\": [ { \"kind\": \"net\", \"instance\": 7 } ] }")) == QLatin1String("read"));
	}

	TEST_FUNCTION(runtimeValue)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NetLanesTestHelpers;

		const LogicDomainTestHelpers::Mixed f = LogicDomainTestHelpers::mixed();
		const Project& project = f.project;
		const CompileResult compiled = compile(project, project.root);
		TEST_ASSERT_M(compiled.model != nullptr, CompileTestHelpers::codes(compiled));
		if (!compiled.model)
			return;
		Simulation simulation(compiled.model);
		const SignalRef net = *netSignal(project, project.root, {}, f.wireA);
		const auto outOf = [&project](Id gate) {
			SignalRef ref;
			ref.kind = SignalRef::Kind::Potential;
			ref.instance = gate;
			ref.pin = LogicDomainTestHelpers::pinNamed(project, LogicDomainTestHelpers::kGatePart, "OUT");
			return ref;
		};
		const SignalRef pin = outOf(f.k1);
		const SignalRef sig = signalFromText(project, project.root, QStringLiteral("@SIG")).ref;
		const SignalRef sigPin = outOf(f.k2);
		TEST_ASSERT(simulation.addTrace(net));
		TEST_ASSERT(simulation.addTrace(sig));
		TEST_ASSERT(simulation.addedTraces().empty());	// recorded anyway: nothing added
		simulation.advance(0.02);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		TEST_ASSERT(frame->logicNet(net) >= 0 && frame->logicNet(net) == frame->logicNet(pin));
		TEST_ASSERT(frame->logicNet(sig) >= 0 && frame->logicNet(sig) == frame->logicNet(sigPin) && frame->logicNet(sig) != frame->logicNet(net));
		TEST_ASSERT(frame->value(net).has_value() && frame->value(net) == frame->value(pin));
		TEST_ASSERT(frame->value(sig) == frame->value(sigPin));
		TEST_ASSERT(frame->trace(net) != nullptr && frame->trace(net) == frame->trace(pin));
		TEST_ASSERT(frame->value(project, project.root, QStringLiteral("@SIG")) == frame->value(sigPin));
		// The SIG label on the Logic sheet is the same net at runtime.
		const std::vector<Id> labels = labelsNamed(*project.definition(project.root), "SIG");
		TEST_ASSERT(compiled.model->elementNode({}, labels.front()) >= 0);
		TEST_COMPARE(compiled.model->logicNet(compiled.model->elementNode({}, labels.back())), frame->logicNet(sig));

		// A power net: a number (its potential), not recorded.
		const Id power = powerWire(*project.definition(project.root), f.mainSheet, f.wireA);
		const SignalRef powerNet = *netSignal(project, project.root, {}, power);
		TEST_ASSERT(!simulation.addTrace(powerNet));
		const std::optional<SignalValue> potential = frame->value(powerNet);
		TEST_ASSERT(potential && std::holds_alternative<double>(*potential));
		TEST_ASSERT(frame->trace(powerNet) == nullptr);
		SignalRef nothing = net;
		nothing.instance = 999999;
		TEST_ASSERT(!frame->value(nothing) && frame->logicNet(nothing) < 0);
	}
};

TEST_INSTANTIATE(TST_netLanes);
