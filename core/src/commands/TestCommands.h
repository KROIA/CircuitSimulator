// @file TestCommands.h
// @brief Scenario tests (T-203, D-065 Q9/Q10/Q11/Q15): the embedded tests of the project as registry commands, and the
// test methods and helpers every ScenarioRunner run has.
#pragma once

#include "commands/CommandRegistry.h"
#include "commands/ScenarioRunner.h"
#include "commands/ScriptFrontEnd.h"
#include <functional>

namespace ScriptHost
{
	class ScriptEngine;
}

namespace CircuitSimulator
{
	// Adds (registered by addStandardCommands; edit and simulation mode):
	//   test.add {name, code} -> name   adds the embedded test, or replaces the code of the one with that name
	//     (case-insensitive; the new spelling is kept). No undo step (like the saved Scope, T-174): the caller marks the
	//     document modified. Refused: command.badArgument (test.add, name) for an empty name, (test.add, code) for a
	//     script larger than ScenarioLimits::defaultMaxScriptBytes.
	//   test.remove {name}   removes it; test.unknownTest (name) when there is none. No undo step.
	//   test.list -> [{name, code}]   the embedded tests, sorted by name (Query)
	//   test.run {name | code | file} -> result   runs one test privately (Q11): a copy of the project in a fresh
	//     ScenarioRunner (test mode, files group off); the opened project, simulation and undo stack stay as they were.
	//     `name` an embedded test, `code` script text, `file` a .test.js file (or resource); exactly one of them.
	//     The result: {name, passed, ok, points, maxPoints, time, results: [{kind, label, time, from, to, signal,
	//     expected, actual, points, maxPoints, pass, line}], log, error, line} (error/line of a script error, kind
	//     expect|check|never|always|waitUntil, line = TestResult::line()). The diagnostics carry the failures
	//     (ScenarioResult::diagnostics) while the command itself succeeds. Refused: test.unknownTest (name),
	//     file.readFailed (path, reason), command.missingArgument (test.run, name) when none of the three is given,
	//     command.badArgument (test.run, code) when more than one is.
	//   test.runAll -> {passed, tests: [result, ...]}   every embedded test by name, each private; the diagnostics of all.
	void addTestCommands(CommandRegistry& registry);

	// The ScenarioRunner input of a test on the context's project (a private copy; none without a root): test mode,
	// files off, the context's libraries.
	ScenarioInput testInput(const CommandContext& context, const QString& name, const QString& code);
	// test.run's result data for one run.
	QVariantMap testResultData(const ScenarioResult& result);
	// TestResult::locations of a signal check: the part (or device) `notation` names in the context's simulated block
	// (its root when not simulating), as a compile location; empty when it names nothing (T-204: sim.replay's results).
	std::vector<Diagnostic::Location> testLocations(const CommandContext& context, const QString& notation);

	// What the test methods of one run work with; ScenarioRunner fills it.
	struct TestRunState
	{
		CommandContext* context = nullptr;
		// Runs a registry command for a method (the time limit applies; not counted as a script call).
		ScriptCommandRunner execute;
		std::function<void()> countCall;		// one script call (ScenarioResult::calls)
		ScenarioResult* result = nullptr;		// tests and testName are filled
		double* timeLimit = nullptr;			// the run's simulated time limit; test.timeLimit lowers it
		double maxTimeLimit = 0;				// ScenarioLimits::simulatedSeconds: test.timeLimit cannot go above
	};

	// Registers the run's test methods on `engine` (positional arguments; a single object gives named ones):
	//   test.name(text)                                   the test's name (ScenarioResult::testName)
	//   test.expect(signal, value, {tolerance, points, label}) -> pass    the signal's value now
	//   test.check(label, condition, {points}) -> pass
	//   test.expectNever(signal, value, {from, to, tolerance, points, label}) -> pass
	//   test.expectAlways(signal, value, {from, to, tolerance, points, label}) -> pass
	//     over the recorded trace (query.trace) from `from` (default 0) to `to` (default now; a later `to` advances the
	//     simulation to it first). A potential or pin current must have been added as a trace (trace.add) before.
	//   test.timeLimit(seconds) -> seconds   lowers the simulated time the run may reach (at most the runner's limit)
	//   press(target, seconds = 0.2) -> time  sets the action, advances `seconds`, releases it
	//   set(target, value)                    sim.input: a bool sets a boolean action, a number an analog one
	//   wait(seconds) -> time                 sim.advance
	//   waitUntil(signal, value, timeout = 10, {tolerance, points, label}) -> reached
	//     advances until the signal matches, at most `timeout` s; a timeout fails the test (a WaitUntil result, points
	//     default 0) and returns false; the script goes on.
	//   value(signal) -> value                query.signal
	//   now() -> time                         the simulated time; 0 before the simulation starts
	// Every method but test.name, test.check and test.timeLimit starts the simulation (sim.start, unthreaded) when it
	// is not running. A signal that names nothing fails the expectation with the notation error as `actual`; a helper
	// whose command fails throws the command's error (the script stops at that line unless it catches it).
	void installTestMethods(ScriptHost::ScriptEngine& engine, TestRunState& state);
}
