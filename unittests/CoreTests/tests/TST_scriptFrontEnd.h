// @file TST_scriptFrontEnd.h
// @brief Tests of the ScriptHost front end of the registry and the headless ScenarioRunner (T-202, D-065 Q9/Q11/Q12):
// a method per command, schemas, groups, the command bridge, the sandbox refusals and limits, error lines, the private
// copy, determinism and the CLI script run.
#pragma once

#include "CircuitSimulator.h"
#include "ScriptEngine.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <iostream>

namespace ScriptFrontEndTestHelpers
{
	using namespace CircuitSimulator;

	inline ScenarioResult runScript(const QString& code, const QString& path = QStringLiteral(":/examples/latch.csim"), bool allowFiles = false,
									const ScenarioLimits& limits = {})
	{
		ScenarioInput input;
		input.code = code;
		input.path = path;
		input.allowFiles = allowFiles;
		input.limits = limits;
		return ScenarioRunner::run(input);
	}

	// The latch through the script front end: S2 starts K1 (self-holding), the motor runs.
	const QString kLatchScript = QStringLiteral(
		"sim.start({});\n"
		"sim.input({target: 'S2.switchManual', value: true});\n"
		"sim.advance({seconds: 0.1});\n"
		"sim.input({target: 'S2.switchManual', value: false});\n"
		"const t = sim.advance({to: 0.2});\n"
		"log('K1.output', query.signal({signal: 'K1.output'}));\n"
		"return {time: t, k1: query.signal({signal: 'K1.output'}), m1: query.signal({signal: 'M1.on'})};\n");
}

class TST_scriptFrontEnd : public UnitTest::Test
{
	TEST_CLASS(TST_scriptFrontEnd)
public:
	TST_scriptFrontEnd()
		: Test("TST_scriptFrontEnd")
	{
		ADD_TEST(TST_scriptFrontEnd::everyCommandIsAMethod);
		ADD_TEST(TST_scriptFrontEnd::fileWritersAreInFilesGroup);
		ADD_TEST(TST_scriptFrontEnd::resultConversion);
		ADD_TEST(TST_scriptFrontEnd::commandBridge);
		ADD_TEST(TST_scriptFrontEnd::filesGroupRefused);
		ADD_TEST(TST_scriptFrontEnd::unknownMethodRefused);
		ADD_TEST(TST_scriptFrontEnd::limitsStopScripts);
		ADD_TEST(TST_scriptFrontEnd::errorsCarryLines);
		ADD_TEST(TST_scriptFrontEnd::runsOnPrivateCopy);
		ADD_TEST(TST_scriptFrontEnd::deterministic);
		ADD_TEST(TST_scriptFrontEnd::manyCallsAreFast);
		ADD_TEST(TST_scriptFrontEnd::cliScript);
	}

private:
	// Every registered command has a method named by its id, with a valid one-object schema, its group and read-only
	// for a Query (Q9, Q12). Ids that are JavaScript keywords (file.new, edit.delete) are accepted too (risk 9).
	TEST_FUNCTION(everyCommandIsAMethod)
	{
		TEST_START;
		using namespace CircuitSimulator;

		CommandRegistry registry;
		addStandardCommands(registry);
		ScriptHost::ScriptEngine engine;
		const QStringList skipped = installScriptMethods(engine, registry.all(), [](const QString&, const QVariantMap&) { return CommandResult(); });
		TEST_ASSERT_M(skipped.isEmpty(), ("refused ids: " + skipped.join(", ")).toStdString());
		QStringList groups;
		for (const CommandInfo& info : registry.all())
		{
			TEST_ASSERT_M(engine.hasMethod(info.id), info.id.toStdString());
			const QJsonObject schema = scriptSchemaOf(info);
			TEST_COMPARE(schema.value("type").toString(), QString("object"));
			const QJsonObject properties = schema.value("properties").toObject();
			TEST_COMPARE(properties.size(), qsizetype(info.arguments.size()));
			for (const ArgumentInfo& argument : info.arguments)
			{
				const QJsonValue type = properties.value(argument.name).toObject().value("type");
				TEST_ASSERT_M(type.isString() || type.isArray(), (info.id + "." + argument.name).toStdString());
				TEST_COMPARE(schema.value("required").toArray().contains(argument.name), argument.required);
			}
			if (!groups.contains(scriptGroupOf(info)))
				groups.append(scriptGroupOf(info));
		}
		for (const ScriptHost::ScriptMethod& method : engine.methods())
		{
			const CommandInfo* info = registry.info(method.name());
			if (!info)
				continue;	// a built-in (log, sleep, ...)
			TEST_ASSERT_M(method.takesObject(), method.name().toStdString());
			TEST_COMPARE(method.group(), scriptGroupOf(*info));
			TEST_COMPARE(method.isReadOnly(), (info->flags & CommandFlag::Query) != 0);
		}
		groups.sort();
		TEST_COMPARE(groups.join(' '), QString("edit files read sim"));
		TEST_COMPARE(scriptGroupOf(*registry.info("query.signal")), ScriptGroup::read);
		TEST_COMPARE(scriptGroupOf(*registry.info("sim.advance")), ScriptGroup::sim);
		TEST_COMPARE(scriptGroupOf(*registry.info("trace.add")), ScriptGroup::sim);
		TEST_COMPARE(scriptGroupOf(*registry.info("edit.place")), ScriptGroup::edit);

		// The keyword ids run from a script.
		const ScenarioResult keywords = ScriptFrontEndTestHelpers::runScript("file.new({});\nedit.delete({element: 999});\n", QString());
		TEST_ASSERT_M(!keywords.ok && keywords.phase == "runtime" && keywords.line == 2, keywords.errorLine().toStdString());	// file.new ran, edit.delete was called
		const ScenarioResult created = ScriptFrontEndTestHelpers::runScript("file.new({});\nreturn query.sheets({}).length;\n", QString());
		TEST_ASSERT_M(created.ok && created.value.toInt() == 1, created.errorLine().toStdString());
	}

