// @file TST_parameterResolution.h
// @brief Tests of per-instance parameter resolution in compile (T-072): one block "Delay" placed twice with its own
// delay gives each timer its own preset (in the model and in a timing run), formulas through two levels, formula
// defaults, and the compile errors compile.unknownVariable, compile.formulaError and compile.notInteger.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockCompile.h"

namespace ParameterResolutionTestHelpers
{
	using namespace CircuitSimulator;
	using BlockCompileTestHelpers::Block;

	inline ParameterDecl numberParameter(const char* key, ParameterValue defaultValue)
	{
		ParameterDecl decl;
		decl.key = QString::fromLatin1(key);
		decl.defaultValue = std::move(defaultValue);
		decl.unit = QStringLiteral("s");
		return decl;
	}

	// The block "Delay" with the parameter `delay` (default 1 s): its ports P and N feed the on-delay timer T1 at
	// (6, 10), whose preset is the formula `presetFormula`; the timer's contact T1 at (14, 10) switches the lamp H1 at
	// (14, 16). `inner` is the timer.
	inline Block addDelay(Project& project, const QString& presetFormula = QStringLiteral("delay"))
	{
		using LibraryTestHelpers::stableId;
		using ModelTestHelpers::instanceOf;
		using ModelTestHelpers::wireThrough;
		Block delay;
		Definition definition = BlockCompileTestHelpers::withPorts("Delay", delay);
		definition.parameters = { numberParameter("delay", 1.0) };
		Instance timer = instanceOf(stableId("ton"), 6, 10);
		timer.parameters[Keys::kPreset] = Formula{ presetFormula };
		delay.inner = definition.addInstance(delay.sheet, timer);
		const Id t1 = definition.addDevice(QStringLiteral("T1"));
		definition.setDevice(delay.inner, t1);
		definition.setDevice(definition.addInstance(delay.sheet, instanceOf(stableId("no"), 14, 10)), t1);
		definition.setDevice(definition.addInstance(delay.sheet, instanceOf(stableId("lamp"), 14, 16)), definition.addDevice(QStringLiteral("H1")));
		definition.addWire(delay.sheet, wireThrough({ QPoint(2, 8), QPoint(14, 8) }));
		definition.addWire(delay.sheet, wireThrough({ QPoint(2, 12), QPoint(6, 12) }));
		definition.addWire(delay.sheet, wireThrough({ QPoint(6, 12), QPoint(6, 20), QPoint(14, 20), QPoint(14, 18) }));
		definition.addWire(delay.sheet, wireThrough({ QPoint(14, 12), QPoint(14, 14) }));
		project.addDefinition(definition);
		return delay;
	}

	inline Project parts()
	{
		return BlockInterfaceTestHelpers::withLibraryParts({ "port_in", "lamp", "supply", "ton", "no" });
	}

	// The supply G1 feeding Delay twice: A1 with `first`, A2 with `second` as its delay.
	struct TwoDelays
	{
		Project project = parts();
		Block delay;
		Id a1 = 0;
		Id a2 = 0;
	};

	inline TwoDelays twoDelays(ParameterValue first, ParameterValue second)
	{
		using namespace BlockCompileTestHelpers;
		TwoDelays f;
		f.delay = addDelay(f.project);
		Root root = rootWithSupply();
		f.a1 = place(f.project, root.definition, root.sheet, f.delay, QPoint(10, 10), QStringLiteral("A1"), true);
		f.a2 = place(f.project, root.definition, root.sheet, f.delay, QPoint(10, 30), QStringLiteral("A2"), true);
		root.definition.instance(f.a1)->parameters[QStringLiteral("delay")] = std::move(first);
		root.definition.instance(f.a2)->parameters[QStringLiteral("delay")] = std::move(second);
		install(f.project, root);
		return f;
	}

	// The preset the compiled model gives the component at `path`; NaN when there is none or it is no number.
	inline double presetAt(const RuntimeModel& model, const InstancePath& path)
	{
		const int index = model.component(path);
		if (index < 0)
			return std::nan("");
		const auto& parameters = model.components[std::size_t(index)].parameters;
		const auto preset = parameters.find(Keys::kPreset);
		const double* value = preset == parameters.end() ? nullptr : std::get_if<double>(&preset->second);
		return value ? *value : std::nan("");
	}

	inline double numberOf(const std::map<QString, LiteralValue>& values, const char* key)
	{
		const auto it = values.find(QString::fromLatin1(key));
		const double* value = it == values.end() ? nullptr : std::get_if<double>(&it->second);
		return value ? *value : std::nan("");
	}

	// The first finding with `code`; an empty one when there is none.
	inline Diagnostic findingOf(const std::vector<Diagnostic>& diagnostics, const char* code)
	{
		for (const Diagnostic& diagnostic : diagnostics)
			if (diagnostic.code == QLatin1String(code))
				return diagnostic;
		return {};
	}
}

