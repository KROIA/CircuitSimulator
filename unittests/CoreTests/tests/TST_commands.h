// @file TST_commands.h
// @brief Tests of the command registry (05-editor-architecture section 2) and the CLI run (06 section 5): argument
// and mode checks, edit commands and queries, the latch through the registry against the Simulation, the CLI output.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_simulation.h"
#include <QRegularExpression>
#include <QTemporaryDir>

namespace CommandTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SimulationTestHelpers;

	const QString kLatchStimuliPath = QStringLiteral(":/examples/latch.stim.json");

	inline QString firstCode(const CommandResult& result)
	{
		return result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
	}

	// The id of the first part with `tag` in query.parts.
	inline qulonglong partWithTag(const CommandRegistry& registry, CommandContext& context, const QString& tag)
	{
		for (const QVariant& part : registry.run(QStringLiteral("query.parts"), context).data.toList())
			if (part.toMap().value(QStringLiteral("tag")).toString() == tag)
				return part.toMap().value(QStringLiteral("id")).toULongLong();
		return 0;
	}

	inline QString cliOutput(const CliOptions& options, int& exitCode)
	{
		QString text;
		QTextStream out(&text);
		exitCode = runCli(options, out);
		return text;
	}
}

class TST_commands : public UnitTest::Test
{
	TEST_CLASS(TST_commands)
public:
	TST_commands()
		: Test("TST_commands")
	{
		ADD_TEST(TST_commands::registryChecks);
		ADD_TEST(TST_commands::editAndQueries);
		ADD_TEST(TST_commands::latchMatchesDirect);
		ADD_TEST(TST_commands::cliSample);
	}

private:
	TEST_FUNCTION(registryChecks)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		QStringList ids;
		for (const CommandInfo& info : registry.all())
			ids.append(info.id);
		// Stable names: the GUI, ScriptHost and the LLM bind to them.
		TEST_COMPARE(ids.join(' '), QString("edit.addWire edit.bindDevice edit.delete edit.place edit.setActionBinding edit.setParameter "
											"edit.setTag edit.setTerminal erc.run file.open file.save query.devices query.diagnostics "
											"query.parts query.signal sim.advance sim.input sim.start sim.stop"));
		TEST_ASSERT(!registry.add({ QStringLiteral("file.open"), {}, {}, CommandFlag::EditMode }, {}, [](CommandContext&, const QVariantMap&) { return CommandResult(); }));
		TEST_ASSERT(registry.info(QStringLiteral("query.signal")) && (registry.info(QStringLiteral("query.signal"))->flags & CommandFlag::Query));

