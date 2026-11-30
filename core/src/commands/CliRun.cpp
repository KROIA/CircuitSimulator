// @file CliRun.cpp
// @brief runCli: the CircuitSimCli run through registry commands (file.open, sim.start, sim.input, sim.advance, queries).
#include "commands/CliRun.h"
#include "commands/CommandRegistry.h"
#include "commands/Grading.h"
#include "commands/ScenarioRunner.h"
#include "commands/StimulusFile.h"
#include "TestCommands.h"
#include "file/ProjectFile.h"
#include "file/ReportWriter.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <iterator>

namespace CircuitSimulator
{
	namespace
	{
		QString seconds(double time)
		{
			return QString::number(time, 'f', 3);
		}

		// The script run of the CLI (T-202): the script against a private copy of the project, on a worker thread.
		int runScript(const CliOptions& options, QTextStream& out)
		{
			const auto finish = [&out](bool passed) {
				out << (passed ? "result pass\n" : "result fail\n");
				out.flush();
				return passed ? 0 : 1;
			};
			QFile file(options.script);
			if (!file.open(QIODevice::ReadOnly))
			{
				Diagnostic bad;
				bad.source = Diagnostic::Source::Command;
				bad.code = QStringLiteral("cli.badScriptFile");
				bad.arguments = QStringList{ options.script, file.errorString() };
				out << diagnosticLine(bad) << '\n';
				return finish(false);
			}
			ScenarioInput input;
			input.limits.timeoutMs = options.timeoutMs;
			// One byte past the limit is enough for the runner to refuse a script that is too large.
			input.code = QString::fromUtf8(file.read(qint64(input.limits.maxScriptBytes) + 1));
			input.name = QFileInfo(options.script).fileName();
			input.path = options.project;
			if (options.project.isEmpty())
			{
				// No project: a new untitled one, as the window starts with (I-060), so edit.place has a sheet.
				CommandRegistry registry;
				addStandardCommands(registry);
				CommandContext fresh;
				registry.run(QStringLiteral("file.new"), fresh);
				input.project = fresh.project;
			}
			input.libraries = loadStandardLibraries();	// edit.place takes a part the project lacks from them (I-060)
			input.allowFiles = options.allowFiles;
			const ScenarioResult result = ScenarioRunner::run(input);
			for (const QString& line : result.log)
				out << line << '\n';
			if (result.ok && !result.value.isNull() && !result.value.isUndefined())
				out << "value " << QJsonDocument(QJsonArray{ result.value }).toJson(QJsonDocument::Compact).mid(1).chopped(1) << '\n';
			if (!result.ok)
				out << result.errorLine() << '\n';
			return finish(result.ok);
		}

		// The test run of the CLI (T-203): a .test.js file, an embedded test by name, or all embedded tests, each private.
		int runTests(const CliOptions& options, QTextStream& out)
		{
			const auto finish = [&out](bool passed) {
				out << (passed ? "result pass\n" : "result fail\n");
				out.flush();
				return passed ? 0 : 1;
			};
			const auto refuse = [&out, &finish](const QString& code, const QStringList& arguments, Diagnostic::Source source) {
				Diagnostic bad;
				bad.source = source;
				bad.code = code;
				bad.arguments = arguments;
				out << diagnosticLine(bad) << '\n';
				return finish(false);
			};
			CommandRegistry registry;
			addStandardCommands(registry);
			CommandContext context;
			context.libraries = loadStandardLibraries();	// testInput hands them to each run (edit.place, I-060)
			if (!options.project.isEmpty())
			{
				const CommandResult opened = registry.run(QStringLiteral("file.open"), context, { { QStringLiteral("path"), options.project } });
				if (!opened.ok)
				{
					for (const Diagnostic& diagnostic : opened.diagnostics)
						out << diagnosticLine(diagnostic) << '\n';
					return finish(false);
				}
			}

			// What runs: name and code of each test.
			std::vector<std::pair<QString, QString>> tests;
			const bool all = options.test == QLatin1String("all");
			if (all)
			{
				for (const ProjectTest& test : context.project.tests)
					tests.emplace_back(test.name, test.code);
				std::sort(tests.begin(), tests.end());
			}
			else if (QFileInfo(options.test).isFile())
			{
				QFile file(options.test);
				if (!file.open(QIODevice::ReadOnly))
					return refuse(QStringLiteral("file.readFailed"), { options.test, file.errorString() }, Diagnostic::Source::File);
				// One byte past the limit is enough for the runner to refuse a script that is too large.
				tests.emplace_back(QFileInfo(options.test).fileName(), QString::fromUtf8(file.read(qint64(ScenarioLimits::defaultMaxScriptBytes) + 1)));
			}
			else if (const ProjectTest* embedded = context.project.test(options.test))
				tests.emplace_back(embedded->name, embedded->code);
			else
				return refuse(QStringLiteral("test.unknownTest"), { options.test }, Diagnostic::Source::Test);

			bool passed = true;
			for (const auto& [name, code] : tests)
			{
				ScenarioInput input = testInput(context, name, code);
				input.limits.timeoutMs = options.timeoutMs;
				const ScenarioResult result = ScenarioRunner::run(input);
				if (all)
					out << "test " << name << '\n';
				for (const QString& line : result.testLines())
					out << line << '\n';
				passed = passed && result.passed();
			}
			return finish(passed);
		}

