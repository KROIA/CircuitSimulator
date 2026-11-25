// @file TraceCommands.h
// @brief Recorded traces (T-172, D-060 Q5; 03 section 6): trace.add, trace.remove, trace.list, query.trace and
// trace.exportCsv; trace.exportTiming (T-173). Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (simulation mode; `signal` in notation, 03 section 6, from the simulated block; a recording starts with the
	// run and holds every behaviour signal, action value and device command, change-encoded, capped at 2 million points):
	//   trace.add {signal} -> notation
	//     A potential (`Q1.13`), pin current (`Q1.13.i`) or measurement quantity (`M1.p`, T-176) is recorded from now on
	//     (sampled every step, stored on a relative change above 1e-9); a signal, action or command is recorded anyway
	//     and nothing changes.
	//   trace.remove {signal}   stops recording an added potential, pin current or measurement (its points are gone)
	//   trace.list -> [{signal, points, added}]   every trace with a notation: the signals, then the added ones
	//   query.trace {signal, from?, to?} -> [{time, value}]
	//     The points (changes) of the trace with from <= time <= to (default: the whole run), preceded by the last point
	//     before `from` when there is one, so the value at `from` is known. A point at time t is the value the frame
	//     at t shows (from the step that ends at t).
	//   trace.exportCsv {file, signals, step?} -> rows written
	//     `signals`: notations separated by commas. CSV (comma between cells, decimal point, CRLF, UTF-8 without BOM):
	//     the header `time,<signal>,...`, then one row per time: every `step` s from 0 to the time reached, or without
	//     `step` every time at which one of the signals changes. A cell is the value at that time (valueText: true /
	//     false, a number, the choice text); empty before the trace's first point.
	//   trace.exportTiming {file, signals, from?, to?, width?} -> lanes written (T-173)
	//     The timing diagram (render/TraceRenderer.h) of the `signals` in the Print theme, one lane each, from `from`
	//     (default 0) to `to` (default the time reached; one second when nothing was simulated yet): .svg or .png,
	//     `width` px wide (200 to 10000, default 1200) and as high as the lanes need. CircuitSimCli --export-timing.
	// Refused: the notation errors of signalFromText; query.noValue (notation) for a reference that is not recorded;
	// command.badArgument (command id, argument name) for a bad window (from, to), file (not .csv; trace.exportTiming:
	// not .svg or .png), width, signals (none) or step
	// (not above 0, or more than 10 million rows), and trace.remove of a trace that was not added; file.writeFailed
	// (path, reason).
	void addTraceCommands(CommandRegistry& registry);
}
