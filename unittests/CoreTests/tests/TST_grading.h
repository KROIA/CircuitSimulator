// @file TST_grading.h
// @brief Grading student solutions (T-205, F2, D-065 Q13) on the fixture unittests/fixtures/grading: the M6 done-when
// test logic-contactor.test.js (T-208, the example's embedded test) and the submissions correct (the example),
// missing self-hold (an AND instead of the RS flip-flop), stop not dominant (the set-dominant SR) and a broken file (not
// JSON). Scores and statuses, the summary and checks CSV against their goldens, the XLSX with both sheets (read back
// with OpenXLSX), a looping script cut by the timeout, --isolate giving the same CSV, the CLI lines and its refusals.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include <OpenXLSX.hpp>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace GradingTestHelpers
{
	using namespace CircuitSimulator;

	inline QString fixture(const QString& name) { return QStringLiteral(CS_FIXTURES_DIR "/grading/") + name; }
	inline QString submissionsFolder() { return fixture(QStringLiteral("submissions")); }
	inline QString testScript() { return fixture(QStringLiteral("logic-contactor.test.js")); }

	inline QByteArray contentOf(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	// The fixture graded in-process (or isolated), with every wall time set to 0 so the tables are deterministic.
	inline GradingReport graded(const GradingOptions& options = {}, const QString& test = testScript())
	{
		GradingReport report;
		Diagnostic error;
		gradeSubmissions(test, findSubmissions(submissionsFolder()), options, report, error);
		for (GradedSubmission& submission : report.submissions)
			submission.wallMs = 0;
		return report;
	}

	// The expected grade of each fixture submission: file, points, status (max 16).
	struct Expected
	{
		const char* file;
		double points;
		const char* status;
	};

	inline std::vector<Expected> expectedGrades()
	{
		return { { "broken.csim", 0, "error" },
				 { "correct.csim", 16, "pass" },
				 { "missing-self-hold.csim", 13, "fail" },
				 { "stop-not-dominant.csim", 12, "fail" } };
	}

	inline QString cliProgram()
	{
		return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("CircuitSimCli.exe"));
	}
}

class TST_grading : public UnitTest::Test
{
	TEST_CLASS(TST_grading)
public:
	TST_grading()
		: Test("TST_grading")
	{
		ADD_TEST(TST_grading::fixtureScores);
		ADD_TEST(TST_grading::findsSubmissions);
		ADD_TEST(TST_grading::csvGolden);
		ADD_TEST(TST_grading::xlsxSheets);
		ADD_TEST(TST_grading::timeoutScoresZero);
		ADD_TEST(TST_grading::isolateSameCsv);
		ADD_TEST(TST_grading::cliRefusals);
	}

private:
	// The fixture's scores and statuses: correct 16/16 pass, missing self-hold 13/16 fail (no self-hold, so P1 never
	// lights), stop not dominant 12/16 fail (start and stop together switch Q1 on), the broken file 0/16 error with the
	// reason (no folder in it); author and title from the project properties.
	TEST_FUNCTION(fixtureScores)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GradingTestHelpers;

