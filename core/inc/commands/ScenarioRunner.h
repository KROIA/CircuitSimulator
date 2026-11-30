// @file ScenarioRunner.h
// @brief The headless script runner (T-202, D-065 Q11/Q12): a script runs against a private copy of a project, with
// its own CommandContext and ScriptEngine on a worker thread, inside the sandbox limits; the caller's session is never
// touched. Scenario tests (T-203, Q9/Q10): the test.* methods and helpers of a run and the results they collect.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/CommandRegistry.h"
#include "model/Diagnostic.h"
#include "model/Project.h"
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	// The sandbox limits of one run (Q12). Tests use small values.
	struct ScenarioLimits
	{
		static constexpr int defaultMaxScriptBytes = 1024 * 1024;
		static constexpr int defaultTimeoutMs = 60000;
		static constexpr int defaultMaxCalls = 200000;
		static constexpr double defaultSimulatedSeconds = 3600.0;

		int maxScriptBytes = defaultMaxScriptBytes;		// the script text, UTF-8
		int timeoutMs = defaultTimeoutMs;				// wall time of the run (CLI --timeout); 0 = none
		int maxCalls = defaultMaxCalls;					// method calls of the run
		double simulatedSeconds = defaultSimulatedSeconds;	// simulated time the run may reach
	};

	struct ScenarioInput
	{
		QString code;		// the script (JavaScript; `return` ends it, its value is the result)
		QString name;		// for the log and the result, e.g. the file name; may be empty
		// The project the script works on: a copy of `project` when set (with `path` as its file name), else the file
		// `path` opened with file.open (a resource path too). Neither: the script starts without a project.
		std::optional<Project> project;
		QString path;
		std::vector<Project> libraries;		// CommandContext::libraries of the private context (edit.place)
		bool allowFiles = false;			// the files group (Q12): off for tests, on for macros and CLI --allow-files
		// A scenario test (T-203, Q9): a command that needs the simulation (sim.input, sim.advance, query.signal, ...)
		// starts it first (sim.start {threaded: false}) when the script did not. A macro run leaves that to the script.
		bool test = false;
		ScenarioLimits limits;
		// When set, the runner writes the run's stimulus log there after the script (sim.saveRecording, a stimulus file),
		// whatever the files group: the script cannot reach the path. Nothing is written when the run never simulated or
		// a stimulus has no name. The Tests panel's Run Visibly replays it in the user's simulation (T-206, Q11).
		QString recordingPath;
	};

	// One result of a scenario test (T-203, Q9), collected in the order the script made them.
	struct TestResult
	{
		enum class Kind
		{
			Expect,			// test.expect: the signal's value now
			Check,			// test.check: a condition the script computed
			ExpectNever,	// test.expectNever: the recorded trace never matches in [from, to]
			ExpectAlways,	// test.expectAlways: the recorded trace always matches in [from, to]
			WaitUntil		// waitUntil: the signal matched before the timeout
		};

		Kind kind = Kind::Expect;
		QString label;			// the script's label; empty when none (Check always has one)
		double time = 0;		// Expect: when checked; interval: the first violation, else `to`; WaitUntil: the time reached
		double from = 0;		// interval kinds: the window checked; WaitUntil: when the wait began
		double to = 0;
		QString signal;			// notation as the script wrote it; empty for Check
		QString expected;		// valueText of the expected value; empty for Check
		QString actual;			// valueText of the value found, or the notation / lookup error line; empty when passed
		double points = 0;		// awarded: maxPoints when passed, else 0
		double maxPoints = 0;	// the weight (option `points`; default 1, waitUntil 0)
		bool pass = false;
		// Where the signal is: the part (or the device of a command) as a compile location (the element's own instance
		// path, its last id the element); empty for Check and a notation that names nothing.
		std::vector<Diagnostic::Location> locations;

		// What was checked, e.g. "expect 0.200 K1.output true", "check self-hold", "never 0.000..3.600 Q1.on true",
		// "always 1.000..2.000 K1.output true", "waitUntil 0.150 K1.output true"; a label follows in parentheses.
		QString description() const;
		// The output line (the stim run's format, 06 section 5): description() + ": pass", or ": FAIL" + failure().
		QString line() const;
		// Why it failed: " got <actual>" (Expect, WaitUntil), " at <time> got <actual>" (ExpectNever, ExpectAlways; a
		// lookup error at `to`), "" (Check); empty when passed.
		QString failure() const;
		// A failed result as a diagnostic (source Test, code test.failed, arguments description and failure without
		// the leading space ("false" for Check), the locations, time = `time`), for Messages and the CLI.
		Diagnostic diagnostic() const;
	};

	struct ScenarioResult
	{
		bool ok = false;		// the script ran to its end without an error
		// Why not: syntax, check (an unknown or disabled method, before anything ran), runtime (an exception, e.g. a
		// failed command), limit (time, calls, simulated time, script size), cancelled, unavailable, open (the
		// project could not be opened). Empty when ok.
		QString phase;
		QString message;		// the error text; for a failed command its diagnostic lines
		int line = 0;			// the script line of the error; 0 when none
		QJsonValue value;		// what the script returned
		QStringList log;		// the lines the script wrote (log, print, console.log), in order
		int calls = 0;			// method calls made
		double simulatedTime = 0;	// the simulated time reached; 0 without a simulation
		// Scenario tests (T-203): the results of the test.* methods and waitUntil, in order, and the test's name
		// (ScenarioInput::name, replaced by the script's test.name).
		std::vector<TestResult> tests;
		QString testName;
		// "error <phase> line <n>: <message>" (line left out when 0); empty when ok.
		QString errorLine() const;
		// The script ran without an error and every test result passed (a test without results passes when it ran).
		bool passed() const;
		double points() const;		// sum of TestResult::points
		double maxPoints() const;	// sum of TestResult::maxPoints
		// The lines CircuitSimCli --test prints for this run (06 section 5): the script log, one TestResult::line() per
		// result, "points <got>/<max>", the errorLine() when the script failed, then the failed results' diagnostic
		// lines (diagnosticLine of diagnostics()). No result line: the caller adds it.
		QStringList testLines() const;
		// The failed results as diagnostics (TestResult::diagnostic), then a script error as test.scriptError (source
		// Test; arguments the test name, errorLine()).
		std::vector<Diagnostic> diagnostics() const;
	};

	// Runs scripts headless and deterministic: every run gets a fresh CommandRegistry (addStandardCommands), a fresh
	// CommandContext with a copy of the project, and a fresh ScriptHost::ScriptEngine with one method per command
	// (installScriptMethods), on a worker thread with its own event loop; run() waits for it. The simulation is always
	// unthreaded (sim.start gets threaded: false). The script may only call the registered methods; the files group
	// is disabled unless allowFiles, so a script that calls file.save is refused before it runs (phase check). A
	// sim.advance beyond limits.simulatedSeconds is refused with script.timeLimit (seconds), and any command that
	// ends past it fails the same way.
	// Every run also has the scenario test methods (T-203, Q9; commands/TestCommands.h): test.name, test.expect,
	// test.check, test.expectNever, test.expectAlways, test.timeLimit and the global helpers press, set, wait,
	// waitUntil, value, now. They are script methods of the run, not registry commands, so they keep the script's line
	// numbers (no prelude) and take positional arguments. test.run and test.runAll are disabled inside a run.
	// run() blocks the caller until the script ends; it may be called from any thread (a GUI calls it from a worker).
	class CIRCUIT_SIMULATOR_API ScenarioRunner
	{
	public:
		static ScenarioResult run(const ScenarioInput& input);
	};
}