	// Q12 and risk 8: every command that writes a file is in the files group; a command with a file or path argument
	// outside it only reads.
	TEST_FUNCTION(fileWritersAreInFilesGroup)
	{
		TEST_START;
		using namespace CircuitSimulator;

		CommandRegistry registry;
		addStandardCommands(registry);
		const QStringList writers{ "file.save", "file.saveAs", "file.exportPdf", "file.exportPng", "file.exportSvg", "report.export",
								   "trace.exportCsv", "trace.exportTiming", "sim.saveRecording", "library.export" };
		for (const QString& id : writers)
		{
			TEST_ASSERT_M(registry.info(id), id.toStdString());
			TEST_COMPARE(scriptGroupOf(*registry.info(id)), ScriptGroup::files);
		}
		const QStringList readers{ "file.open", "file.updateDefinitions", "library.update", "query.libraryDefinitions", "query.outdatedDefinitions",
								   "block.setImage", "view.open", "test.run", "sim.replay" };	// an image file; an instance path
		QStringList unexpected;
		for (const CommandInfo& info : registry.all())
		{
			const bool takesFile = std::any_of(info.arguments.begin(), info.arguments.end(), [](const ArgumentInfo& argument) {
				return argument.name == "path" || argument.name == "file" || argument.name == "folder" || argument.name == "library";
			});
			if (takesFile && scriptGroupOf(info) != ScriptGroup::files && !readers.contains(info.id))
				unexpected.append(info.id);
			if (scriptGroupOf(info) == ScriptGroup::files && !writers.contains(info.id))
				unexpected.append(info.id + " (files group, not listed)");
		}
		TEST_ASSERT_M(unexpected.isEmpty(), ("check the files group: " + unexpected.join(", ")).toStdString());
	}

	TEST_FUNCTION(resultConversion)
	{
		TEST_START;
		using namespace CircuitSimulator;

		TEST_ASSERT(toScriptValue(QVariant()).isNull());
		TEST_COMPARE(toScriptValue(true), QJsonValue(true));
		TEST_COMPARE(toScriptValue(qulonglong(17)), QJsonValue(17.0));
		TEST_COMPARE(toScriptValue(QStringLiteral("K1")), QJsonValue("K1"));
		TEST_COMPARE(toScriptValue(QPoint(3, -4)), QJsonValue(QJsonArray{ 3, -4 }));
		TEST_COMPARE(toScriptValue(QStringList{ "a", "b" }), QJsonValue(QJsonArray{ "a", "b" }));
		const QVariantMap map{ { "id", 5 }, { "at", QPoint(1, 2) }, { "list", QVariantList{ 1.5, false } } };
		const QJsonObject object = toScriptValue(map).toObject();
		TEST_COMPARE(object.value("id"), QJsonValue(5.0));
		TEST_COMPARE(object.value("at"), QJsonValue(QJsonArray{ 1, 2 }));
		TEST_COMPARE(object.value("list"), QJsonValue(QJsonArray{ 1.5, false }));
	}

