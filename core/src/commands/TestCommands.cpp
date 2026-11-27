// @file TestCommands.cpp
// @brief Scenario tests (T-203): test.add, test.remove, test.list, test.run, test.runAll; the run's test methods and
// helpers (test.expect, test.check, test.expectNever, test.expectAlways, test.name, test.timeLimit, press, set, wait,
// waitUntil, value, now); TestResult and the ScenarioResult test summary.
#include "TestCommands.h"
#include "ScriptEngine.h"
#include "ScriptMethod.h"
#include "simulation/SignalNotation.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr double kTimeEpsilon = 1e-9;		// s
		constexpr double kDefaultPress = 0.2;		// s a press holds the action (Q9)
		constexpr double kDefaultTimeout = 10.0;	// s waitUntil waits by default
		const QString kGroup = QStringLiteral("test");	// the script method group of the test methods and helpers

		CommandResult failure(const QString& code, const QStringList& arguments)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Command;
			diagnostic.code = code;
			diagnostic.arguments = arguments;
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		CommandResult success(const QVariant& data = QVariant())
		{
			CommandResult result;
			result.data = data;
			return result;
		}

		QString seconds(double time)
		{
			return QString::number(time, 'f', 3);
		}

		QString pointsText(double points)
		{
			return QString::number(points, 'g', 6);
		}

		const char* kindName(TestResult::Kind kind)
		{
			switch (kind)
			{
				case TestResult::Kind::Expect:
					return "expect";
				case TestResult::Kind::Check:
					return "check";
				case TestResult::Kind::ExpectNever:
					return "never";
				case TestResult::Kind::ExpectAlways:
					return "always";
				case TestResult::Kind::WaitUntil:
					return "waitUntil";
			}
			return "";
		}

		// ---- the run's methods ----

		// The failed command as a script exception (the script stops at that line unless it catches it).
		[[noreturn]] void throwFailed(const CommandResult& result)
		{
			throw ScriptHost::ScriptError(scriptErrorText(result));
		}

		double simulatedTime(const CommandContext& context)
		{
			if (!context.runner)
				return 0.0;
			const std::shared_ptr<const Frame> frame = context.runner->frame();
			return frame ? frame->time : 0.0;
		}

		void ensureStarted(TestRunState& state)
		{
			if (state.context->runner)
				return;
			const CommandResult started = state.execute(QStringLiteral("sim.start"), {});
			if (!started.ok)
				throwFailed(started);
		}

		SignalValue expectedOf(const QJsonValue& value)
		{
			const std::optional<SignalValue> expected = toSignalValue(value.toVariant());
			if (!expected)
				throw ScriptHost::ScriptError(QStringLiteral("the expected value must be a boolean, a number or a text"));
			return *expected;
		}

		double optionNumber(const QJsonObject& options, const char* key, double fallback, bool nonNegative)
		{
			const QJsonValue value = options.value(QLatin1String(key));
			if (value.isUndefined() || value.isNull())
				return fallback;
			const double number = value.toDouble(std::nan(""));
			if (!value.isDouble() || !std::isfinite(number) || (nonNegative && number < 0))
				throw ScriptHost::ScriptError(QStringLiteral("the option %1 must be a %2number").arg(QLatin1String(key), nonNegative ? QStringLiteral("non-negative ") : QString()));
			return number;
		}

		// The part (or device) `notation` names, as a compile location; empty when it names nothing.
		std::vector<Diagnostic::Location> locationsOf(const CommandContext& context, const QString& notation)
		{
			const QUuid root = context.simulationRoot.isNull() ? context.project.root : context.simulationRoot;
			const SignalLookup lookup = signalFromText(context.project, root, notation);
			if (!lookup.ok())
				return {};
			const Definition* block = context.project.definition(root);
			for (Id step : lookup.ref.path)
			{
				const Instance* inside = block ? block->instance(step) : nullptr;
				block = inside ? context.project.definition(inside->definition) : nullptr;
			}
			if (!block)
				return {};
			Diagnostic::Location location;
			location.definition = block->id();
			location.element = lookup.ref.kind == SignalRef::Kind::Command ? lookup.ref.device : lookup.ref.instance;
			location.instancePath = lookup.ref.path;
			location.instancePath.push_back(location.element);
			return { location };
		}

		// The value of `signal` now: the value, or the error text in `problem`.
		std::optional<SignalValue> readSignal(TestRunState& state, const QString& signal, QString& problem)
		{
			const CommandResult reading = state.execute(QStringLiteral("query.signal"), { { QStringLiteral("signal"), signal } });
			if (!reading.ok)
			{
				problem = scriptErrorText(reading);
				return std::nullopt;
			}
			const std::optional<SignalValue> value = toSignalValue(reading.data);
			if (!value)
				problem = QStringLiteral("nothing");
			return value;
		}

		// A result with the common fields of a signal check.
		TestResult signalResult(TestRunState& state, TestResult::Kind kind, const QString& signal, const SignalValue& expected, const QJsonObject& options,
								double defaultPoints)
		{
			TestResult result;
			result.kind = kind;
			result.signal = signal;
			result.expected = valueText(expected);
			result.label = options.value(QStringLiteral("label")).toString();
			result.maxPoints = optionNumber(options, "points", defaultPoints, true);
			result.locations = locationsOf(*state.context, signal);
			return result;
		}

		bool record(TestRunState& state, TestResult result)
		{
			result.points = result.pass ? result.maxPoints : 0.0;
			const bool pass = result.pass;
			state.result->tests.push_back(std::move(result));
			return pass;
		}

		QJsonValue expectMethod(TestRunState& state, const QJsonObject& args)
		{
			state.countCall();
			const SignalValue expected = expectedOf(args.value(QStringLiteral("value")));
			const QJsonObject options = args.value(QStringLiteral("options")).toObject();
			const double tolerance = optionNumber(options, "tolerance", 0.0, true);
			ensureStarted(state);
			TestResult result = signalResult(state, TestResult::Kind::Expect, args.value(QStringLiteral("signal")).toString(), expected, options, 1.0);
			result.time = simulatedTime(*state.context);
			QString problem;
			const std::optional<SignalValue> actual = readSignal(state, result.signal, problem);
			result.pass = signalMatches(actual, expected, tolerance);
			if (!result.pass)
				result.actual = actual ? valueText(*actual) : problem;
			return record(state, result);
		}

		// test.expectNever (never = true) and test.expectAlways over the recorded trace.
		QJsonValue intervalMethod(TestRunState& state, const QJsonObject& args, bool never)
		{
			state.countCall();
			const SignalValue expected = expectedOf(args.value(QStringLiteral("value")));
			const QJsonObject options = args.value(QStringLiteral("options")).toObject();
			const double tolerance = optionNumber(options, "tolerance", 0.0, true);
			ensureStarted(state);
			double now = simulatedTime(*state.context);
			const double from = optionNumber(options, "from", 0.0, true);
			const double to = optionNumber(options, "to", now, true);
			if (from > to)
				throw ScriptHost::ScriptError(QStringLiteral("the option from (%1) is after to (%2)").arg(from).arg(to));
			if (to > now + kTimeEpsilon)
			{
				const CommandResult advanced = state.execute(QStringLiteral("sim.advance"), { { QStringLiteral("to"), to } });
				if (!advanced.ok)
					throwFailed(advanced);
				now = advanced.data.toDouble();
			}
			TestResult result = signalResult(state, never ? TestResult::Kind::ExpectNever : TestResult::Kind::ExpectAlways,
											 args.value(QStringLiteral("signal")).toString(), expected, options, 1.0);
			result.from = from;
			result.to = to;
			result.time = to;
			const CommandResult trace = state.execute(QStringLiteral("query.trace"),
													  { { QStringLiteral("signal"), result.signal }, { QStringLiteral("from"), from }, { QStringLiteral("to"), to } });
			if (!trace.ok)
			{
				result.actual = scriptErrorText(trace);
				return record(state, result);
			}
			const QVariantList points = trace.data.toList();
			result.pass = never || !points.isEmpty();	// always needs a recorded value
			if (points.isEmpty() && !never)
			{
				result.time = from;
				result.actual = QStringLiteral("nothing");
			}
			for (const QVariant& item : points)
			{
				const QVariantMap point = item.toMap();
				const std::optional<SignalValue> value = toSignalValue(point.value(QStringLiteral("value")));
				const bool matches = signalMatches(value, expected, tolerance);
				if (matches == never)
				{
					result.pass = false;
					result.time = std::max(point.value(QStringLiteral("time")).toDouble(), from);
					result.actual = value ? valueText(*value) : QStringLiteral("nothing");
					break;
				}
			}
			return record(state, result);
		}

		QJsonValue checkMethod(TestRunState& state, const QJsonObject& args)
		{
			state.countCall();
			TestResult result;
			result.kind = TestResult::Kind::Check;
			result.label = args.value(QStringLiteral("label")).toString();
			result.time = simulatedTime(*state.context);
			result.maxPoints = optionNumber(args.value(QStringLiteral("options")).toObject(), "points", 1.0, true);
			const QJsonValue condition = args.value(QStringLiteral("condition"));
			result.pass = condition.isBool() ? condition.toBool() : condition.toDouble() != 0.0;
			if (!result.pass)
				result.actual = QStringLiteral("false");
			return record(state, result);
		}

		QJsonValue waitUntilMethod(TestRunState& state, const QJsonObject& args)
		{
			state.countCall();
			const SignalValue expected = expectedOf(args.value(QStringLiteral("value")));
			const QJsonObject options = args.value(QStringLiteral("options")).toObject();
			const double tolerance = optionNumber(options, "tolerance", 0.0, true);
			const double timeout = optionNumber(args, "timeout", kDefaultTimeout, true);
			ensureStarted(state);
			TestResult result = signalResult(state, TestResult::Kind::WaitUntil, args.value(QStringLiteral("signal")).toString(), expected, options, 0.0);
			result.from = simulatedTime(*state.context);
			result.to = result.from + timeout;
			result.time = result.from;
			QString problem;
			std::optional<SignalValue> actual = readSignal(state, result.signal, problem);
			if (actual && !signalMatches(actual, expected, tolerance))
			{
				const CommandResult advanced = state.execute(QStringLiteral("sim.advance"), { { QStringLiteral("seconds"), timeout },
																							  { QStringLiteral("signal"), result.signal },
																							  { QStringLiteral("value"), args.value(QStringLiteral("value")).toVariant() },
																							  { QStringLiteral("tolerance"), tolerance } });
				if (!advanced.ok)
					throwFailed(advanced);
				result.time = advanced.data.toDouble();
				actual = readSignal(state, result.signal, problem);
			}
			result.pass = signalMatches(actual, expected, tolerance);
			if (!result.pass)
				result.actual = actual ? valueText(*actual) : problem;
			return record(state, result);
		}

		QJsonValue pressMethod(TestRunState& state, const QJsonObject& args)
		{
			state.countCall();
			const QString target = args.value(QStringLiteral("target")).toString();
			const double held = optionNumber(args, "seconds", kDefaultPress, true);
			ensureStarted(state);
			for (const auto& [id, arguments] : { std::make_pair(QStringLiteral("sim.input"), Args{ { QStringLiteral("target"), target }, { QStringLiteral("value"), true } }),
												 std::make_pair(QStringLiteral("sim.advance"), Args{ { QStringLiteral("seconds"), held } }),
												 std::make_pair(QStringLiteral("sim.input"), Args{ { QStringLiteral("target"), target }, { QStringLiteral("value"), false } }) })
			{
				const CommandResult done = state.execute(id, arguments);
				if (!done.ok)
					throwFailed(done);
			}
			return simulatedTime(*state.context);
		}

		QJsonValue setMethod(TestRunState& state, const QJsonObject& args)
		{
			state.countCall();
			const QJsonValue value = args.value(QStringLiteral("value"));
			ensureStarted(state);
			const CommandResult done = state.execute(QStringLiteral("sim.input"), { { QStringLiteral("target"), args.value(QStringLiteral("target")).toString() },
																					{ QStringLiteral("kind"), value.isBool() ? QStringLiteral("set") : QStringLiteral("analog") },
																					{ QStringLiteral("value"), value.toVariant() } });
			if (!done.ok)
				throwFailed(done);
			return QJsonValue();
		}

		QJsonValue waitMethod(TestRunState& state, const QJsonObject& args)
		{
			state.countCall();
			ensureStarted(state);
			const CommandResult done = state.execute(QStringLiteral("sim.advance"), { { QStringLiteral("seconds"), args.value(QStringLiteral("seconds")).toDouble() } });
			if (!done.ok)
				throwFailed(done);
			return done.data.toDouble();
		}

		QJsonValue valueMethod(TestRunState& state, const QJsonObject& args)
		{
			state.countCall();
			ensureStarted(state);
			const CommandResult reading = state.execute(QStringLiteral("query.signal"), { { QStringLiteral("signal"), args.value(QStringLiteral("signal")).toString() } });
			if (!reading.ok)
				throwFailed(reading);
			return toScriptValue(reading.data);
		}

		QJsonObject valueSchema(const QString& description)
		{
			return QJsonObject{ { QStringLiteral("type"), QJsonArray{ QStringLiteral("boolean"), QStringLiteral("number"), QStringLiteral("string") } },
								{ QStringLiteral("description"), description } };
		}

		// ---- the commands ----

		QVariantMap resultEntry(const TestResult& result)
		{
			return { { QStringLiteral("kind"), QString::fromLatin1(kindName(result.kind)) },
					 { QStringLiteral("label"), result.label },
					 { QStringLiteral("time"), result.time },
					 { QStringLiteral("from"), result.from },
					 { QStringLiteral("to"), result.to },
					 { QStringLiteral("signal"), result.signal },
					 { QStringLiteral("expected"), result.expected },
					 { QStringLiteral("actual"), result.actual },
					 { QStringLiteral("points"), result.points },
					 { QStringLiteral("maxPoints"), result.maxPoints },
					 { QStringLiteral("pass"), result.pass },
					 { QStringLiteral("line"), result.line() } };
		}

		CommandResult runOne(const CommandContext& context, const QString& name, const QString& code)
		{
			const ScenarioResult run = ScenarioRunner::run(testInput(context, name, code));
			CommandResult result = success(testResultData(run));
			result.diagnostics = run.diagnostics();
			return result;
		}
	}

	// ---- TestResult, ScenarioResult ----

	QString TestResult::description() const
	{
		QString text = QString::fromLatin1(kindName(kind)) + QLatin1Char(' ');
		switch (kind)
		{
			case Kind::Check:
				return text + label;
			case Kind::Expect:
			case Kind::WaitUntil:
				text += seconds(time);
				break;
			case Kind::ExpectNever:
			case Kind::ExpectAlways:
				text += seconds(from) + QStringLiteral("..") + seconds(to);
				break;
		}
		text += QLatin1Char(' ') + signal + QLatin1Char(' ') + expected;
		if (!label.isEmpty())
			text += QStringLiteral(" (") + label + QLatin1Char(')');
		return text;
	}

	QString TestResult::failure() const
	{
		if (pass)
			return {};
		switch (kind)
		{
			case Kind::Check:
				return {};
			case Kind::ExpectNever:
			case Kind::ExpectAlways:
				return QStringLiteral(" at ") + seconds(time) + QStringLiteral(" got ") + actual;
			case Kind::Expect:
			case Kind::WaitUntil:
				break;
		}
		return QStringLiteral(" got ") + actual;
	}

	QString TestResult::line() const
	{
		return description() + (pass ? QStringLiteral(": pass") : QStringLiteral(": FAIL") + failure());
	}

	Diagnostic TestResult::diagnostic() const
	{
		Diagnostic failed;
		failed.severity = Diagnostic::Severity::Error;
		failed.source = Diagnostic::Source::Test;
		failed.code = QStringLiteral("test.failed");
		failed.arguments = QStringList{ description(), kind == Kind::Check ? QStringLiteral("false") : failure().trimmed() };
		failed.locations = locations;
		failed.time = time;
		return failed;
	}

	bool ScenarioResult::passed() const
	{
		return ok && std::all_of(tests.begin(), tests.end(), [](const TestResult& result) { return result.pass; });
	}

	double ScenarioResult::points() const
	{
		double sum = 0;
		for (const TestResult& result : tests)
			sum += result.points;
		return sum;
	}

	double ScenarioResult::maxPoints() const
	{
		double sum = 0;
		for (const TestResult& result : tests)
			sum += result.maxPoints;
		return sum;
	}

	std::vector<Diagnostic> ScenarioResult::diagnostics() const
	{
		std::vector<Diagnostic> list;
		for (const TestResult& result : tests)
			if (!result.pass)
				list.push_back(result.diagnostic());
		if (!ok)
		{
			Diagnostic error;
			error.source = Diagnostic::Source::Test;
			error.code = QStringLiteral("test.scriptError");
			error.arguments = QStringList{ testName, errorLine() };
			error.time = simulatedTime;
			list.push_back(error);
		}
		return list;
	}

	QStringList ScenarioResult::testLines() const
	{
		QStringList lines = log;
		for (const TestResult& result : tests)
			lines.append(result.line());
		lines.append(QStringLiteral("points ") + pointsText(points()) + QLatin1Char('/') + pointsText(maxPoints()));
		if (!ok)
			lines.append(errorLine());
		for (const TestResult& result : tests)
			if (!result.pass)
				lines.append(diagnosticLine(result.diagnostic()));
		return lines;
	}

	// ---- the run's methods ----

	void installTestMethods(ScriptHost::ScriptEngine& engine, TestRunState& state)
	{
		using ScriptHost::ScriptMethod;
		TestRunState* s = &state;
		const auto add = [&engine](ScriptMethod method, ScriptHost::ScriptMethodHandler handler) {
			method.setGroup(kGroup);
			engine.registerMethod(method, std::move(handler));
		};
		const QString options = QStringLiteral("options");

		add(ScriptMethod(QStringLiteral("test.name"))
				.setDescription(QStringLiteral("Names the test (shown with its results)."))
				.addParameter(QStringLiteral("text"), QStringLiteral("string"), QStringLiteral("The name")),
			[s](const QJsonObject& args) -> QJsonValue {
				s->countCall();
				s->result->testName = args.value(QStringLiteral("text")).toString();
				return QJsonValue();
			});
		add(ScriptMethod(QStringLiteral("test.expect"))
				.setDescription(QStringLiteral("Checks a signal's value now (notation, e.g. K1.output); returns whether it matched."))
				.addParameter(QStringLiteral("signal"), QStringLiteral("string"), QStringLiteral("Notation, e.g. K1.output"))
				.addRawParameter(QStringLiteral("value"), valueSchema(QStringLiteral("The expected value")))
				.addParameter(options, QStringLiteral("object"), QStringLiteral("{tolerance, points, label}"), false)
				.setReturns(QStringLiteral("boolean")),
			[s](const QJsonObject& args) { return expectMethod(*s, args); });
		add(ScriptMethod(QStringLiteral("test.check"))
				.setDescription(QStringLiteral("Records a condition the script computed; returns it."))
				.addParameter(QStringLiteral("label"), QStringLiteral("string"), QStringLiteral("What is checked"))
				.addParameter(QStringLiteral("condition"), QStringLiteral("boolean"), QStringLiteral("Passed when true"))
				.addParameter(options, QStringLiteral("object"), QStringLiteral("{points}"), false)
				.setReturns(QStringLiteral("boolean")),
			[s](const QJsonObject& args) { return checkMethod(*s, args); });
		for (const bool never : { true, false })
			add(ScriptMethod(never ? QStringLiteral("test.expectNever") : QStringLiteral("test.expectAlways"))
					.setDescription(never ? QStringLiteral("Checks that the recorded signal never had the value from `from` (default 0) to `to` (default now).")
										  : QStringLiteral("Checks that the recorded signal always had the value from `from` (default 0) to `to` (default now)."))
					.addParameter(QStringLiteral("signal"), QStringLiteral("string"), QStringLiteral("Notation, e.g. K1.output"))
					.addRawParameter(QStringLiteral("value"), valueSchema(QStringLiteral("The value")))
					.addParameter(options, QStringLiteral("object"), QStringLiteral("{from, to, tolerance, points, label}"), false)
					.setReturns(QStringLiteral("boolean")),
				[s, never](const QJsonObject& args) { return intervalMethod(*s, args, never); });
		add(ScriptMethod(QStringLiteral("test.timeLimit"))
				.setDescription(QStringLiteral("Lowers the simulated time the test may reach (s)."))
				.addParameter(QStringLiteral("seconds"), QStringLiteral("number"), QStringLiteral("Simulated seconds"))
				.setReturns(QStringLiteral("number")),
			[s](const QJsonObject& args) -> QJsonValue {
				s->countCall();
				const double limit = args.value(QStringLiteral("seconds")).toDouble();
				if (!std::isfinite(limit) || limit <= 0)
					throw ScriptHost::ScriptError(QStringLiteral("the time limit must be above 0 s"));
				*s->timeLimit = std::min(limit, s->maxTimeLimit);
				return *s->timeLimit;
			});

		add(ScriptMethod(QStringLiteral("press"))
				.setDescription(QStringLiteral("Presses an action (e.g. S1.switchManual) for `seconds` (default 0.2) and releases it; returns the time."))
				.addParameter(QStringLiteral("target"), QStringLiteral("string"), QStringLiteral("Notation of the action"))
				.addParameter(QStringLiteral("seconds"), QStringLiteral("number"), QStringLiteral("How long it is held"), false)
				.setReturns(QStringLiteral("number")),
			[s](const QJsonObject& args) { return pressMethod(*s, args); });
		add(ScriptMethod(QStringLiteral("set"))
				.setDescription(QStringLiteral("Sets an action: a boolean sets a switch, a number an analog action."))
				.addParameter(QStringLiteral("target"), QStringLiteral("string"), QStringLiteral("Notation of the action"))
				.addRawParameter(QStringLiteral("value"),
								 QJsonObject{ { QStringLiteral("type"), QJsonArray{ QStringLiteral("boolean"), QStringLiteral("number") } },
											  { QStringLiteral("description"), QStringLiteral("Pressed (boolean) or the analog value") } }),
			[s](const QJsonObject& args) { return setMethod(*s, args); });
		add(ScriptMethod(QStringLiteral("wait"))
				.setDescription(QStringLiteral("Runs the simulation on by `seconds`; returns the time."))
				.addParameter(QStringLiteral("seconds"), QStringLiteral("number"), QStringLiteral("Simulated seconds"))
				.setReturns(QStringLiteral("number")),
			[s](const QJsonObject& args) { return waitMethod(*s, args); });
		add(ScriptMethod(QStringLiteral("waitUntil"))
				.setDescription(QStringLiteral("Runs until the signal has the value, at most `timeout` s (default 10); a timeout fails the test. Returns whether it was reached."))
				.addParameter(QStringLiteral("signal"), QStringLiteral("string"), QStringLiteral("Notation, e.g. K1.output"))
				.addRawParameter(QStringLiteral("value"), valueSchema(QStringLiteral("The value waited for")))
				.addParameter(QStringLiteral("timeout"), QStringLiteral("number"), QStringLiteral("Simulated seconds"), false)
				.addParameter(options, QStringLiteral("object"), QStringLiteral("{tolerance, points, label}"), false)
				.setReturns(QStringLiteral("boolean")),
			[s](const QJsonObject& args) { return waitUntilMethod(*s, args); });
		add(ScriptMethod(QStringLiteral("value"))
				.setDescription(QStringLiteral("The value of a signal now."))
				.addParameter(QStringLiteral("signal"), QStringLiteral("string"), QStringLiteral("Notation, e.g. K1.output"))
				.setReadOnly(true),
			[s](const QJsonObject& args) { return valueMethod(*s, args); });
		add(ScriptMethod(QStringLiteral("now"))
				.setDescription(QStringLiteral("The simulated time (s); 0 before the simulation starts."))
				.setReturns(QStringLiteral("number"))
				.setReadOnly(true),
			[s](const QJsonObject&) -> QJsonValue {
				s->countCall();
				return simulatedTime(*s->context);
			});
	}

	// ---- the commands ----

	ScenarioInput testInput(const CommandContext& context, const QString& name, const QString& code)
	{
		ScenarioInput input;
		input.code = code;
		input.name = name;
		if (!context.project.root.isNull())
		{
			input.project = context.project;
			input.path = context.path;
		}
		input.libraries = context.libraries;
		input.allowFiles = false;
		input.test = true;
		return input;
	}

	std::vector<Diagnostic::Location> testLocations(const CommandContext& context, const QString& notation)
	{
		return locationsOf(context, notation);
	}

	QVariantMap testResultData(const ScenarioResult& result)
	{
		QVariantList results;
		for (const TestResult& entry : result.tests)
			results.append(resultEntry(entry));
		return { { QStringLiteral("name"), result.testName },
				 { QStringLiteral("passed"), result.passed() },
				 { QStringLiteral("ok"), result.ok },
				 { QStringLiteral("points"), result.points() },
				 { QStringLiteral("maxPoints"), result.maxPoints() },
				 { QStringLiteral("time"), result.simulatedTime },
				 { QStringLiteral("results"), results },
				 { QStringLiteral("log"), result.log },
				 { QStringLiteral("error"), result.ok ? QString() : result.errorLine() },
				 { QStringLiteral("line"), result.line } };
	}

	void addTestCommands(CommandRegistry& registry)
	{
		const unsigned anyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;
		registry.add({ QStringLiteral("test.add"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Adds a scenario test to the project, or replaces the script of the test with that name.")),
					   { { QStringLiteral("name"), Type::Text, true, QStringLiteral("unique in the project") },
						 { QStringLiteral("code"), Type::Text, true, QStringLiteral("the test script (JavaScript)") } },
					   anyMode | CommandFlag::ChangesDocument, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Add Test")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const QString name = args.value(QStringLiteral("name")).toString().trimmed();
						 const QString code = args.value(QStringLiteral("code")).toString();
						 if (name.isEmpty())
							 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("test.add"), QStringLiteral("name") });
						 if (code.toUtf8().size() > ScenarioLimits::defaultMaxScriptBytes)
							 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("test.add"), QStringLiteral("code") });
						 std::vector<ProjectTest>& tests = context.project.tests;
						 const auto it = std::find_if(tests.begin(), tests.end(), [&name](const ProjectTest& test) { return test.name.compare(name, Qt::CaseInsensitive) == 0; });
						 if (it != tests.end())
						 {
							 it->name = name;
							 it->code = code;
						 }
						 else
							 tests.push_back(ProjectTest{ name, code, {} });
						 return success(name);
					 });

		registry.add({ QStringLiteral("test.remove"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Removes a scenario test from the project.")),
					   { { QStringLiteral("name"), Type::Text, true, {} } },
					   anyMode | CommandFlag::ChangesDocument, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Remove Test")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const QString name = args.value(QStringLiteral("name")).toString();
						 std::vector<ProjectTest>& tests = context.project.tests;
						 const auto it = std::find_if(tests.begin(), tests.end(), [&name](const ProjectTest& test) { return test.name.compare(name, Qt::CaseInsensitive) == 0; });
						 if (it == tests.end())
							 return failure(QStringLiteral("test.unknownTest"), { name });
						 tests.erase(it);
						 return success();
					 });

		registry.add({ QStringLiteral("test.list"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "The scenario tests of the project (name, code), sorted by name.")),
					   {},
					   anyMode | CommandFlag::Query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Tests")), {}, {} },
					 {}, [](CommandContext& context, const Args&) {
						 std::vector<const ProjectTest*> sorted;
						 for (const ProjectTest& test : context.project.tests)
							 sorted.push_back(&test);
						 std::sort(sorted.begin(), sorted.end(), [](const ProjectTest* a, const ProjectTest* b) { return a->name < b->name; });
						 QVariantList list;
						 for (const ProjectTest* test : sorted)
							 list.append(QVariantMap{ { QStringLiteral("name"), test->name }, { QStringLiteral("code"), test->code } });
						 return success(list);
					 });

		registry.add({ QStringLiteral("test.run"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Runs one scenario test on a private copy of the project (an embedded test by `name`, script `code` or a .test.js `file`); returns its results.")),
					   { { QStringLiteral("name"), Type::Text, false, QStringLiteral("an embedded test") },
						 { QStringLiteral("code"), Type::Text, false, QStringLiteral("a test script") },
						 { QStringLiteral("file"), Type::Text, false, QStringLiteral("a .test.js file (read only)") } },
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Run Test")), {}, {} },
					 {}, [](CommandContext& context, const Args& args) {
						 const int given = int(args.contains(QStringLiteral("name"))) + int(args.contains(QStringLiteral("code"))) + int(args.contains(QStringLiteral("file")));
						 if (given == 0)
							 return failure(QStringLiteral("command.missingArgument"), { QStringLiteral("test.run"), QStringLiteral("name") });
						 if (given > 1)
							 return failure(QStringLiteral("command.badArgument"), { QStringLiteral("test.run"), QStringLiteral("code") });
						 if (args.contains(QStringLiteral("name")))
						 {
							 const ProjectTest* test = context.project.test(args.value(QStringLiteral("name")).toString());
							 if (!test)
								 return failure(QStringLiteral("test.unknownTest"), { args.value(QStringLiteral("name")).toString() });
							 return runOne(context, test->name, test->code);
						 }
						 if (args.contains(QStringLiteral("code")))
							 return runOne(context, QString(), args.value(QStringLiteral("code")).toString());
						 const QString path = args.value(QStringLiteral("file")).toString();
						 QFile file(path);
						 if (!file.open(QIODevice::ReadOnly))
						 {
							 CommandResult refused = failure(QStringLiteral("file.readFailed"), { path, file.errorString() });
							 refused.diagnostics.front().source = Diagnostic::Source::File;
							 return refused;
						 }
						 // One byte past the limit is enough for the runner to refuse a script that is too large.
						 return runOne(context, QFileInfo(path).fileName(), QString::fromUtf8(file.read(qint64(ScenarioLimits::defaultMaxScriptBytes) + 1)));
					 });

		registry.add({ QStringLiteral("test.runAll"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Runs every scenario test of the project, each on a private copy; returns their results.")),
					   {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Run All Tests")), {}, QStringLiteral(":/icons/commands/test.runAll.svg") },	// T-206: Tools > Automation
					 {}, [](CommandContext& context, const Args&) {
						 std::vector<ProjectTest> tests = context.project.tests;
						 std::sort(tests.begin(), tests.end(), [](const ProjectTest& a, const ProjectTest& b) { return a.name < b.name; });
						 CommandResult all = success();
						 QVariantList results;
						 bool passed = true;
						 for (const ProjectTest& test : tests)
						 {
							 const ScenarioResult run = ScenarioRunner::run(testInput(context, test.name, test.code));
							 results.append(testResultData(run));
							 passed = passed && run.passed();
							 for (const Diagnostic& diagnostic : run.diagnostics())
								 all.diagnostics.push_back(diagnostic);
						 }
						 all.data = QVariantMap{ { QStringLiteral("passed"), passed }, { QStringLiteral("tests"), results } };
						 return all;
					 });
	}
}
