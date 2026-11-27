// @file Grading.h
// @brief Grading student solutions (T-205, F2, D-065 Q13): one scenario test script run against many submitted
// projects, each in a fresh context and ScenarioRunner (or a child CircuitSimCli process), into a summary table and a
// checks table for ReportWriter (XLSX with two sheets, or CSV).
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ScenarioRunner.h"
#include "model/Reports.h"
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <vector>

namespace CircuitSimulator
{
	// One result of the test on a submission, as the checks table shows it.
	struct GradedCheck
	{
		QString name;			// the column: the result's label, else TestResult::description(); a repeat gets " (2)", ...
		bool pass = false;
		QString cell;			// "pass", or "FAIL" + TestResult::failure() ("FAIL got false")
		double points = 0;
		double maxPoints = 0;
	};

	// One graded submission.
	struct CIRCUIT_SIMULATOR_API GradedSubmission
	{
		QString file;			// the file name (the report names no folders)
		QString author;			// project properties author and title; empty when the file did not open
		QString title;
		bool ran = false;		// the file opened and the script ran to its end (ScenarioResult::ok)
		// Why the submission scored 0 when it did not run: "<phase>[ line <n>]: <message>" (phase open for a file that
		// cannot be opened, else ScenarioResult::phase: syntax, runtime (a failed command, e.g. the circuit does not
		// compile), limit (wall time, calls, simulated time), ...; "process" for a child process that ended without a
		// result). The submission's path in it is replaced by its file name. Empty when it ran.
		QString error;
		std::vector<GradedCheck> checks;	// the results in the script's order (also those before an error)
		double simulatedTime = 0;			// s, the simulated time reached
		qint64 wallMs = 0;					// wall time of the open and the run (not deterministic)

		int checksPassed() const;
		double points() const;		// sum of the checks' points; 0 when the script did not run to its end (Q13)
		QString status() const;		// "pass" (ran, every check passed), "fail" (ran), "error" (did not run)
		// The submission as JSON, the result line of a child process (--isolate); fromJson reads it back unchanged.
		QJsonObject toJson() const;
		static GradedSubmission fromJson(const QJsonObject& object);
	};

	struct CIRCUIT_SIMULATOR_API GradingReport
	{
		std::vector<GradedSubmission> submissions;	// in the order graded (findSubmissions: natural order of the names)

		// The test's maximum: the largest sum of maxPoints among submissions that ran (of all when none ran).
		double maxPoints() const;
		// The check columns: every check name in the order first met, over the submissions in order.
		QStringList checkNames() const;
		// Sheet "Summary", one row per submission: File, Author, Title, Checks passed, Checks total (the number of check
		// columns), Points, Max points (maxPoints()), Score % (one decimal), Status, Error, Simulated time (s; to the
		// millisecond), Wall ms. Numbers are numbers (int or double cells).
		ReportTable summaryTable() const;
		// Sheet "Checks", one row per submission: File, then one column per check name with the check's cell; empty
		// when the submission did not reach it.
		ReportTable checksTable() const;
	};

	struct GradingOptions
	{
		int timeoutMs = ScenarioLimits::defaultTimeoutMs;	// wall time of one submission's script (CLI --timeout); 0 = none
		// Each submission in a child process (`<childProgram> --grade <test> --grade-child <file> --timeout <s>`), so a
		// crash scores 0 instead of ending the run. The result is the same as in-process (wall ms aside).
		bool isolate = false;
		QString childProgram;	// CircuitSimCli; empty = this program (QCoreApplication::applicationFilePath)
	};

	// The submissions: every *.csim file of a folder, or the files a wildcard pattern matches (`*`, `?`, `[...]` in the
	// file name part only, e.g. "hand-in/*.csim"), sorted by naturalLess of the file name. Absolute paths. Empty when
	// nothing matches.
	CIRCUIT_SIMULATOR_API QStringList findSubmissions(const QString& folderOrPattern);

	// Grades one submission in this process: a fresh registry and context open the file (file.open), the test runs
	// on a private copy (testInput: test mode, files group off) with the wall time limit. `testName` names the run
	// (the script's test.name replaces it).
	CIRCUIT_SIMULATOR_API GradedSubmission gradeSubmission(const QString& testName, const QString& testCode, const QString& path, int timeoutMs);

	// Grades every submission, in order, in-process or each in a child process (options.isolate; the child reads
	// `testFile` itself). The test file is read once up to ScenarioLimits::defaultMaxScriptBytes + 1 bytes (a larger
	// one fails every submission with limit). Fails with file.readFailed (testFile, reason) when the test file cannot
	// be read; then the report is empty.
	CIRCUIT_SIMULATOR_API bool gradeSubmissions(const QString& testFile, const QStringList& submissions, const GradingOptions& options,
												GradingReport& report, Diagnostic& error);
}
