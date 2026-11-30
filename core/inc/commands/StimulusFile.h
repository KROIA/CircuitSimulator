// @file StimulusFile.h
// @brief The stimulus file (`*.stim.json`, CliRun.h) read once for the CLI and for sim.replay, and the state of a
// replay in the user's simulation (T-204, D-065 Q10/Q11): its expectations checked at their times as test results.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ScenarioRunner.h"
#include "simulation/SignalNotation.h"
#include <QVariantMap>
#include <vector>

namespace CircuitSimulator
{
	struct CommandContext;

	// One point expectation of a stimulus file: at `time` the signal (notation) has `value` (numbers within `tolerance`).
	struct StimulusExpectation
	{
		double time = 0.0;
		QString signal;
		SignalValue value = false;
		double tolerance = 0.0;
	};

	// A stimulus file as read: the stimuli as sim.input / sim.setParameter arguments in file order (kind `parameter`
	// goes to sim.setParameter), the expectations sorted by time (stable).
	struct StimulusFile
	{
		std::vector<QVariantMap> stimuli;
		std::vector<StimulusExpectation> expectations;
	};

	// Reads the stimulus file `path` (file or resource) into `file`. On failure returns the problem: the read error
	// (`unreadable` set to true when given), the JSON parse message, or the JSON pointer of the bad entry ("/stimuli/2",
	// "/expectations/0", "/" for a document that is no object). Empty on success. The stimuli's fields are checked when
	// they are posted (sim.input).
	CIRCUIT_SIMULATOR_API QString readStimulusFile(const QString& path, StimulusFile& file, bool* unreadable = nullptr);

	// A replay in the user's simulation (sim.replay): what it posted and what it checks. Lives in CommandContext::replay
	// until sim.stop, the next sim.start or sim.replay, a restored snapshot or another file.
	struct ReplayState
	{
		struct Expectation
		{
			StimulusExpectation expected;
			double checkTime = 0.0;	// `time` on the step grid (the frame the CLI reads after sim.advance {to: time})
			SignalRef ref;			// resolved at the start; unused when `found` is false
			bool found = false;		// the notation names something
		};

		QString path;						// the stimulus file as given
		std::vector<double> stimulusTimes;	// of the posted stimuli, ascending
		std::vector<Expectation> expectations;	// by time
		std::vector<TestResult> results;	// one per checked expectation, in order (Kind Expect)

		int total() const { return int(stimulusTimes.size() + expectations.size()); }
		// Stimuli applied by `time` (the frame time) plus the expectations checked.
		int done(double time) const;
		bool finished() const { return results.size() == expectations.size(); }
		int passed() const;
	};

	// Checks the expectations of the context's replay that are due at the latest frame (frame time >= checkTime): the
	// signal's recorded value at checkTime (its trace; sim.replay adds a trace for a potential, pin current or measurement
	// first) against the expected value, as the CLI's stim run compares them. Appends one TestResult per expectation
	// (label empty, points 1 when passed, location the part the signal names; actual "nothing" when the signal names
	// nothing or has no value). Returns the number checked now; 0 without a replay or a runner. Called by query.replay and,
	// in a front end, by ProjectSession after every command and before every framePublished.
	CIRCUIT_SIMULATOR_API int checkReplay(CommandContext& context);

	// A replay result as a Messages entry (source Test): a failure is TestResult::diagnostic() (error test.failed), a pass
	// is info test.passed with the description as its argument, at the same location and time.
	CIRCUIT_SIMULATOR_API Diagnostic replayDiagnostic(const TestResult& result);
}
