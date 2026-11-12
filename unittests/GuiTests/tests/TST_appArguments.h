// @file TST_appArguments.h
// @brief Tests of the CircuitSim command line (T-062): `--profile <file.prof>`, the `--run` flag and the project as the
// first free argument, in any order; neither the profile file nor the project is taken for an option's value.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QStringList>

class TST_appArguments : public UnitTest::Test
{
	TEST_CLASS(TST_appArguments)
public:
	TST_appArguments()
		: Test("TST_appArguments")
	{
		ADD_TEST(TST_appArguments::projectOnly);
		ADD_TEST(TST_appArguments::profileBeforeProject);
		ADD_TEST(TST_appArguments::profileAfterProject);
		ADD_TEST(TST_appArguments::profileWithAssignment);
		ADD_TEST(TST_appArguments::profileWithoutValue);
		ADD_TEST(TST_appArguments::runFlag);
	}

private:
	static QString program() { return QStringLiteral("CircuitSim.exe"); }

	// The old command line: the path alone (double click on a project file), with spaces and non-ASCII letters.
	TEST_FUNCTION(projectOnly)
	{
		TEST_START;
		using CircuitSimulator::AppArguments;
		const QString path = QStringLiteral("C:/Schaltungen/Stern Dreieck \u00e4.csim");
		const AppArguments arguments = AppArguments::parse({ program(), path });
		TEST_COMPARE(arguments.project, path);
		TEST_ASSERT(arguments.profile.isEmpty());
		TEST_ASSERT(AppArguments::parse({ program() }).project.isEmpty());
	}

	// `--profile <file>` first: its value is not the project.
	TEST_FUNCTION(profileBeforeProject)
	{
		TEST_START;
		using CircuitSimulator::AppArguments;
		const AppArguments arguments = AppArguments::parse(
			{ program(), QStringLiteral("--profile"), QStringLiteral("build/bench/t062/run.prof"), QStringLiteral("stardelta.csim") });
		TEST_COMPARE(arguments.profile, QStringLiteral("build/bench/t062/run.prof"));
		TEST_COMPARE(arguments.project, QStringLiteral("stardelta.csim"));

		const AppArguments profileOnly = AppArguments::parse({ program(), QStringLiteral("--profile"), QStringLiteral("run.prof") });
		TEST_COMPARE(profileOnly.profile, QStringLiteral("run.prof"));
		TEST_ASSERT(profileOnly.project.isEmpty());
	}

	TEST_FUNCTION(profileAfterProject)
	{
		TEST_START;
		using CircuitSimulator::AppArguments;
		const AppArguments arguments = AppArguments::parse(
			{ program(), QStringLiteral(":/examples/stardelta.csim"), QStringLiteral("-profile"), QStringLiteral("D:/captures/run 1.prof") });
		TEST_COMPARE(arguments.project, QStringLiteral(":/examples/stardelta.csim"));
		TEST_COMPARE(arguments.profile, QStringLiteral("D:/captures/run 1.prof"));
	}

	TEST_FUNCTION(profileWithAssignment)
	{
		TEST_START;
		using CircuitSimulator::AppArguments;
		const AppArguments arguments = AppArguments::parse({ program(), QStringLiteral("--profile=run.prof"), QStringLiteral("latch.csim") });
		TEST_COMPARE(arguments.profile, QStringLiteral("run.prof"));
		TEST_COMPARE(arguments.project, QStringLiteral("latch.csim"));
	}

	// `--profile` with no value (end of the line or another option next) records nothing.
	TEST_FUNCTION(profileWithoutValue)
	{
		TEST_START;
		using CircuitSimulator::AppArguments;
		TEST_ASSERT(AppArguments::parse({ program(), QStringLiteral("--profile") }).profile.isEmpty());
		const AppArguments arguments = AppArguments::parse({ program(), QStringLiteral("--profile"), QStringLiteral("--other"), QStringLiteral("x"), QStringLiteral("latch.csim") });
		TEST_ASSERT(arguments.profile.isEmpty());
		TEST_COMPARE(arguments.project, QStringLiteral("latch.csim"));
	}

	// `--run` takes no value: the project right after it stays the project; anywhere on the line, and off without it.
	TEST_FUNCTION(runFlag)
	{
		TEST_START;
		using CircuitSimulator::AppArguments;
		TEST_ASSERT(!AppArguments::parse({ program(), QStringLiteral("latch.csim") }).run);

		const AppArguments before = AppArguments::parse({ program(), QStringLiteral("--run"), QStringLiteral(":/examples/stardelta.csim") });
		TEST_ASSERT(before.run);
		TEST_COMPARE(before.project, QStringLiteral(":/examples/stardelta.csim"));

		const AppArguments all = AppArguments::parse({ program(), QStringLiteral("--profile"), QStringLiteral("run.prof"), QStringLiteral("-run"),
													   QStringLiteral("stardelta.csim") });
		TEST_ASSERT(all.run);
		TEST_COMPARE(all.profile, QStringLiteral("run.prof"));
		TEST_COMPARE(all.project, QStringLiteral("stardelta.csim"));

		const AppArguments after = AppArguments::parse({ program(), QStringLiteral("stardelta.csim"), QStringLiteral("--run") });
		TEST_ASSERT(after.run);
		TEST_COMPARE(after.project, QStringLiteral("stardelta.csim"));

		const AppArguments alone = AppArguments::parse({ program(), QStringLiteral("--run") });
		TEST_ASSERT(alone.run);
		TEST_ASSERT(alone.project.isEmpty());
		TEST_ASSERT(!AppArguments::parse({ program(), QStringLiteral("--running"), QStringLiteral("x") }).run);
	}
};

TEST_INSTANTIATE(TST_appArguments);
