// @file CliRun.cpp
// @brief runCli: the CircuitSimCli run through registry commands (file.open, sim.start, sim.input, sim.advance, queries).
#include "commands/CliRun.h"
#include "commands/CommandRegistry.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <iterator>

namespace CircuitSimulator
{
	namespace
	{
		struct Expectation
		{
			double time = 0.0;
			QString signal;
			SignalValue value;
			double tolerance = 0.0;
		};

		// Reads the stimulus file: the stimuli as sim.input arguments, the expectations sorted by time.
		// On failure returns the problem: the JSON pointer of the bad entry, or the read / parse message.
		QString readStimulusFile(const QString& path, std::vector<QVariantMap>& stimuli, std::vector<Expectation>& expectations)
		{
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly))
				return file.errorString();
			QJsonParseError parseError;
			const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
			if (!document.isObject())
				return parseError.error != QJsonParseError::NoError ? parseError.errorString() : QStringLiteral("/");
			const QJsonObject root = document.object();
			const QJsonArray stimulusList = root.value(QStringLiteral("stimuli")).toArray();
			for (int i = 0; i < stimulusList.size(); ++i)
			{
				if (!stimulusList[i].isObject())
					return QStringLiteral("/stimuli/%1").arg(i);
				stimuli.push_back(stimulusList[i].toObject().toVariantMap());	// sim.input checks the fields
			}
			const QJsonArray expectationList = root.value(QStringLiteral("expectations")).toArray();
			for (int i = 0; i < expectationList.size(); ++i)
			{
				const QJsonObject entry = expectationList[i].toObject();
				Expectation expectation;
				const std::optional<SignalValue> value = toSignalValue(entry.value(QStringLiteral("value")).toVariant());
				if (!entry.value(QStringLiteral("time")).isDouble() || !entry.value(QStringLiteral("signal")).isString() || !value)
					return QStringLiteral("/expectations/%1").arg(i);
				expectation.time = entry.value(QStringLiteral("time")).toDouble();
				expectation.signal = entry.value(QStringLiteral("signal")).toString();
				expectation.value = *value;
				expectation.tolerance = entry.value(QStringLiteral("tolerance")).toDouble(0.0);
				expectations.push_back(expectation);
			}
			std::stable_sort(expectations.begin(), expectations.end(), [](const Expectation& a, const Expectation& b) { return a.time < b.time; });
			return {};
		}

		QString seconds(double time)
		{
			return QString::number(time, 'f', 3);
		}
	}

	int runCli(const CliOptions& options, QTextStream& out)
	{
		CS_COMMAND_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;

		const auto run = [&](const QString& id, const QVariantMap& arguments) {
			CommandResult result = registry.run(id, context, arguments);
			for (const Diagnostic& diagnostic : result.ok ? std::vector<Diagnostic>() : result.diagnostics)
				out << diagnosticLine(diagnostic) << '\n';
			return result;
		};
		const auto finish = [&out](bool passed) {
			out << (passed ? "result pass\n" : "result fail\n");
			out.flush();
			return passed ? 0 : 1;
		};

		if (!run(QStringLiteral("file.open"), { { QStringLiteral("path"), options.project } }).ok)
			return finish(false);

		struct PageExport
		{
			const char* kind;
			const char* command;
			QString file;
		};
		const PageExport pageExports[] = { { "pdf", "file.exportPdf", options.exportPdf },
										   { "svg", "file.exportSvg", options.exportSvg },
										   { "png", "file.exportPng", options.exportPng } };
		const bool exportRun = std::any_of(std::begin(pageExports), std::end(pageExports), [](const PageExport& entry) { return !entry.file.isEmpty(); });
		if (!options.reportKind.isEmpty() || exportRun)
		{
			bool passed = true;
			if (!options.reportKind.isEmpty())
			{
				const CommandResult exported = run(QStringLiteral("report.export"), { { QStringLiteral("kind"), options.reportKind }, { QStringLiteral("file"), options.reportFile } });
				if (exported.ok)
					out << "report " << options.reportKind << ' ' << exported.data.toInt() << " rows " << options.reportFile << '\n';
				passed = exported.ok;
			}
			// Page export (T-110): the whole document into each file asked for.
			for (const PageExport& entry : pageExports)
			{
				if (entry.file.isEmpty() || !passed)
					continue;
				const CommandResult exported = run(QString::fromLatin1(entry.command), { { QStringLiteral("file"), entry.file },
																						 { QStringLiteral("scope"), QStringLiteral("all") },
																						 { QStringLiteral("reports"), options.reports } });
				const QVariantMap data = exported.data.toMap();
				if (exported.ok)
					out << "export " << entry.kind << ' ' << data.value(QStringLiteral("pages")).toInt() << " pages "
						<< data.value(QStringLiteral("files")).toStringList().join(QStringLiteral(", ")) << '\n';
				passed = exported.ok;
			}
			return finish(passed);
		}

		std::vector<QVariantMap> stimuli;
		std::vector<Expectation> expectations;
		if (!options.stimuli.isEmpty())
		{
			const QString problem = readStimulusFile(options.stimuli, stimuli, expectations);
			if (!problem.isEmpty())
			{
				Diagnostic bad;
				bad.source = Diagnostic::Source::Command;
				bad.code = QStringLiteral("cli.badStimulusFile");
				bad.arguments = QStringList{ options.stimuli, problem };
				out << diagnosticLine(bad) << '\n';
				return finish(false);
			}
		}

		if (!run(QStringLiteral("sim.start"), {}).ok)
			return finish(false);
		// Potentials and pin currents are recorded only when added (T-172); signals are recorded anyway.
		if (!options.trace.isEmpty() || !options.exportTiming.isEmpty())
			for (const QString& notation : options.watch)
				if (!run(QStringLiteral("trace.add"), { { QStringLiteral("signal"), notation } }).ok)
					return finish(false);
		double end = options.time;
		for (const QVariantMap& stimulus : stimuli)
		{
			// Kind `parameter` (T-180) is sim.setParameter {target, key, value, time}; the other kinds are sim.input.
			QVariantMap arguments = stimulus;
			const bool parameter = arguments.value(QStringLiteral("kind")).toString() == QLatin1String("parameter");
			if (parameter)
				arguments.remove(QStringLiteral("kind"));
			if (!run(parameter ? QStringLiteral("sim.setParameter") : QStringLiteral("sim.input"), arguments).ok)
				return finish(false);
			end = std::max(end, stimulus.value(QStringLiteral("time"), 0.0).toDouble());
		}

		bool passed = true;
		for (const Expectation& expectation : expectations)
		{
			if (!run(QStringLiteral("sim.advance"), { { QStringLiteral("to"), expectation.time } }).ok)
				return finish(false);
			const CommandResult reading = run(QStringLiteral("query.signal"), { { QStringLiteral("signal"), expectation.signal } });
			const std::optional<SignalValue> actual = reading.ok ? toSignalValue(reading.data) : std::nullopt;
			const bool ok = signalMatches(actual, expectation.value, expectation.tolerance);
			passed = passed && ok;
			out << "expect " << seconds(expectation.time) << ' ' << expectation.signal << ' ' << valueText(expectation.value)
				<< (ok ? QStringLiteral(": pass") : QStringLiteral(": FAIL got ") + (actual ? valueText(*actual) : QStringLiteral("nothing"))) << '\n';
			end = std::max(end, expectation.time);
		}

		const CommandResult advanced = run(QStringLiteral("sim.advance"), { { QStringLiteral("to"), end } });
		if (!advanced.ok)
			return finish(false);
		out << "time " << seconds(advanced.data.toDouble()) << '\n';
		for (const QString& notation : options.watch)
		{
			const CommandResult reading = run(QStringLiteral("query.signal"), { { QStringLiteral("signal"), notation } });
			const std::optional<SignalValue> value = reading.ok ? toSignalValue(reading.data) : std::nullopt;
			if (value)
				out << "signal " << notation << ' ' << valueText(*value) << '\n';
			passed = passed && value.has_value();
		}
		if (!options.trace.isEmpty())
		{
			const CommandResult exported = run(QStringLiteral("trace.exportCsv"), { { QStringLiteral("file"), options.trace },
																					{ QStringLiteral("signals"), options.watch.join(QLatin1Char(',')) } });
			if (exported.ok)
				out << "trace " << options.watch.size() << " signals " << exported.data.toInt() << " rows " << options.trace << '\n';
			passed = passed && exported.ok;
		}
		if (!options.exportTiming.isEmpty())
		{
			const CommandResult exported = run(QStringLiteral("trace.exportTiming"), { { QStringLiteral("file"), options.exportTiming },
																					   { QStringLiteral("signals"), options.watch.join(QLatin1Char(',')) } });
			if (exported.ok)
				out << "timing " << exported.data.toInt() << " lanes " << options.exportTiming << '\n';
			passed = passed && exported.ok;
		}
		for (const QString& line : run(QStringLiteral("query.diagnostics"), {}).data.toStringList())
			out << line << '\n';
		return finish(passed);
	}
}