		CommandContext context;
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("no.such"), context)), QString("command.unknown"));
		TEST_ASSERT(!registry.isEnabled(QStringLiteral("sim.advance"), context));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 1.0 } })), QString("command.disabled"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("file.open"), context)), QString("command.missingArgument"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("file.open"), context, { { "path", 5 } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath }, { "x", 1 } })), QString("command.unknownArgument"));
		const CommandResult missing = registry.run(QStringLiteral("file.open"), context, { { "path", ":/examples/missing.csim" } });
		TEST_ASSERT(!missing.ok && firstCode(missing) == "file.readFailed" && missing.diagnostics.front().source == Diagnostic::Source::File);

		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(context.block == context.project.root && context.sheet != 0 && context.path == kLatchPath);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(context.simulating());
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.delete"), context, { { "element", 2 } })), QString("command.disabled"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.input"), context, { { "target", "K1.output" }, { "value", true } })), QString("sim.notAnAction"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("sim.input"), context, { { "target", "S2.switchManual" } })), QString("command.missingArgument"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("query.signal"), context, { { "signal", "Q9.on" } })), QString("notation.unknownName"));
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
		TEST_ASSERT(!context.simulating());
	}

	TEST_FUNCTION(editAndQueries)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		const int partCount = int(registry.run(QStringLiteral("query.parts"), context).data.toList().size());
		TEST_ASSERT(partCount > 5);
		TEST_ASSERT(partWithTag(registry, context, "S2") != 0);

		// Place a lamp: it gets the next free tag of its letter (P).
		const CommandResult placed = registry.run(QStringLiteral("edit.place"), context, { { "definition", "Lamp" }, { "x", 40 }, { "y", 10 } });
		TEST_ASSERT(placed.ok && placed.data.toULongLong() != 0);
		const qulonglong lamp = placed.data.toULongLong();
		TEST_COMPARE(int(registry.run(QStringLiteral("query.parts"), context).data.toList().size()), partCount + 1);
		TEST_COMPARE(partWithTag(registry, context, "P1"), lamp);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.place"), context, { { "definition", "No such part" }, { "x", 0 }, { "y", 0 } })),
					 QString("edit.unknownDefinition"));

		const CommandResult wire = registry.run(QStringLiteral("edit.addWire"), context, { { "points", QVariantList{ QVariantList{ 40, 8 }, QVariantList{ 40, 4 } } } });
		TEST_ASSERT(wire.ok && wire.data.toULongLong() != 0);
		TEST_ASSERT(registry.run(QStringLiteral("edit.setParameter"), context, { { "instance", lamp }, { "key", "ratedVoltage" }, { "value", 230.0 } }).ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.setParameter"), context, { { "instance", lamp }, { "key", "ratedVoltage" }, { "value", "high" } })),
					 QString("edit.refused"));
		TEST_ASSERT(registry.run(QStringLiteral("edit.setParameter"), context, { { "instance", lamp }, { "key", "ratedVoltage" } }).ok);	// back to the default

		qulonglong device = 0;
		for (const QVariant& entry : registry.run(QStringLiteral("query.devices"), context).data.toList())
			if (entry.toMap().value(QStringLiteral("tag")).toString() == "P1")
				device = entry.toMap().value(QStringLiteral("id")).toULongLong();
		TEST_ASSERT(device != 0);
		TEST_ASSERT(registry.run(QStringLiteral("edit.setTag"), context, { { "device", device }, { "tag", "H9" } }).ok);
		TEST_COMPARE(partWithTag(registry, context, "H9"), lamp);

		const qulonglong start = partWithTag(registry, context, "S2");
		TEST_ASSERT(registry.run(QStringLiteral("edit.setActionBinding"), context,
								 { { "instance", start }, { "key", "switchManual" }, { "binding", QVariantList{ QVariantMap{ { "kind", "key" }, { "key", "F5" } } } } })
						.ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.setActionBinding"), context,
											{ { "instance", start }, { "key", "switchManual" }, { "binding", QVariantList{ QVariantMap{ { "kind", "wish" } } } } })),
					 QString("command.badArgument"));
		TEST_ASSERT(registry.run(QStringLiteral("edit.setTerminal"), context, { { "instance", lamp }, { "pin", 1 }, { "designation", "X7" } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("edit.bindDevice"), context, { { "instance", lamp }, { "device", 0 } }).ok);
		TEST_COMPARE(partWithTag(registry, context, "H9"), qulonglong(0));
		TEST_ASSERT(registry.run(QStringLiteral("edit.delete"), context, { { "element", wire.data } }).ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.delete"), context, { { "element", wire.data } })), QString("edit.refused"));

		// ERC sees the new lamp's open pins.
		const QStringList findings = registry.run(QStringLiteral("erc.run"), context).data.toStringList();
		TEST_ASSERT_M(findings.filter(QRegularExpression("^warning erc.unconnectedPin \\(X\\d\\) at #" + QString::number(lamp))).size() == 2,
					  findings.join('\n').toStdString());

		// Save and open again: same parts.
		const QVariant parts = registry.run(QStringLiteral("query.parts"), context).data;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("edited.csim");
		TEST_ASSERT(registry.run(QStringLiteral("file.save"), context, { { "path", path } }).ok);
		TEST_ASSERT(context.path == path);
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", path } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("query.parts"), context).data == parts);
	}

	// The latch through file.open, sim.start, sim.input, sim.advance gives the frames of the Simulation driven directly.
	TEST_FUNCTION(latchMatchesDirect)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		Simulation direct(compiled(project));
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);

		const struct
		{
			const char* target;
			bool value;
			double time;
		} inputs[] = { { "S2.switchManual", true, 0.1 }, { "S2.switchManual", false, 0.15 }, { "S1.switchManual", true, 0.4 }, { "S1.switchManual", false, 0.45 } };
		for (const auto& input : inputs)
		{
			TEST_ASSERT(registry.run(QStringLiteral("sim.input"), context, { { "target", input.target }, { "value", input.value }, { "time", input.time } }).ok);
			post(direct, project, input.target, Keys::kSwitchManual, Stimulus::Kind::SetInput, input.value, input.time);
		}

		for (double checkpoint : { 0.05, 0.12, 0.2, 0.35, 0.41, 0.5, 1.0 })
		{
			const CommandResult advanced = registry.run(QStringLiteral("sim.advance"), context, { { "to", checkpoint } });
			direct.advance(checkpoint - direct.time());
			TEST_ASSERT(advanced.ok && std::abs(advanced.data.toDouble() - checkpoint) < 1e-9);
			TEST_ASSERT_M(dump(*context.runner->frame()) == dump(*direct.frame()), "at " + std::to_string(checkpoint));
			if (checkpoint == 0.2)
			{
				TEST_ASSERT(registry.run(QStringLiteral("query.signal"), context, { { "signal", "K1.output" } }).data == QVariant(true));
			}
		}
		TEST_ASSERT(registry.run(QStringLiteral("query.signal"), context, { { "signal", "K1.output" } }).data == QVariant(false));

		// Run until a signal condition: K1 pulls in 15 ms after a new press.
		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), context, { { "target", "S2.switchManual" }, { "value", true } }).ok);
		const CommandResult until = registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 1.0 }, { "signal", "K1.output" }, { "value", true } });
		TEST_ASSERT_M(until.ok && std::abs(until.data.toDouble() - 1.016) < 1e-9, std::to_string(until.data.toDouble()));
		TEST_ASSERT(registry.run(QStringLiteral("query.diagnostics"), context).ok);
	}

	TEST_FUNCTION(cliSample)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		CliOptions options;
		options.project = kLatchPath;
		options.stimuli = kLatchStimuliPath;
		options.time = 4.0;
		options.watch = QStringList{ "K1.output", "T1.progress", "M1.on" };
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_COMPARE(exitCode, 0);
		const QString golden = QStringLiteral(
			"expect 0.050 K1.output false: pass\n"
			"expect 0.200 K1.output true: pass\n"
			"expect 0.200 M1.on true: pass\n"
			"expect 1.000 H1.on false: pass\n"
			"expect 1.000 T1.progress 0.29: pass\n"
			"expect 1.000 G1.L+ 24: pass\n"
			"expect 3.200 H1.on true: pass\n"
			"expect 3.600 K1.output false: pass\n"
			"expect 3.600 M1.on false: pass\n"
			"expect 3.600 H1.on false: pass\n"
			"time 4.000\n"
			"signal K1.output false\n"
			"signal T1.progress 0\n"
			"signal M1.on false\n"
			"result pass\n");
		TEST_ASSERT_M(output == golden, output.toStdString());

		// A wrong expectation fails the run.
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		QFile wrong(dir.filePath("wrong.stim.json"));
		TEST_ASSERT(wrong.open(QIODevice::WriteOnly));
		wrong.write(R"({ "stimuli": [ { "time": 0.1, "target": "S2.switchManual", "value": true } ],
						 "expectations": [ { "time": 0.2, "signal": "K1.output", "value": false } ] })");
		wrong.close();
		options.stimuli = wrong.fileName();
		options.watch.clear();
		const QString failed = cliOutput(options, exitCode);
		TEST_COMPARE(exitCode, 1);
		TEST_ASSERT_M(failed.startsWith("expect 0.200 K1.output false: FAIL got true\n") && failed.endsWith("result fail\n"), failed.toStdString());

		// A broken file, a target that is no action, a missing project.
		QFile broken(dir.filePath("broken.stim.json"));
		TEST_ASSERT(broken.open(QIODevice::WriteOnly));
		broken.write(R"({ "expectations": [ { "signal": "K1.output", "value": true } ] })");
		broken.close();
		options.stimuli = broken.fileName();
		TEST_ASSERT(cliOutput(options, exitCode).contains("error cli.badStimulusFile") && exitCode == 1);
		QFile notAction(dir.filePath("notAction.stim.json"));
		TEST_ASSERT(notAction.open(QIODevice::WriteOnly));
		notAction.write(R"({ "stimuli": [ { "time": 0.1, "target": "K1.output", "value": true } ] })");
		notAction.close();
		options.stimuli = notAction.fileName();
		TEST_ASSERT(cliOutput(options, exitCode).contains("sim.notAnAction (K1.output)") && exitCode == 1);
		options.project = ":/examples/missing.csim";
		TEST_ASSERT(cliOutput(options, exitCode).contains("file.readFailed") && exitCode == 1);
	}
};

TEST_INSTANTIATE(TST_commands);
