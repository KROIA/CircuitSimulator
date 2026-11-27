// @file ScenarioRunner.cpp
// @brief ScenarioRunner: a script against a private copy of the project, on a worker thread with its own event loop.
#include "commands/ScenarioRunner.h"
#include "commands/ScriptFrontEnd.h"
#include "TestCommands.h"
#include "ScriptEngine.h"
#include <QEventLoop>
#include <QJsonObject>
#include <QThread>
#include <memory>

namespace CircuitSimulator
{
	namespace
	{
		// The lines of the script log kept in the result; a script that logs in a loop would fill the memory.
		constexpr int kMaxLogLines = 10000;
		// Simulated time is compared with this slack: a run to exactly the limit is allowed.
		constexpr double kTimeSlack = 1e-9;

		CommandResult timeLimitFailure(double seconds)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Command;
			diagnostic.code = QStringLiteral("script.timeLimit");
			diagnostic.arguments = QStringList{ QString::number(seconds) };
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		double simulatedTime(const CommandContext& context)
		{
			if (!context.runner)
				return 0.0;
			const std::shared_ptr<const Frame> frame = context.runner->frame();
			return frame ? frame->time : 0.0;
		}

		// The private copy becomes the context's project as file.open would make it: root block, its first sheet,
		// every definition counted as saved.
		void installCopy(CommandContext& context, const Project& project, const QString& path)
		{
			context.project = project;
			context.path = path;
			context.block = context.project.root;
			const Definition* root = context.project.definition(context.block);
			context.sheet = root && !root->sheets().empty() ? root->sheets().front().id() : 0;
			for (const auto& [id, definition] : context.project.definitions())
				context.saved[id] = SavedDefinition{ definition.stamp(), definition.revision };
		}

