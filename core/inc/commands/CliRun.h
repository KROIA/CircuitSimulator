// @file CliRun.h
// @brief The command-line run of CircuitSimCli (06-ui-layout section 5): open a project, replay a stimulus file,
// check its expectations, print signals and diagnostics. Uses registry commands only.
#pragma once

#include "CircuitSimulator_base.h"
#include <QStringList>
#include <QTextStream>

namespace CircuitSimulator
{
	struct CliOptions
	{
		QString project;		// file or resource path (":/examples/latch.csim")
		QString stimuli;		// stimulus file (file or resource); empty = none
		double time = 0.0;		// run at least to this time; the run also reaches the last stimulus and expectation
		QStringList watch;		// signals printed at the end, in notation
		// Trace export (T-172): the recorded traces of the `watch` signals over the whole run are written to this CSV
		// (trace.exportCsv, a row at every change); potentials and pin currents among them are added as traces
		// (trace.add) before the run starts. Empty = none.
		QString trace;
		// Timing diagram (T-173): the `watch` signals over the whole run as an SVG or PNG (trace.exportTiming, by the
		// suffix), written after the run like `trace`. Empty = none.
		QString exportTiming;
		// Report export (T-105): with a kind (bom, wireList, all) the run opens the project, runs report.export to
		// `reportFile` and stops; there is no simulation.
		QString reportKind;
		QString reportFile;
		// Page export (T-110): each set file gets every page of the document (file.exportPdf/Svg/Png {scope: all}; SVG
		// and PNG one file per page when there are several). Like the report export, the run then stops without a
		// simulation; report and page exports may be combined. Rendering needs a QGuiApplication.
		QString exportPdf;
		QString exportSvg;
		QString exportPng;
		bool reports = true;	// the page exports end with the BOM and wire list pages (T-112; `reports` of the commands)
		// Script run (T-202): the JavaScript file (or resource) runs as a macro against a private copy of `project`
		// (ScenarioRunner; `project` may be empty: the script starts with a new untitled project, as file.new makes it).
		// The standard libraries (loadStandardLibraries) are the run's libraries, as in the window: edit.place takes a
		// part the project lacks from them by id or English name (I-060); test runs get them too. Nothing else of the run
		// happens then.
		// The files group (file.save, *.export*, sim.saveRecording, ...) only with `allowFiles`; the wall time limit is
		// `timeoutMs` (0 = none).
		QString script;
		bool allowFiles = false;
		int timeoutMs = 60000;
		// Scenario tests (T-203): a .test.js file (or resource), the name of a test embedded in `project`, or "all" for
		// every embedded test (sorted by name). Each runs privately (test mode, files group off, wall time `timeoutMs`);
		// nothing else of the run happens then. An existing file wins over an embedded test of the same name.
		QString test;
		// Grading (T-205, Q13): the test script `grade` runs against every submission (`submissions`: a folder of .csim
		// files or a wildcard pattern; findSubmissions), each in a fresh context (or a child process with `isolate`),
		// wall time `timeoutMs` each. The summary goes to `report` (.xlsx: sheets Summary and Checks; .csv: the summary),
		// the checks table to `reportChecks` (.csv) when set. Nothing else of the run happens then.
		QString grade;
		QString submissions;
		QString report;
		QString reportChecks;
		bool isolate = false;
		// The child of an isolated grading run: grades this one submission with `grade` and prints
		// GradedSubmission::toJson() on one line (no report, no other output).
		QString gradeChild;
	};

	// Stimulus file (JSON; also the format a recording is saved in):
	//   { "stimuli":      [ { "time": 0.1, "target": "S2.switchManual", "kind": "set", "value": true }, ... ],
	//     "expectations": [ { "time": 0.2, "signal": "K1.output", "value": true, "tolerance": 0 }, ... ] }
	// `target` names a part's action in notation; `kind` is "set" (default) or "toggle"; `value` is for "set".
	// Analog actions and tunable parameters (T-180):
	//     { "time": 0.5, "target": "R1.position", "kind": "analog", "value": 0.4 }      set an analog action (clamped)
	//     { "time": 0.6, "target": "R1.position", "kind": "adjust", "steps": -3 }      by steps (clamped)
	//     { "time": 1.0, "kind": "parameter", "target": "M1", "key": "load", "value": 1.4 }   a tunable parameter
	// `analog` and `adjust` go to sim.input, `parameter` to sim.setParameter (target = the part).
	// `expectations` is optional; `value` is a bool, number or choice text; `tolerance` (numbers) defaults to 0.
	// The reader is shared with sim.replay (commands/StimulusFile.h, T-204).
	//
	// Output: plain English text, one line per item, stable and diff-able:
	//   expect <time> <signal> <expected>: pass | FAIL got <actual>
	//   time <end time>
	//   signal <notation> <value>
	//   trace <signals> signals <rows> rows <file> (with `trace`)
	//   timing <signals> lanes <file> (with `exportTiming`)
	//   <diagnostic line> (ERC findings, then the runtime log prefixed event / raised / cleared)
	//   <diagnostic line> of a command that failed, e.g. "error file.readFailed (...)", then the result
	//   report <kind> <rows> rows <file> (report export only)
	//   export <pdf|svg|png> <pages> pages <file>[, <file> ...] (page export only; the files written)
	//   result pass | result fail
	// A script run prints the script's log lines as they are, then `value <JSON>` when the script returned something,
	// `error <phase> line <n>: <message>` when it failed (ScenarioResult::errorLine; a failed command gives its
	// diagnostic lines as the message), a script file that cannot be read `error cli.badScriptFile (<file>, <why>)`,
	// and the result line.
	// A test run (`test`) prints per test ScenarioResult::testLines(): the script log, then one line per result
	//   expect <time> <signal> <expected>[ (<label>)]: pass | FAIL got <actual>
	//   check <label>: pass | FAIL
	//   never|always <from>..<to> <signal> <value>[ (<label>)]: pass | FAIL at <time> got <actual>
	//   waitUntil <time> <signal> <value>[ (<label>)]: pass | FAIL got <actual>
	//   points <got>/<max>
	// then the script's error line, and the diagnostic line of each failure (error test.failed (<what>, <why>) at
	// <location>); with `all` each test's lines follow "test <name>". A test that cannot be found prints
	// "error test.unknownTest (<name>)", an unreadable file "error file.readFailed (<file>, <why>)". The run ends with
	// the result line: pass when every test ran without a script error and every result passed.
	// A grading run (`grade`) prints one line per submission, in natural order of the file names
	//   grade <file> <points>/<max> <status>        (status pass | fail | error; max of GradingReport::maxPoints)
	// then "graded <n> submissions <report>". It returns 0 when every submission was graded (passed or not) and the
	// report was written, else 1 with the error line: "error grade.noSubmissions (<submissions>)", "error
	// grade.badReport (<file>)" for a report that is not .xlsx or .csv (a checks report that is not .csv), the test
	// file's "error file.readFailed (<file>, <why>)", or the report's "error file.writeFailed (<file>, <why>)".
	// Returns 0 when every command ran and every expectation passed, else 1.
	CIRCUIT_SIMULATOR_API int runCli(const CliOptions& options, QTextStream& out);
}
