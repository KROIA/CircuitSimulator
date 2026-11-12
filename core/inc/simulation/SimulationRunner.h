// @file SimulationRunner.h
// @brief The runner that owns a Simulation (03-simulation-engine, section 8): start, pause, single step, speed, run
// until a time or a signal condition, on a worker thread or on the caller's thread with the same interface.
#pragma once

#include "simulation/Runtime.h"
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
		// True when the runner is paused and idle; waits up to `seconds` for it. Always true unthreaded.
		bool wait(double seconds) const;

		// Thread-safe. The stimulus applies at the first step boundary at or after its time; live input (time 0
		// or any past time) at the next one, and it is logged with that step's time.
		void post(const Stimulus& stimulus);
		// Thread-safe: the latest published frame.
		std::shared_ptr<const Frame> frame() const;
		// Thread-safe copy of the applied stimuli (the recording).
		std::vector<Stimulus> stimulusLog() const;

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