		const GradingReport report = graded();
		const std::vector<Expected> expected = expectedGrades();
		TEST_ASSERT(report.submissions.size() == expected.size());
		if (report.submissions.size() != expected.size())
			return;
		TEST_COMPARE(report.maxPoints(), 16.0);
		for (std::size_t k = 0; k < expected.size(); ++k)
		{
			const GradedSubmission& submission = report.submissions[k];
			TEST_COMPARE(submission.file, QString(expected[k].file));
			TEST_ASSERT_M(submission.points() == expected[k].points && submission.status() == expected[k].status,
						  (submission.file + ": " + QString::number(submission.points()) + " " + submission.status() + " " + submission.error).toStdString());
		}
		const GradedSubmission& broken = report.submissions[0];
		TEST_ASSERT_M(!broken.ran && broken.error.startsWith("open: error file.notJson") && !broken.error.contains(submissionsFolder()) && !broken.error.contains(QDir::toNativeSeparators(submissionsFolder())),
					  broken.error.toStdString());
		TEST_ASSERT(broken.checks.empty() && broken.author.isEmpty());
		const GradedSubmission& correct = report.submissions[1];
		TEST_ASSERT(correct.ran && correct.error.isEmpty());
		TEST_COMPARE(correct.author, QString("Student A"));
		TEST_COMPARE(correct.title, QString("Logic contactor, correct"));
		TEST_COMPARE(correct.checks.size(), std::size_t(12));
		TEST_COMPARE(correct.checksPassed(), 12);
		TEST_ASSERT_M(std::abs(correct.simulatedTime - 2.563) < 1e-9, std::to_string(correct.simulatedTime));
		// The failing checks of the two wrong solutions.
		TEST_ASSERT(report.submissions[2].checks[4].name == "self-hold" && report.submissions[2].checks[4].cell == "FAIL got false");
		TEST_ASSERT(report.submissions[2].checks[6].name == "P1 at 2 s" && report.submissions[2].checks[6].cell == "FAIL got false");
		TEST_ASSERT(report.submissions[3].checks[10].name == "stop dominant" && report.submissions[3].checks[10].cell == "FAIL got true");
		TEST_ASSERT(report.submissions[3].checks[11].name == "Q1 never on while S2 is pressed" && report.submissions[3].checks[11].cell.startsWith("FAIL at "));
		TEST_ASSERT(report.checkNames()
					== QStringList({ "Q0 on", "Q1 off at start", "S1 starts Q1", "M1 runs", "self-hold", "P1 not before 2 s", "P1 at 2 s", "S2 stops Q1",
									 "S2 stops P1", "M1 stops", "stop dominant", "Q1 never on while S2 is pressed" }));
		// The JSON of a child process reads back unchanged.
		for (const GradedSubmission& submission : report.submissions)
		{
			const GradedSubmission back = GradedSubmission::fromJson(submission.toJson());
			TEST_ASSERT(back.toJson() == submission.toJson());
		}
	}

	// A folder gives its .csim files in natural order; a pattern the files it matches; nothing matches: empty.
	TEST_FUNCTION(findsSubmissions)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GradingTestHelpers;

		const auto names = [](const QStringList& paths) {
			QStringList found;
			for (const QString& path : paths)
				found.append(QFileInfo(path).fileName());
			return found;
		};
		TEST_ASSERT(names(findSubmissions(submissionsFolder())) == QStringList({ "broken.csim", "correct.csim", "missing-self-hold.csim", "stop-not-dominant.csim" }));
		TEST_ASSERT(names(findSubmissions(submissionsFolder() + "/*-*.csim")) == QStringList({ "missing-self-hold.csim", "stop-not-dominant.csim" }));
		TEST_ASSERT(QFileInfo(findSubmissions(submissionsFolder() + "/c*.csim").value(0)).isAbsolute());
		TEST_ASSERT(findSubmissions(submissionsFolder() + "/*.nothing").isEmpty());
		// Natural order: student2 before student10.
		QTemporaryDir dir;
		for (const char* name : { "student10.csim", "student2.csim", "notes.txt" })
		{
			QFile file(dir.filePath(name));
			TEST_ASSERT(file.open(QIODevice::WriteOnly));
		}
		TEST_ASSERT(names(findSubmissions(dir.path())) == QStringList({ "student2.csim", "student10.csim" }));
	}

	// The summary and checks tables as CSV, byte for byte (wall time 0): fixtures/grading/summary.csv and checks.csv.
	TEST_FUNCTION(csvGolden)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GradingTestHelpers;

		const GradingReport report = graded();
		const QByteArray summary = reportCsv(report.summaryTable());
		const QByteArray checks = reportCsv(report.checksTable());
		TEST_ASSERT_M(summary == contentOf(fixture("summary.csv")), summary.toStdString());
		TEST_ASSERT_M(checks == contentOf(fixture("checks.csv")), checks.toStdString());
	}

	// The CLI with an .xlsx report: one line per submission, then the graded line; the workbook has the sheets Summary
	// and Checks with a header row and one row per submission, numbers as numbers; --report-checks writes the checks CSV.
	TEST_FUNCTION(xlsxSheets)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GradingTestHelpers;

		QTemporaryDir dir;
		CliOptions options;
		options.grade = testScript();
		options.submissions = submissionsFolder();
		options.report = dir.filePath("grades.xlsx");
		options.reportChecks = dir.filePath("checks.csv");
		int exitCode = -1;
		const QString output = CommandTestHelpers::cliOutput(options, exitCode);
		TEST_COMPARE(exitCode, 0);
		TEST_COMPARE(output, QString("grade broken.csim 0/16 error\n"
									 "grade correct.csim 16/16 pass\n"
									 "grade missing-self-hold.csim 13/16 fail\n"
									 "grade stop-not-dominant.csim 12/16 fail\n"
									 "graded 4 submissions ")
								 + options.report + "\n");
		TEST_ASSERT(contentOf(options.reportChecks) == contentOf(fixture("checks.csv")));

		std::vector<std::string> names;
		uint32_t summaryRows = 0;
		uint32_t checksRows = 0;
		uint16_t checksColumns = 0;
		std::string statusHeader;
		std::string correctStatus;
		bool pointsIsNumber = false;
		double correctPoints = 0;
		double noSelfHoldScore = 0;
		std::string failedCell;
		try
		{
			OpenXLSX::XLDocument document;
			document.open(options.report.toStdString());
			OpenXLSX::XLWorkbook workbook = document.workbook();
			names = workbook.worksheetNames();
			OpenXLSX::XLWorksheet summary = workbook.worksheet("Summary");
			summaryRows = summary.lastCell().row();
			statusHeader = summary.cell("I1").value().getString();
			correctStatus = summary.cell("I3").value().getString();
			// A whole double reads back as an integer; 81.3 % as a float.
			const OpenXLSX::XLValueType pointsType = summary.cell("F3").value().type();
			pointsIsNumber = (pointsType == OpenXLSX::XLValueType::Integer || pointsType == OpenXLSX::XLValueType::Float)
							 && summary.cell("H4").value().type() == OpenXLSX::XLValueType::Float;
			correctPoints = !pointsIsNumber ? 0.0
							: pointsType == OpenXLSX::XLValueType::Float ? summary.cell("F3").value().get<double>()
																		 : double(summary.cell("F3").value().get<int64_t>());
			noSelfHoldScore = pointsIsNumber ? summary.cell("H4").value().get<double>() : 0.0;
			OpenXLSX::XLWorksheet checks = workbook.worksheet("Checks");
			checksRows = checks.lastCell().row();
			checksColumns = checks.lastCell().column();
			failedCell = checks.cell("F4").value().getString();
			document.close();
		}
		catch (const std::exception& exception)
		{
			TEST_FAIL(std::string("OpenXLSX: ") + exception.what());
		}
		TEST_ASSERT(names == std::vector<std::string>({ "Summary", "Checks" }));
		TEST_COMPARE(summaryRows, uint32_t(5));
		TEST_COMPARE(checksRows, uint32_t(5));
		TEST_COMPARE(checksColumns, uint16_t(13));
		TEST_COMPARE(statusHeader, std::string("Status"));
		TEST_COMPARE(correctStatus, std::string("pass"));
		TEST_ASSERT(pointsIsNumber);
		TEST_COMPARE(correctPoints, 16.0);
		TEST_ASSERT_M(std::abs(noSelfHoldScore - 81.3) < 1e-9, std::to_string(noSelfHoldScore));	// 13 / 16 = 81.25 %, one decimal
		TEST_COMPARE(failedCell, std::string("FAIL got false"));

		// A CSV report holds the summary; its last column (wall ms) aside it is the golden.
		options.report = dir.filePath("grades.csv");
		options.reportChecks.clear();
		TEST_COMPARE(CommandTestHelpers::cliOutput(options, exitCode).section('\n', -2, -2), "graded 4 submissions " + options.report);
		TEST_COMPARE(exitCode, 0);
		const auto withoutWallMs = [](const QByteArray& csv) {
			QList<QByteArray> lines = csv.split('\n');
			for (QByteArray& line : lines)
				line = line.left(line.lastIndexOf(';'));
			return lines;
		};
		TEST_ASSERT(withoutWallMs(contentOf(options.report)) == withoutWallMs(contentOf(fixture("summary.csv"))));
	}

	// A script that loops for ever is cut by the wall time limit: every submission scores 0 with status error and the
	// limit as the reason; the files that open keep their author.
	TEST_FUNCTION(timeoutScoresZero)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GradingTestHelpers;

		GradingOptions options;
		options.timeoutMs = 300;
		const GradingReport report = graded(options, fixture("looping.test.js"));
		TEST_COMPARE(report.submissions.size(), std::size_t(4));
		for (const GradedSubmission& submission : report.submissions)
		{
			TEST_ASSERT(submission.points() == 0 && submission.status() == "error");
			if (submission.file != "broken.csim")
				TEST_ASSERT_M(submission.error.startsWith("limit") && !submission.author.isEmpty(), submission.error.toStdString());
		}
		const QVariantList correct = report.summaryTable().rows.at(1);
		TEST_COMPARE(correct.at(5).toDouble(), 0.0);
		TEST_COMPARE(correct.at(8).toString(), QString("error"));
		TEST_ASSERT(correct.at(9).toString().startsWith("limit"));
	}

	// --isolate: each submission graded by a child CircuitSimCli gives the same tables (wall time aside).
	TEST_FUNCTION(isolateSameCsv)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GradingTestHelpers;

		TEST_ASSERT_M(QFileInfo::exists(cliProgram()), cliProgram().toStdString());
		GradingOptions options;
		options.isolate = true;
		options.childProgram = cliProgram();
		const GradingReport isolated = graded(options);
		TEST_ASSERT_M(reportCsv(isolated.summaryTable()) == contentOf(fixture("summary.csv")), reportCsv(isolated.summaryTable()).toStdString());
		TEST_ASSERT(reportCsv(isolated.checksTable()) == contentOf(fixture("checks.csv")));
		// A child that cannot start scores 0 with the reason.
		options.childProgram = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("no-such-program.exe"));
		const GradingReport failed = graded(options);
		TEST_ASSERT(!failed.submissions.empty() && failed.submissions.front().error.startsWith("process: "));
	}

	// Refused: a report that is neither .xlsx nor .csv, no submission found, an unreadable test file; each exits 1
	// with its error line and writes nothing.
	TEST_FUNCTION(cliRefusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GradingTestHelpers;

		QTemporaryDir dir;
		CliOptions options;
		options.grade = testScript();
		options.submissions = submissionsFolder();
		options.report = dir.filePath("grades.txt");
		int exitCode = -1;
		TEST_COMPARE(CommandTestHelpers::cliOutput(options, exitCode), "error grade.badReport (" + options.report + ")\n");
		TEST_COMPARE(exitCode, 1);
		options.report = dir.filePath("grades.csv");
		options.reportChecks = dir.filePath("checks.xlsx");
		TEST_COMPARE(CommandTestHelpers::cliOutput(options, exitCode), "error grade.badReport (" + options.reportChecks + ")\n");
		options.reportChecks.clear();
		options.submissions = dir.filePath("*.csim");
		TEST_COMPARE(CommandTestHelpers::cliOutput(options, exitCode), "error grade.noSubmissions (" + options.submissions + ")\n");
		TEST_COMPARE(exitCode, 1);
		options.submissions = submissionsFolder();
		options.grade = dir.filePath("missing.test.js");
		const QString missing = CommandTestHelpers::cliOutput(options, exitCode);
		TEST_ASSERT_M(missing.startsWith("error file.readFailed (" + options.grade + ", ") && exitCode == 1, missing.toStdString());
		TEST_ASSERT(!QFileInfo::exists(options.report));
	}
};

TEST_INSTANTIATE(TST_grading);