		// The grading run of the CLI (T-205, Q13): the test against every submission, then the report files.
		int runGrade(const CliOptions& options, QTextStream& out)
		{
			const auto refuse = [&out](const Diagnostic& diagnostic) {
				out << diagnosticLine(diagnostic) << '\n';
				out.flush();
				return 1;
			};
			const auto refusal = [&refuse](Diagnostic::Source source, const QString& code, const QStringList& arguments) {
				Diagnostic bad;
				bad.source = source;
				bad.code = code;
				bad.arguments = arguments;
				return refuse(bad);
			};
			GradingOptions grading;
			grading.timeoutMs = options.timeoutMs;
			grading.isolate = options.isolate && options.gradeChild.isEmpty();
			GradingReport report;
			Diagnostic error;

			// The child of an isolated run: one submission, its result as one JSON line.
			if (!options.gradeChild.isEmpty())
			{
				GradedSubmission graded;
				if (gradeSubmissions(options.grade, { options.gradeChild }, grading, report, error) && !report.submissions.empty())
					graded = report.submissions.front();
				else
				{
					graded.file = QFileInfo(options.gradeChild).fileName();
					graded.error = QStringLiteral("open: ") + diagnosticLine(error);
				}
				out << QJsonDocument(graded.toJson()).toJson(QJsonDocument::Compact) << '\n';
				out.flush();
				return 0;
			}

			const QString reportSuffix = QFileInfo(options.report).suffix().toLower();
			if (reportSuffix != QLatin1String("xlsx") && reportSuffix != QLatin1String("csv"))
				return refusal(Diagnostic::Source::Command, QStringLiteral("grade.badReport"), { options.report });
			if (!options.reportChecks.isEmpty() && QFileInfo(options.reportChecks).suffix().toLower() != QLatin1String("csv"))
				return refusal(Diagnostic::Source::Command, QStringLiteral("grade.badReport"), { options.reportChecks });
			const QStringList submissions = findSubmissions(options.submissions);
			if (submissions.isEmpty())
				return refusal(Diagnostic::Source::Command, QStringLiteral("grade.noSubmissions"), { options.submissions });
			if (!gradeSubmissions(options.grade, submissions, grading, report, error))
				return refuse(error);

			const auto pointsText = [](double points) { return QString::number(points, 'g', 6); };
			const double max = report.maxPoints();
			for (const GradedSubmission& graded : report.submissions)
				out << "grade " << graded.file << ' ' << pointsText(graded.points()) << '/' << pointsText(max) << ' ' << graded.status() << '\n';
			const bool written = reportSuffix == QLatin1String("xlsx") ? writeReportXlsx(options.report, { report.summaryTable(), report.checksTable() }, error)
																		: writeReportCsv(options.report, report.summaryTable(), error);
			if (!written)
				return refuse(error);
			if (!options.reportChecks.isEmpty() && !writeReportCsv(options.reportChecks, report.checksTable(), error))
				return refuse(error);
			out << "graded " << report.submissions.size() << " submissions " << options.report << '\n';
			out.flush();
			return 0;
		}
	}

	int runCli(const CliOptions& options, QTextStream& out)
	{
		CS_COMMAND_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (!options.grade.isEmpty())
			return runGrade(options, out);
		if (!options.script.isEmpty())
			return runScript(options, out);
		if (!options.test.isEmpty())
			return runTests(options, out);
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

		StimulusFile stimulusFile;
		if (!options.stimuli.isEmpty())
		{
			const QString problem = readStimulusFile(options.stimuli, stimulusFile);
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
		for (const QVariantMap& stimulus : stimulusFile.stimuli)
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
		for (const StimulusExpectation& expectation : stimulusFile.expectations)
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
