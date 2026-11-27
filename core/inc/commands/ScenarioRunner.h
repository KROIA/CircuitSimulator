// @file ScenarioRunner.h
// @brief The headless script runner (T-202, D-065 Q11/Q12): a script runs against a private copy of a project, with
// its own CommandContext and ScriptEngine on a worker thread, inside the sandbox limits; the caller's session is never
// touched.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/CommandRegistry.h"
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
		ScenarioLimits limits;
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
		// "error <phase> line <n>: <message>" (line left out when 0); empty when ok.
		QString errorLine() const;
	};

	// Runs scripts headless and deterministic: every run gets a fresh CommandRegistry (addStandardCommands), a fresh
	// CommandContext with a copy of the project, and a fresh ScriptHost::ScriptEngine with one method per command
	// (installScriptMethods), on a worker thread with its own event loop; run() waits for it. The simulation is always
	// unthreaded (sim.start gets threaded: false). The script may only call the registered methods; the files group
	// is disabled unless allowFiles, so a script that calls file.save is refused before it runs (phase check). A
	// sim.advance beyond limits.simulatedSeconds is refused with script.timeLimit (seconds), and any command that
	// ends past it fails the same way.
	class CIRCUIT_SIMULATOR_API ScenarioRunner
	{
	public:
		static ScenarioResult run(const ScenarioInput& input);
	};
}
