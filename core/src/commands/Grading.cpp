// @file Grading.cpp
// @brief Grading (T-205): submissions found and graded one by one (in-process or in a child process), the summary and
// checks tables.
#include "commands/Grading.h"
#include "commands/CommandRegistry.h"
#include "commands/ScriptFrontEnd.h"
#include "TestCommands.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <algorithm>
#include <cmath>
#include <map>

namespace CircuitSimulator
{
	namespace
	{
		// A submission larger than this is not opened (a project of the course is far smaller).
		constexpr qint64 kMaxSubmissionBytes = 64 * 1024 * 1024;
		// A child process gets the script's wall time plus this for starting, opening and writing its result.
		constexpr int kChildGraceMs = 60000;

		QString gradingText(const char* text)
		{
			return QCoreApplication::translate("CircuitSimulator::Grading", text);
		}

		// The phase, line and message as the Error column shows them (ScenarioResult::errorLine without "error ").
		QString errorText(const QString& phase, int line, const QString& message)
		{
			QString text = phase;
			if (line > 0)
				text += QStringLiteral(" line ") + QString::number(line);
			return text + QStringLiteral(": ") + message;
		}

		// The check names of one submission: the label, else the description; a name met before gets " (2)", " (3)", ...
		void addChecks(GradedSubmission& graded, const std::vector<TestResult>& results)
		{
			std::map<QString, int> seen;
			for (const TestResult& result : results)
			{
				GradedCheck check;
				check.name = result.label.isEmpty() ? result.description() : result.label;
				const int count = ++seen[check.name];
				if (count > 1)
					check.name += QStringLiteral(" (%1)").arg(count);
				check.pass = result.pass;
				check.cell = result.pass ? QStringLiteral("pass") : QStringLiteral("FAIL") + result.failure();
				check.points = result.points;
				check.maxPoints = result.maxPoints;
				graded.checks.push_back(check);
			}
		}