class TST_parameterResolution : public UnitTest::Test
{
	TEST_CLASS(TST_parameterResolution)
public:
	TST_parameterResolution()
		: Test("TST_parameterResolution")
	{
		ADD_TEST(TST_parameterResolution::presetPerInstance);
		ADD_TEST(TST_parameterResolution::lampsSwitchAtTheirDelay);
		ADD_TEST(TST_parameterResolution::formulaThroughTwoLevels);
		ADD_TEST(TST_parameterResolution::unknownNameBlocksStart);
		ADD_TEST(TST_parameterResolution::formulaErrors);
	}

private:
	// Delay placed twice with 2 s and 5 s: the timers A1/T1 and A2/T1 get presets 2 and 5; resolvedParameters()
	// gives the same values.
	TEST_FUNCTION(presetPerInstance)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ParameterResolutionTestHelpers;

		const TwoDelays f = twoDelays(2.0, 5.0);
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT_M(result.model && !BlockCompileTestHelpers::compileErrors(result), CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		TEST_COMPARE_F(presetAt(*result.model, { f.a1, f.delay.inner }), 2.0, 1e-12);
		TEST_COMPARE_F(presetAt(*result.model, { f.a2, f.delay.inner }), 5.0, 1e-12);
		static_assert(std::is_same_v<decltype(RuntimeModel::Component::parameters), std::map<QString, LiteralValue>>, "behaviours get literals only");

		std::vector<Diagnostic> diagnostics;
		TEST_COMPARE_F(numberOf(resolvedParameters(f.project, f.project.root, { f.a2 }, &diagnostics), "delay"), 5.0, 1e-12);
		TEST_COMPARE_F(numberOf(resolvedParameters(f.project, f.project.root, { f.a1, f.delay.inner }, &diagnostics), "preset"), 2.0, 1e-12);
		TEST_ASSERT(diagnostics.empty());
		TEST_ASSERT(resolvedParameters(f.project, f.project.root, { 9999 }).empty());
		// Delay standalone: no instance, so its default of 1 s.
		TEST_COMPARE_F(numberOf(resolvedParameters(f.project, f.delay.id, { f.delay.inner }), "preset"), 1.0, 1e-12);
	}

	// A timing run: the lamp of A1 lights after its 2 s, the lamp of A2 after its 5 s.
	TEST_FUNCTION(lampsSwitchAtTheirDelay)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ParameterResolutionTestHelpers;
		using BlockCompileTestHelpers::flag;

		const TwoDelays f = twoDelays(2.0, 5.0);
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT_M(result.model && !BlockCompileTestHelpers::compileErrors(result), CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		Simulation simulation(result.model);
		const QUuid root = f.project.root;
		simulation.advance(1.9);
		TEST_ASSERT(flag(simulation, f.project, root, "A1/T1.on") && flag(simulation, f.project, root, "A2/T1.on"));
		TEST_ASSERT(!flag(simulation, f.project, root, "A1/H1.on") && !flag(simulation, f.project, root, "A2/H1.on"));
		simulation.advance(0.2);	// 2.1 s
		TEST_ASSERT(flag(simulation, f.project, root, "A1/H1.on"));
		TEST_ASSERT(!flag(simulation, f.project, root, "A2/H1.on"));
		simulation.advance(2.8);	// 4.9 s
		TEST_ASSERT(flag(simulation, f.project, root, "A1/H1.on"));
		TEST_ASSERT(!flag(simulation, f.project, root, "A2/H1.on"));
		simulation.advance(0.2);	// 5.1 s
		TEST_ASSERT(flag(simulation, f.project, root, "A1/H1.on") && flag(simulation, f.project, root, "A2/H1.on"));
	}

	// Root (factor = 4) -> A1 of Outer (time = 3; twice = factor*2 by default) -> B1 of Delay (delay = time*2) -> the
	// timer's preset = delay + 0.5, so 6.5 s. A formula default reads the enclosing block, like an instance value.
	TEST_FUNCTION(formulaThroughTwoLevels)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ParameterResolutionTestHelpers;
		using namespace BlockCompileTestHelpers;