	// A command from JavaScript: arguments as one object, results as JSON, the log, the simulated time.
	TEST_FUNCTION(commandBridge)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const ScenarioResult result = ScriptFrontEndTestHelpers::runScript(ScriptFrontEndTestHelpers::kLatchScript);
		TEST_ASSERT_M(result.ok, result.errorLine().toStdString());
		const QJsonObject value = result.value.toObject();
		TEST_COMPARE(value.value("time").toDouble(), 0.2);
		TEST_COMPARE(value.value("k1"), QJsonValue(true));
		TEST_COMPARE(value.value("m1"), QJsonValue(true));
		TEST_COMPARE(result.log.join('|'), QString("K1.output true"));
		TEST_COMPARE(result.simulatedTime, 0.2);
		TEST_ASSERT(result.calls >= 8);

		// Element arguments take an id number or the notation; a list of points arrives as points.
		const ScenarioResult edit = ScriptFrontEndTestHelpers::runScript(
			"const k1 = query.devices({}).filter(d => d.tag === 'K1')[0];\n"
			"edit.setTag({device: k1.id, tag: 'K9'});\n"
			"edit.setTag({device: 'K9', tag: 'K7'});\n"
			"const wire = edit.addWire({points: [[200, 200], [204, 200]]});\n"
			"return [query.devices({}).filter(d => d.tag === 'K7').length, typeof wire];\n");
		TEST_ASSERT_M(edit.ok, edit.errorLine().toStdString());
		TEST_COMPARE(edit.value, QJsonValue(QJsonArray{ 1, "number" }));
	}

	// The files group is off unless allowed: a script using a file-writing method is refused before it runs.
	TEST_FUNCTION(filesGroupRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString target = dir.filePath("copy.csim");
		const QString code = QStringLiteral("log('before');\nfile.saveAs({path: '%1'});\nreturn 1;\n").arg(target);
		const ScenarioResult refused = ScriptFrontEndTestHelpers::runScript(code);
		TEST_ASSERT_M(!refused.ok && refused.phase == "check" && refused.message.contains("file.saveAs") && refused.line == 2, refused.errorLine().toStdString());
		TEST_ASSERT(refused.log.isEmpty());	// nothing ran
		TEST_ASSERT(!QFile::exists(target));
		// A name computed at run time is refused too: the method is not there.
		const ScenarioResult dynamic = ScriptFrontEndTestHelpers::runScript(QStringLiteral("const f = file['save' + 'As'];\nf({path: '%1'});\n").arg(target));
		TEST_ASSERT_M(!dynamic.ok, dynamic.errorLine().toStdString());
		TEST_ASSERT(!QFile::exists(target));

		const ScenarioResult allowed = ScriptFrontEndTestHelpers::runScript(code, QStringLiteral(":/examples/latch.csim"), true);
		TEST_ASSERT_M(allowed.ok && allowed.value.toInt() == 1, allowed.errorLine().toStdString());
		TEST_ASSERT(QFile::exists(target));
	}

	TEST_FUNCTION(unknownMethodRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const ScenarioResult unknown = ScriptFrontEndTestHelpers::runScript("log('x');\nquery.nothing({});\n");
		TEST_ASSERT_M(!unknown.ok && unknown.phase == "check" && unknown.line == 2 && unknown.message.contains("query.nothing"), unknown.errorLine().toStdString());
		TEST_ASSERT(unknown.log.isEmpty());
		// No file, network or process access in the engine: no require, no XMLHttpRequest.
		const ScenarioResult noFiles = ScriptFrontEndTestHelpers::runScript("return [typeof require, typeof XMLHttpRequest, typeof Qt];\n");
		TEST_ASSERT_M(noFiles.ok, noFiles.errorLine().toStdString());
		TEST_COMPARE(noFiles.value, QJsonValue(QJsonArray{ "undefined", "undefined", "undefined" }));
		// A wrong argument is the schema's error at the call.
		const ScenarioResult wrongArgument = ScriptFrontEndTestHelpers::runScript("\nquery.signal({sginal: 'K1.output'});\n");
		TEST_ASSERT_M(!wrongArgument.ok && wrongArgument.line == 2 && wrongArgument.message.contains("sginal"), wrongArgument.errorLine().toStdString());
	}

	// Wall time, calls, simulated time and script size stop a script with a clear error (small limits for the test).
	TEST_FUNCTION(limitsStopScripts)
	{
		TEST_START;
		using namespace CircuitSimulator;

		ScenarioLimits limits;
		limits.timeoutMs = 300;
		const ScenarioResult looping = ScriptFrontEndTestHelpers::runScript("let i = 0;\nwhile (true) { i++; }\n", {}, false, limits);
		TEST_ASSERT_M(!looping.ok && looping.phase == "limit", looping.errorLine().toStdString());

		limits = ScenarioLimits();
		limits.maxCalls = 50;
		const ScenarioResult calling = ScriptFrontEndTestHelpers::runScript("for (;;) query.project({});\n", ":/examples/latch.csim", false, limits);
		TEST_ASSERT_M(!calling.ok && calling.phase == "limit" && calling.calls <= 51, calling.errorLine().toStdString());

		limits = ScenarioLimits();
		limits.simulatedSeconds = 1.0;
		const ScenarioResult late = ScriptFrontEndTestHelpers::runScript("sim.start({});\nsim.advance({to: 1});\nsim.advance({seconds: 0.5});\n", ":/examples/latch.csim", false, limits);
		TEST_ASSERT_M(!late.ok && late.phase == "runtime" && late.line == 3 && late.message.contains("script.timeLimit (1)"), late.errorLine().toStdString());
		TEST_COMPARE(late.simulatedTime, 1.0);
		const ScenarioResult stepped = ScriptFrontEndTestHelpers::runScript("sim.start({stepMs: 100});\nsim.step({count: 9});\nsim.step({count: 2});\n", ":/examples/latch.csim", false, limits);
		TEST_ASSERT_M(!stepped.ok && stepped.line == 3 && stepped.message.contains("script.timeLimit"), stepped.errorLine().toStdString());

		limits = ScenarioLimits();
		limits.maxScriptBytes = 16;
		const ScenarioResult large = ScriptFrontEndTestHelpers::runScript("log('this script is too long');\n", {}, false, limits);
		TEST_ASSERT_M(!large.ok && large.phase == "limit" && large.message.contains("16 bytes"), large.errorLine().toStdString());
		TEST_COMPARE(ScenarioLimits().maxScriptBytes, 1024 * 1024);
		TEST_COMPARE(ScenarioLimits().timeoutMs, 60000);
		TEST_COMPARE(ScenarioLimits().maxCalls, 200000);
		TEST_COMPARE(ScenarioLimits().simulatedSeconds, 3600.0);
	}

	// A failed command throws with its diagnostic lines and the script line; a syntax error has its line too.
	TEST_FUNCTION(errorsCarryLines)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const ScenarioResult disabled = ScriptFrontEndTestHelpers::runScript("// no sim.start\n\nsim.input({target: 'S2.switchManual', value: true});\n");
		TEST_ASSERT_M(!disabled.ok && disabled.phase == "runtime" && disabled.line == 3 && disabled.message.contains("error command.disabled (sim.input)"),
					  disabled.errorLine().toStdString());
		TEST_ASSERT(disabled.errorLine().startsWith("error runtime line 3: "));

		const ScenarioResult badTarget = ScriptFrontEndTestHelpers::runScript("sim.start({});\nlog('started');\nsim.input({target: 'K1.output', value: true});\n");
		TEST_ASSERT_M(!badTarget.ok && badTarget.line == 3 && badTarget.message.contains("sim.notAnAction"), badTarget.errorLine().toStdString());
		TEST_COMPARE(badTarget.log.join('|'), QString("started"));

		// Caught in the script, the error is a value like any other.
		const ScenarioResult caught = ScriptFrontEndTestHelpers::runScript("try { sim.advance({seconds: 1}); } catch (e) { return String(e.message || e); }\n");
		TEST_ASSERT_M(caught.ok && caught.value.toString().contains("command.disabled"), (caught.errorLine() + " " + caught.value.toString()).toStdString());

		const ScenarioResult syntax = ScriptFrontEndTestHelpers::runScript("log('a');\nlet x = ;\n");
		TEST_ASSERT_M(!syntax.ok && syntax.phase == "syntax" && syntax.line == 2, syntax.errorLine().toStdString());

		const ScenarioResult missing = ScriptFrontEndTestHelpers::runScript("return 1;\n", ":/examples/none.csim");
		TEST_ASSERT_M(!missing.ok && missing.phase == "open" && missing.message.contains("file.readFailed"), missing.errorLine().toStdString());
	}

	// Q11: the run works on a copy; the caller's project, simulation and file stay as they were.
	TEST_FUNCTION(runsOnPrivateCopy)
	{
		TEST_START;
		using namespace CircuitSimulator;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok);
		const QByteArray before = writeProject(session.context().project);
		const int undoBefore = session.undoStack().count();

		ScenarioInput input;
		input.project = session.context().project;
		input.path = session.context().path;
		input.code = QStringLiteral("edit.setTag({device: 'K1', tag: 'K5'});\n"
									"edit.delete({element: 'H1'});\n"
									"project.setProperties({title: 'changed'});\n"
									"sim.start({});\nsim.advance({seconds: 1});\n"
									"return [query.devices({}).filter(d => d.tag === 'K5').length, query.project({}).properties.title];\n");
		const ScenarioResult result = ScenarioRunner::run(input);
		TEST_ASSERT_M(result.ok, result.errorLine().toStdString());
		TEST_COMPARE(result.value, QJsonValue(QJsonArray{ 1, "changed" }));
		TEST_ASSERT(writeProject(session.context().project) == before);
		TEST_ASSERT(!session.context().simulating());
		TEST_COMPARE(session.undoStack().count(), undoBefore);
	}

	// The same script gives the same result and log each time (unthreaded simulation, fresh context).
	TEST_FUNCTION(deterministic)
	{
		TEST_START;
		using namespace CircuitSimulator;

		// threaded: true is ignored: a scenario run is always unthreaded.
		const QString code = QString(ScriptFrontEndTestHelpers::kLatchScript).replace("sim.start({});", "sim.start({threaded: true});");
		const ScenarioResult first = ScriptFrontEndTestHelpers::runScript(code);
		const ScenarioResult second = ScriptFrontEndTestHelpers::runScript(code);
		TEST_ASSERT_M(first.ok && second.ok, (first.errorLine() + second.errorLine()).toStdString());
		TEST_COMPARE(first.value, second.value);
		TEST_COMPARE(first.log, second.log);
		TEST_COMPARE(first.calls, second.calls);
		TEST_COMPARE(first.value.toObject().value("time").toDouble(), 0.2);
	}

	// 10 000 command calls; Release must stay within 2 s (T-202 acceptance). The time is printed for the report.
	TEST_FUNCTION(manyCallsAreFast)
	{
		TEST_START;
		using namespace CircuitSimulator;

		QElapsedTimer timer;
		timer.start();
		const ScenarioResult result = ScriptFrontEndTestHelpers::runScript("let n = 0;\nfor (let i = 0; i < 10000; ++i) n += query.sheets({}).length;\nreturn n;\n");
		const qint64 ms = timer.elapsed();
		std::cout << "TST_scriptFrontEnd: 10000 calls in " << ms << " ms\n";
		TEST_ASSERT_M(result.ok && result.calls == 10000, result.errorLine().toStdString());
#ifdef NDEBUG
		TEST_ASSERT_M(ms < 2000, std::to_string(ms) + " ms");
#endif
	}

	// CircuitSimCli --script (runCli with CliOptions::script): the log, the value, errors and the result line.
	TEST_FUNCTION(cliScript)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const auto writeScript = [&dir](const QString& name, const QByteArray& code) {
			QFile file(dir.filePath(name));
			file.open(QIODevice::WriteOnly);
			file.write(code);
			return file.fileName();
		};
		CliOptions options;
		options.project = QStringLiteral(":/examples/latch.csim");
		options.script = writeScript("latch.js", ScriptFrontEndTestHelpers::kLatchScript.toUtf8());
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_COMPARE(exitCode, 0);
		TEST_ASSERT_M(output == "K1.output true\nvalue {\"k1\":true,\"m1\":true,\"time\":0.2}\nresult pass\n", output.toStdString());

		options.script = writeScript("fail.js", "log('one');\nsim.advance({seconds: 1});\n");
		const QString failed = cliOutput(options, exitCode);
		TEST_COMPARE(exitCode, 1);
		TEST_ASSERT_M(failed == "one\nerror runtime line 2: sim.advance: error command.disabled (sim.advance)\nresult fail\n", failed.toStdString());

		// The files group needs --allow-files.
		const QString target = dir.filePath("saved.csim");
		options.script = writeScript("save.js", QStringLiteral("file.saveAs({path: '%1'});\n").arg(target).toUtf8());
		TEST_ASSERT(cliOutput(options, exitCode).startsWith("error check line 1: ") && exitCode == 1 && !QFile::exists(target));
		options.allowFiles = true;
		TEST_ASSERT(cliOutput(options, exitCode) == "result pass\n" && exitCode == 0 && QFile::exists(target));

		options.script = dir.filePath("missing.js");
		TEST_ASSERT(cliOutput(options, exitCode).startsWith("error cli.badScriptFile (" + options.script) && exitCode == 1);
	}
};

TEST_INSTANTIATE(TST_scriptFrontEnd);