		// The whole run, on the calling thread: it owns the registry, the context, the engine and the event loop that
		// carries the engine's method calls (ScriptHost runs the script on a thread of its own and calls the handlers on
		// the engine's thread).
		ScenarioResult runHere(const ScenarioInput& input)
		{
			ScenarioResult result;
			result.testName = input.name;
			CommandRegistry registry;
			addStandardCommands(registry);
			CommandContext context;
			context.libraries = input.libraries;
			if (input.project)
				installCopy(context, *input.project, input.path);
			else if (!input.path.isEmpty())
			{
				const CommandResult opened = registry.run(QStringLiteral("file.open"), context, { { QStringLiteral("path"), input.path } });
				if (!opened.ok)
				{
					result.phase = QStringLiteral("open");
					result.message = scriptErrorText(opened);
					return result;
				}
			}

			double timeLimit = input.limits.simulatedSeconds;	// test.timeLimit lowers it
			// A command for a script call or a test method: the time limit applies; a test run starts the simulation for
			// a command that needs it (T-203, Q9).
			const ScriptCommandRunner execute = [&](const QString& id, const QVariantMap& given) {
				QVariantMap arguments = given;
				const CommandInfo* info = registry.info(id);
				if (input.test && !context.runner && info && (info->flags & CommandFlag::SimulationMode) && !(info->flags & CommandFlag::EditMode)
					&& !context.project.root.isNull())
				{
					const CommandResult started = registry.run(QStringLiteral("sim.start"), context, { { QStringLiteral("threaded"), false } });
					if (!started.ok)
						return started;
				}
				if (id == QLatin1String("sim.start"))
					arguments.insert(QStringLiteral("threaded"), false);	// deterministic: sim.advance drives the run
				if (id == QLatin1String("sim.advance") && context.runner)
				{
					const double target = arguments.contains(QStringLiteral("to"))
											  ? arguments.value(QStringLiteral("to")).toDouble()
											  : simulatedTime(context) + arguments.value(QStringLiteral("seconds")).toDouble();
					if (target > timeLimit + kTimeSlack)
						return timeLimitFailure(timeLimit);
				}
				CommandResult commandResult = registry.run(id, context, arguments);
				if (simulatedTime(context) > timeLimit + kTimeSlack)
					return timeLimitFailure(timeLimit);
				return commandResult;
			};
			const ScriptCommandRunner runCommand = [&](const QString& id, const QVariantMap& given) {
				++result.calls;
				return execute(id, given);
			};

			ScriptHost::ScriptEngine engine;
			ScriptHost::ScriptEngine::Limits limits = engine.limits();
			limits.timeoutMs = input.limits.timeoutMs;
			limits.maxCalls = input.limits.maxCalls;
			engine.setLimits(limits);
			installScriptMethods(engine, registry.all(), runCommand);
			engine.setMethodGroupEnabled(ScriptGroup::files, input.allowFiles);
			// The scenario test methods and helpers (T-203); a run inside a run is refused.
			TestRunState testState;
			testState.context = &context;
			testState.execute = execute;
			testState.countCall = [&result]() { ++result.calls; };
			testState.result = &result;
			testState.timeLimit = &timeLimit;
			testState.maxTimeLimit = input.limits.simulatedSeconds;
			installTestMethods(engine, testState);
			engine.setMethodEnabled(QStringLiteral("test.run"), false);
			engine.setMethodEnabled(QStringLiteral("test.runAll"), false);
			QObject::connect(&engine, &ScriptHost::ScriptEngine::runLog, [&result](ScriptHost::ScriptEngine::RunId, const QString& text) {
				if (result.log.size() < kMaxLogLines)
					result.log.append(text);
				else if (result.log.size() == kMaxLogLines)
					result.log.append(QStringLiteral("(log truncated after %1 lines)").arg(kMaxLogLines));
			});

			// run() does not check the script against the methods; check() refuses an unknown or disabled method (the
			// files group) before anything runs, with its line.
			const ScriptHost::ScriptEngine::Check check = engine.check(input.code);
			if (!check.ok)
			{
				result.phase = check.phase;
				result.message = check.message;
				if (!check.didYouMean.isEmpty())
					result.message += QStringLiteral(" (did you mean '%1'?)").arg(check.didYouMean);
				result.line = check.line;
				return result;
			}

			QEventLoop loop;
			bool done = false;
			QJsonObject outcome;
			ScriptHost::ScriptEngine::RunOptions options;
			options.name = input.name;
			options.timeoutMs = input.limits.timeoutMs;
			options.maxCalls = input.limits.maxCalls;
			engine.run(input.code, options, [&](const QJsonObject& finished) {
				outcome = finished;
				done = true;
				loop.quit();
			});
			if (!done)	// the callback may come at once (a run that cannot start); quit() before exec() would be lost
				loop.exec();

			result.ok = outcome.value(QStringLiteral("status")).toString() == QLatin1String("ok");
			if (result.ok)
				result.value = outcome.value(QStringLiteral("result"));
			else
			{
				result.phase = outcome.value(QStringLiteral("phase")).toString();
				result.message = outcome.value(QStringLiteral("message")).toString();
				result.line = outcome.value(QStringLiteral("line")).toInt();
			}
			result.simulatedTime = simulatedTime(context);
			if (!input.recordingPath.isEmpty() && context.runner)	// T-206: Run Visibly replays it
				registry.run(QStringLiteral("sim.saveRecording"), context, { { QStringLiteral("path"), input.recordingPath } });
			return result;
		}
	}

	QString ScenarioResult::errorLine() const
	{
		if (ok)
			return {};
		QString text = QStringLiteral("error ") + phase;
		if (line > 0)
			text += QStringLiteral(" line ") + QString::number(line);
		return text + QStringLiteral(": ") + message;
	}

	ScenarioResult ScenarioRunner::run(const ScenarioInput& input)
	{
		CS_COMMAND_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (input.code.toUtf8().size() > input.limits.maxScriptBytes)
		{
			ScenarioResult result;
			result.phase = QStringLiteral("limit");
			result.message = QStringLiteral("the script is larger than %1 bytes").arg(input.limits.maxScriptBytes);
			return result;
		}
		ScenarioResult result;
		const std::unique_ptr<QThread> worker(QThread::create([&input, &result]() { result = runHere(input); }));
		worker->start();
		worker->wait();
		return result;
	}
}