		Project project = ParameterResolutionTestHelpers::parts();
		const Block delay = addDelay(project, QStringLiteral("delay + 0.5"));
		Block outer;
		Definition outerDefinition = withPorts("Outer", outer);
		outerDefinition.parameters = { numberParameter("time", 1.0), numberParameter("twice", Formula{ QStringLiteral("factor*2") }) };
		outer.inner = place(project, outerDefinition, outer.sheet, delay, QPoint(10, 10), QStringLiteral("B1"), true);
		outerDefinition.instance(outer.inner)->parameters[QStringLiteral("delay")] = Formula{ QStringLiteral("time*2") };
		project.addDefinition(outerDefinition);
		Root root = rootWithSupply();
		root.definition.parameters = { numberParameter("factor", 4.0) };
		const Id a1 = place(project, root.definition, root.sheet, outer, QPoint(10, 10), QStringLiteral("A1"), true);
		root.definition.instance(a1)->parameters[QStringLiteral("time")] = 3.0;
		install(project, root);

		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model && !compileErrors(result), CompileTestHelpers::codes(result));
		if (!result.model)
			return;
		TEST_COMPARE_F(presetAt(*result.model, { a1, outer.inner, delay.inner }), 6.5, 1e-12);
		const std::map<QString, LiteralValue> outerValues = resolvedParameters(project, project.root, { a1 });
		TEST_COMPARE_F(numberOf(outerValues, "time"), 3.0, 1e-12);
		TEST_COMPARE_F(numberOf(outerValues, "twice"), 8.0, 1e-12);
		TEST_COMPARE_F(numberOf(resolvedParameters(project, project.root, { a1, outer.inner }), "delay"), 6.0, 1e-12);
		TEST_COMPARE_F(numberOf(resolvedParameters(project, project.root, {}), "factor"), 4.0, 1e-12);
	}

	// A formula naming a variable the enclosing block does not have: compile.unknownVariable at A1 with the key, and
	// the timer reading the failed `delay` adds no finding of its own. sim.start refuses to start.
	TEST_FUNCTION(unknownNameBlocksStart)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ParameterResolutionTestHelpers;

		const TwoDelays f = twoDelays(Formula{ QStringLiteral("nope*2") }, 5.0);
		const CompileResult result = compile(f.project, f.project.root);
		TEST_ASSERT(!result.model);
		TEST_COMPARE(CompileTestHelpers::count(result, "compile.unknownVariable"), 1);
		TEST_COMPARE(int(result.diagnostics.size()), 1);
		const Diagnostic unknown = findingOf(result.diagnostics, "compile.unknownVariable");
		TEST_ASSERT(unknown.source == Diagnostic::Source::Compile && unknown.severity == Diagnostic::Severity::Error);
		TEST_COMPARE(unknown.arguments, QStringList({ "A1", "delay", "nope", "=nope*2" }));
		TEST_ASSERT(!unknown.locations.empty());
		if (!unknown.locations.empty())
		{
			TEST_COMPARE(unknown.locations.front().definition, f.project.root);
			TEST_COMPARE(unknown.locations.front().element, f.a1);
			TEST_ASSERT(unknown.locations.front().instancePath == InstancePath{ f.a1 });
		}

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		context.project = f.project;
		context.block = f.project.root;
		const CommandResult start = registry.run(QStringLiteral("sim.start"), context);
		TEST_ASSERT(!start.ok && !context.simulating());
		TEST_COMPARE(findingOf(start.diagnostics, "compile.unknownVariable").code, QString("compile.unknownVariable"));
	}

	// A stored formula that does not parse, a division by zero, and a non-whole integer.
	TEST_FUNCTION(formulaErrors)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ParameterResolutionTestHelpers;

		const TwoDelays syntax = twoDelays(Formula{ QStringLiteral("2*") }, Formula{ QStringLiteral("1/0") });
		const CompileResult result = compile(syntax.project, syntax.project.root);
		TEST_ASSERT(!result.model);
		TEST_ASSERT_M(CompileTestHelpers::count(result, "compile.formulaError") == 2, CompileTestHelpers::dump(result));
		TEST_COMPARE(CompileTestHelpers::count(result, "compile.unknownVariable"), 0);
		std::vector<QStringList> arguments;
		for (const Diagnostic& diagnostic : result.diagnostics)
			arguments.push_back(diagnostic.arguments);
		TEST_ASSERT_M(std::find(arguments.begin(), arguments.end(), QStringList({ "A1", "delay", "=2*", "4", "syntax", "" })) != arguments.end(),
					  CompileTestHelpers::dump(result));
		TEST_ASSERT_M(std::find(arguments.begin(), arguments.end(), QStringList({ "A2", "delay", "=1/0", "3", "divisionByZero", "" })) != arguments.end(),
					  CompileTestHelpers::dump(result));

		// An integer parameter whose formula gives 3.5; 0.1*30 counts as the whole 3.
		TwoDelays integer = twoDelays(2.0, 5.0);
		Definition& delay = *integer.project.definition(integer.delay.id);
		ParameterDecl count = numberParameter("count", 1.0);
		count.type = ParameterType::Integer;
		delay.parameters.push_back(count);
		Definition& root = *integer.project.definition(integer.project.root);
		root.instance(integer.a1)->parameters[QStringLiteral("count")] = Formula{ QStringLiteral("7/2") };
		root.instance(integer.a2)->parameters[QStringLiteral("count")] = Formula{ QStringLiteral("0.1*30") };
		const CompileResult whole = compile(integer.project, integer.project.root);
		TEST_ASSERT(!whole.model);
		TEST_ASSERT_M(whole.diagnostics.size() == 1, CompileTestHelpers::dump(whole));
		TEST_COMPARE(findingOf(whole.diagnostics, "compile.notInteger").arguments, QStringList({ "A1", "count", "3.5" }));
		const std::map<QString, LiteralValue> a2 = resolvedParameters(integer.project, integer.project.root, { integer.a2 });
		TEST_ASSERT(numberOf(a2, "count") == 3.0);
	}
};

TEST_INSTANTIATE(TST_parameterResolution);
