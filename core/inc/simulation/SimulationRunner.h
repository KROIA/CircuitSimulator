// @file SimulationRunner.h
// @brief The runner that owns a Simulation (03-simulation-engine, section 8): start, pause, single step, speed, run
// until a time or a signal condition, persistent pause conditions, snapshots, on a worker thread or on the caller's
// thread with the same interface.
#pragma once

#include "simulation/Runtime.h"
#include "simulation/SignalNotation.h"
#include <functional>
#include <memory>
#include <vector>

namespace CircuitSimulator
{
	struct RunnerState;

	// Owns the Simulation; nothing else calls it (tests of the engine aside). `threaded` true: the simulation runs on
	// a worker thread and the control calls return at once. `threaded` false: the control calls run the simulation
	// on the caller's thread and return when it stops, so start() without a stop only ends when the listener calls
	// pause(). Frames depend only on simulated time, the stimuli and the control calls, never on wall-clock time.
	class CIRCUIT_SIMULATOR_API SimulationRunner
	{
	public:
		using Condition = std::function<bool(const Frame&)>;
		using Listener = std::function<void(const std::shared_ptr<const Frame>&)>;

		static constexpr double asFastAsPossible = 0.0;	// speed: no pacing

		// `model` is a compile result without errors (not null).
		SimulationRunner(std::shared_ptr<const RuntimeModel> model, bool threaded, double step = Simulation::defaultStep);
		~SimulationRunner();	// stops and joins the worker
		SimulationRunner(const SimulationRunner&) = delete;
		SimulationRunner& operator=(const SimulationRunner&) = delete;

		bool threaded() const;

		// Runs until pause(), paced by the speed.
		void start();
		// Stops at the next step boundary and drops a pending run-until.
		void pause();
		// One step and a frame; only while paused.
		void singleStep();
		// Real-time factor (1 = real time); asFastAsPossible or less runs unpaced.
		void setSpeed(double factor);
		double speed() const;
		// True while a run (start or runUntil) is going on.
		bool running() const;
		// Thread-safe: the real-time factor the run actually reaches, simulated over wall time, measured every
		// `speedWindow` of wall time (03 section 8: shown when the machine cannot keep up). Paced it is the speed
		// while the machine keeps up and less when it cannot. Until the first measurement of a run it is the speed
		// (0 unpaced); 0 while not running.
		double speedReached() const;
		static constexpr double speedWindow = 0.5;	// s of wall time per speed measurement
		// Replaces the wall clock (seconds, monotonic) used for pacing and speedReached; empty restores the steady
		// clock. For tests: a clock that falls behind the simulated time makes the runner skip its pacing waits.
		void setWallClock(std::function<double()> seconds);
		// Runs, paced by the speed, until simulated `time` is reached or `condition` holds for a frame (checked
		// after every step while set), then pauses.
		void runUntil(double time, Condition condition = {});
		// A persistent pause condition (Pause When, D7; T-182). While set it is checked after every step, single steps
		// included, and a run pauses on the step where it turns true: one that already holds when it is set, or still
		// holds after the pause, pauses again only after it turned false and true again.
		struct PauseCondition
		{
			Condition condition;			// holds for a frame (signalCondition); unused with protectionTrip
			bool protectionTrip = false;	// instead: any part signal named `tripped` turns true (a source's breaker,
											// a protection device)
		};
		// Why the last run paused at a pause condition.
		struct PauseHit
		{
			int condition = -1;	// index into the conditions of setPauseConditions
			double time = 0;	// of the frame it paused at
			SignalRef signal;	// protectionTrip: the `tripped` signal that turned true
		};
		// Replaces the pause conditions; their state starts from the latest frame. Thread-safe, also while running.
		void setPauseConditions(std::vector<PauseCondition> conditions);
		// The condition that paused the run last; cleared by start, runUntil, singleStep, pause and setPauseConditions.
		std::optional<PauseHit> pauseHit() const;
		// True when the runner is paused and idle; waits up to `seconds` for it. Always true unthreaded.
		bool wait(double seconds) const;

		// Thread-safe. The stimulus applies at the first step boundary at or after its time; live input (time 0
		// or any past time) at the next one, and it is logged with that step's time.
		void post(const Stimulus& stimulus);
		// Thread-safe: the latest published frame.
		std::shared_ptr<const Frame> frame() const;
		// Thread-safe copy of the applied stimuli (the recording).
		std::vector<Stimulus> stimulusLog() const;
		// Thread-safe, also while running: Simulation::addTrace and removeTrace (T-172). The latest frame has the change
		// at once (while a batch runs, from its end).
		bool addTrace(const SignalRef& ref);
		bool removeTrace(const SignalRef& ref);

		// Snapshots (Q12; T-183): copies of the state (Simulation::snapshot) in memory, for this run only (stop and a new
		// runner start without any), at most maxSnapshots: a new one past that drops the oldest. Thread-safe; taking and
		// restoring only while paused and idle, otherwise both return false.
		static constexpr int maxSnapshots = 20;
		struct SnapshotInfo
		{
			QString name;
			double time = 0;	// of the frame it was taken at
		};
		// A snapshot of the current state named `name`; one of the same name is replaced.
		bool takeSnapshot(const QString& name);
		// Back to the snapshot `name` (Simulation::restore): the stimuli posted but not yet applied are dropped, the pause
		// conditions start again from the restored frame, and the listener gets that frame (on the calling thread).
		// False also when there is no snapshot `name`.
		bool restoreSnapshot(const QString& name);
		// Oldest first.
		std::vector<SnapshotInfo> snapshots() const;

		// "Frame published": called after every published frame on the thread that runs the simulation (the
		// worker when threaded), with no lock held, so it may call the runner. A GUI forwards it to its own thread.
		void setListener(Listener listener);

	private:
		std::unique_ptr<RunnerState> m_state;
	};

	// A signal value compared with an expected one: numbers within `tolerance`, booleans and choices exactly.
	// False when there is no value or the types differ.
	CIRCUIT_SIMULATOR_API bool signalMatches(const std::optional<SignalValue>& actual, const SignalValue& expected, double tolerance);
	// The value of `notation` in `frame` (Frame::value) compared with `expected`.
	CIRCUIT_SIMULATOR_API bool signalMatches(const Frame& frame, const Project& project, const QUuid& root, const QString& notation,
											 const SignalValue& expected, double tolerance);
	// A runUntil condition: holds when `notation` matches `expected`. The notation is resolved once; an empty
	// function and the lookup errors in `diagnostics` when it names nothing.
	CIRCUIT_SIMULATOR_API SimulationRunner::Condition signalCondition(const Project& project, const QUuid& root, const QString& notation,
																	  const SignalValue& expected, double tolerance,
																	  std::vector<Diagnostic>* diagnostics = nullptr);
}