		// The test file's text, as CliRun reads it (one byte past the limit, so the runner refuses a larger script).
		bool readTest(const QString& path, QString& code, Diagnostic& error)
		{
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly))
			{
				error = Diagnostic();
				error.source = Diagnostic::Source::File;
				error.code = QStringLiteral("file.readFailed");
				error.arguments = QStringList{ path, file.errorString() };
				return false;
			}
			code = QString::fromUtf8(file.read(qint64(ScenarioLimits::defaultMaxScriptBytes) + 1));
			return true;
		}

		// One submission in a child process: the program grades it with --grade-child and prints toJson() on one line.
		GradedSubmission gradeInChild(const QString& testFile, const QString& path, const GradingOptions& options)
		{
			GradedSubmission graded;
			graded.file = QFileInfo(path).fileName();
			const QString program = options.childProgram.isEmpty() ? QCoreApplication::applicationFilePath() : options.childProgram;
			QProcess child;
			child.setProcessChannelMode(QProcess::SeparateChannels);
			child.start(program, { QStringLiteral("--grade"), testFile, QStringLiteral("--grade-child"), path, QStringLiteral("--timeout"),
								   QString::number(options.timeoutMs / 1000.0, 'g', 12) });
			const bool finished = child.waitForFinished(options.timeoutMs > 0 ? options.timeoutMs + kChildGraceMs : -1);
			if (!finished)
			{
				child.kill();
				child.waitForFinished();
				graded.error = errorText(QStringLiteral("process"), 0, QStringLiteral("the grading process did not finish"));
				return graded;
			}
			const QList<QByteArray> lines = child.readAllStandardOutput().trimmed().split('\n');
			const QJsonDocument document = QJsonDocument::fromJson(lines.isEmpty() ? QByteArray() : lines.back().trimmed());
			if (child.exitStatus() != QProcess::NormalExit || !document.isObject())
			{
				graded.error = errorText(QStringLiteral("process"), 0,
										 child.exitStatus() != QProcess::NormalExit
											 ? QStringLiteral("the grading process crashed (exit code %1)").arg(child.exitCode())
											 : QStringLiteral("the grading process ended without a result (exit code %1)").arg(child.exitCode()));
				return graded;
			}
			return GradedSubmission::fromJson(document.object());
		}
	}

	// ---- GradedSubmission ----

	int GradedSubmission::checksPassed() const
	{
		return int(std::count_if(checks.begin(), checks.end(), [](const GradedCheck& check) { return check.pass; }));
	}

	double GradedSubmission::points() const
	{
		if (!ran)
			return 0.0;
		double sum = 0;
		for (const GradedCheck& check : checks)
			sum += check.points;
		return sum;
	}

	QString GradedSubmission::status() const
	{
		if (!ran)
			return QStringLiteral("error");
		return checksPassed() == int(checks.size()) ? QStringLiteral("pass") : QStringLiteral("fail");
	}

	QJsonObject GradedSubmission::toJson() const
	{
		QJsonArray results;
		for (const GradedCheck& check : checks)
			results.append(QJsonObject{ { QStringLiteral("name"), check.name },
										{ QStringLiteral("pass"), check.pass },
										{ QStringLiteral("cell"), check.cell },
										{ QStringLiteral("points"), check.points },
										{ QStringLiteral("maxPoints"), check.maxPoints } });
		return { { QStringLiteral("file"), file },
				 { QStringLiteral("author"), author },
				 { QStringLiteral("title"), title },
				 { QStringLiteral("ran"), ran },
				 { QStringLiteral("error"), error },
				 { QStringLiteral("checks"), results },
				 { QStringLiteral("simulatedTime"), simulatedTime },
				 { QStringLiteral("wallMs"), double(wallMs) } };
	}

	GradedSubmission GradedSubmission::fromJson(const QJsonObject& object)
	{
		GradedSubmission graded;
		graded.file = object.value(QStringLiteral("file")).toString();
		graded.author = object.value(QStringLiteral("author")).toString();
		graded.title = object.value(QStringLiteral("title")).toString();
		graded.ran = object.value(QStringLiteral("ran")).toBool();
		graded.error = object.value(QStringLiteral("error")).toString();
		for (const QJsonValue& value : object.value(QStringLiteral("checks")).toArray())
		{
			const QJsonObject entry = value.toObject();
			GradedCheck check;
			check.name = entry.value(QStringLiteral("name")).toString();
			check.pass = entry.value(QStringLiteral("pass")).toBool();
			check.cell = entry.value(QStringLiteral("cell")).toString();
			check.points = entry.value(QStringLiteral("points")).toDouble();
			check.maxPoints = entry.value(QStringLiteral("maxPoints")).toDouble();
			graded.checks.push_back(check);
		}
		graded.simulatedTime = object.value(QStringLiteral("simulatedTime")).toDouble();
		graded.wallMs = qint64(object.value(QStringLiteral("wallMs")).toDouble());
		return graded;
	}

	// ---- GradingReport ----

	double GradingReport::maxPoints() const
	{
		double ranMax = -1.0;
		double anyMax = 0.0;
		for (const GradedSubmission& graded : submissions)
		{
			double sum = 0;
			for (const GradedCheck& check : graded.checks)
				sum += check.maxPoints;
			anyMax = std::max(anyMax, sum);
			if (graded.ran)
				ranMax = std::max(ranMax, sum);
		}
		return ranMax >= 0 ? ranMax : anyMax;
	}

	QStringList GradingReport::checkNames() const
	{
		QStringList names;
		for (const GradedSubmission& graded : submissions)
			for (const GradedCheck& check : graded.checks)
				if (!names.contains(check.name))
					names.append(check.name);
		return names;
	}

	ReportTable GradingReport::summaryTable() const
	{
		ReportTable table;
		table.name = gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Summary"));
		table.headers = QStringList{ gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "File")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Author")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Title")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Checks passed")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Checks total")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Points")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Max points")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Score %")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Status")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Error")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Simulated time (s)")),
									 gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Wall ms")) };
		const double max = maxPoints();
		const int total = int(checkNames().size());
		for (const GradedSubmission& graded : submissions)
		{
			const double points = graded.points();
			const double score = max > 0 ? std::round(points / max * 1000.0) / 10.0 : 0.0;
			table.rows.push_back(QVariantList{ graded.file, graded.author, graded.title, graded.checksPassed(), total, points, max, score,
											   graded.status(), graded.error, std::round(graded.simulatedTime * 1000.0) / 1000.0,
											   int(graded.wallMs) });
		}
		return table;
	}

	ReportTable GradingReport::checksTable() const
	{
		ReportTable table;
		table.name = gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "Checks"));
		const QStringList names = checkNames();
		table.headers = QStringList{ gradingText(QT_TRANSLATE_NOOP("CircuitSimulator::Grading", "File")) } + names;
		for (const GradedSubmission& graded : submissions)
		{
			QVariantList row{ graded.file };
			for (const QString& name : names)
			{
				const auto found = std::find_if(graded.checks.begin(), graded.checks.end(), [&name](const GradedCheck& check) { return check.name == name; });
				row.append(found == graded.checks.end() ? QString() : found->cell);
			}
			table.rows.push_back(row);
		}
		return table;
	}

	// ---- grading ----

	QStringList findSubmissions(const QString& folderOrPattern)
	{
		const QFileInfo info(folderOrPattern);
		const bool folder = info.isDir();
		const QDir dir = folder ? QDir(info.absoluteFilePath()) : info.absoluteDir();
		const QStringList filters{ folder ? QStringLiteral("*.csim") : info.fileName() };
		QStringList files;
		for (const QFileInfo& entry : dir.entryInfoList(filters, QDir::Files, QDir::NoSort))
			files.append(entry.absoluteFilePath());
		std::sort(files.begin(), files.end(), [](const QString& a, const QString& b) { return naturalLess(QFileInfo(a).fileName(), QFileInfo(b).fileName()); });
		return files;
	}

	GradedSubmission gradeSubmission(const QString& testName, const QString& testCode, const QString& path, int timeoutMs)
	{
		CS_COMMAND_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		QElapsedTimer clock;
		clock.start();
		const QFileInfo info(path);
		GradedSubmission graded;
		graded.file = info.fileName();
		// The report names no folders: the submission's path becomes its file name.
		const auto withoutFolder = [&](QString text) {
			for (const QString& form : { path, info.absoluteFilePath(), QDir::toNativeSeparators(info.absoluteFilePath()) })
				if (!form.isEmpty())
					text.replace(form, graded.file);
			return text;
		};
		const auto finish = [&]() {
			graded.wallMs = clock.elapsed();
			return graded;
		};

		if (info.size() > kMaxSubmissionBytes)
		{
			graded.error = errorText(QStringLiteral("open"), 0, QStringLiteral("error file.tooLarge (%1, %2)").arg(graded.file).arg(kMaxSubmissionBytes));
			return finish();
		}
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		const CommandResult opened = registry.run(QStringLiteral("file.open"), context, { { QStringLiteral("path"), path } });
		if (!opened.ok)
		{
			graded.error = withoutFolder(errorText(QStringLiteral("open"), 0, scriptErrorText(opened)));
			return finish();
		}
		graded.author = context.project.properties.author;
		graded.title = context.project.properties.title;

		ScenarioInput input = testInput(context, testName, testCode);
		input.limits.timeoutMs = timeoutMs;
		const ScenarioResult result = ScenarioRunner::run(input);
		graded.ran = result.ok;
		if (!result.ok)
			graded.error = withoutFolder(errorText(result.phase, result.line, result.message));
		addChecks(graded, result.tests);
		graded.simulatedTime = result.simulatedTime;
		return finish();
	}

	bool gradeSubmissions(const QString& testFile, const QStringList& submissions, const GradingOptions& options, GradingReport& report, Diagnostic& error)
	{
		CS_COMMAND_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		report = GradingReport();
		QString code;
		if (!readTest(testFile, code, error))
			return false;
		const QString testName = QFileInfo(testFile).fileName();
		for (const QString& path : submissions)
			report.submissions.push_back(options.isolate ? gradeInChild(QFileInfo(testFile).absoluteFilePath(), path, options)
														 : gradeSubmission(testName, code, path, options.timeoutMs));
		return true;
	}
}
