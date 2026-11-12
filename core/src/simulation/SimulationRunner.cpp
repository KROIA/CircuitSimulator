// @file SimulationRunner.cpp
// @brief SimulationRunner (03 section 8): one stepping loop, run by the worker thread or by the control calls.
#include "simulation/SimulationRunner.h"
#include "simulation/SignalNotation.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <thread>

namespace CircuitSimulator
{
	struct RunnerState
	{
		using Clock = std::chrono::steady_clock;
		static constexpr double frameInterval = 1.0 / 60;	// s of wall time per frame when paced
		static constexpr double unpacedBatch = 0.020;		// s of simulated time per frame when unpaced
		static constexpr double maximumLag = 0.25;			// s behind real time before pacing gives up catching up

		RunnerState(std::shared_ptr<const RuntimeModel> model, double step)
			: simulation(std::move(model), step)
			, dt(step)
			, frame(simulation.frame())
		{}

		// Only the thread that runs the loop changes the simulation, under `simulationMutex`.
		Simulation simulation;
		const double dt;
		mutable std::mutex simulationMutex;

		// Control state, under `mutex`.
		mutable std::mutex mutex;
		mutable std::condition_variable wake;	// control changed
		mutable std::condition_variable idle;	// the loop went idle
		bool threaded = false;
		bool running = false;
		int singleSteps = 0;
		double speed = 1.0;
		double untilTime = std::numeric_limits<double>::infinity();
		SimulationRunner::Condition condition;
		bool busy = false;		// a batch is between its start and its listener call
		bool driving = false;	// unthreaded: a control call runs the loop
		bool quit = false;
		bool anchored = false;	// pacing: wall time `anchorWall` is simulated time `anchorTime`
		double anchorWall = 0;
		double anchorTime = 0;
		bool measuring = false;	// speed reached: the window started at wall time `measureWall`, simulated `measureTime`
		double measureWall = 0;
		double measureTime = 0;
		double reached = 0;
		std::function<double()> wallClock;	// empty: the steady clock
		std::vector<Stimulus> pending;
		std::shared_ptr<const Frame> frame;
		SimulationRunner::Listener listener;
		std::thread worker;

		bool isIdle() const
		{
			return !running && singleSteps == 0 && !busy;
		}

		double wallNow() const
		{
			if (wallClock)
				return wallClock();
			return std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
		}

		// A new run or speed: pacing and the speed measurement start over.
		void restartPacing()
		{
			anchored = false;
			measuring = false;
			reached = std::max(speed, SimulationRunner::asFastAsPossible);
		}

		void stopRun()
		{
			running = false;
			untilTime = std::numeric_limits<double>::infinity();
			condition = {};
			restartPacing();
		}

		// At the start of a running batch: closes the measurement window once it spans speedWindow of wall time.
		void measureSpeed(double now)
		{
			const double wall = wallNow();
			if (measuring && wall - measureWall < SimulationRunner::speedWindow)
				return;
			if (measuring)
				reached = (now - measureTime) / (wall - measureWall);
			measuring = true;
			measureWall = wall;
			measureTime = now;
		}

		// Applies `change` under the lock, then lets the loop act on it: the worker, or this thread when unthreaded
		// (unless the loop already runs further up this thread's stack, e.g. a control call from the listener).
		template<typename Change>
		void control(Change change)
		{
			std::unique_lock<std::mutex> lock(mutex);
			change();
			if (threaded)
			{
				wake.notify_all();
				return;
			}
			if (driving)
				return;
			driving = true;
			lock.unlock();
			loop(false);
			lock.lock();
			driving = false;
		}

		// `steps` steps, each taking the stimuli posted so far; the last one publishes a frame.
		std::shared_ptr<const Frame> runSteps(int steps)
		{
			CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
			for (int k = 0; k < steps; ++k)
			{
				std::vector<Stimulus> due;
				{
					const std::lock_guard<std::mutex> guard(mutex);
					due.swap(pending);
				}
				const std::lock_guard<std::mutex> guard(simulationMutex);
				for (const Stimulus& stimulus : due)
					simulation.post(stimulus);
				if (k + 1 < steps)
					simulation.step();
				else
					simulation.advance(dt);
			}
			const std::lock_guard<std::mutex> guard(simulationMutex);
			return simulation.frame();
		}

		// The worker runs it until quit; a control call runs it until there is nothing to do.
		void loop(bool untilQuit)
		{
			std::unique_lock<std::mutex> lock(mutex);
			for (;;)
			{
				if (quit)
					return;
				if (!running && singleSteps == 0)
				{
					anchored = false;
					idle.notify_all();
					if (!untilQuit)
						return;
					wake.wait(lock, [this] { return quit || running || singleSteps > 0; });
					continue;
				}

				// One batch: a single step, or the steps up to the next frame (one per frame while a condition is set).
				const bool single = !running;
				if (single)
					--singleSteps;
				const double now = frame->time;
				int steps = 1;
				if (!single && !condition)
				{
					const double span = speed > SimulationRunner::asFastAsPossible ? frameInterval * speed : unpacedBatch;
					steps = std::max(1, int(std::lround(span / dt)));
				}
				if (!single && std::isfinite(untilTime))
					steps = std::min(steps, int(std::lround((untilTime - now) / dt)));
				if (steps <= 0)
				{
					stopRun();
					continue;
				}
				if (!single && speed > SimulationRunner::asFastAsPossible && !anchored)
				{
					anchored = true;
					anchorWall = wallNow();
					anchorTime = now;
				}
				if (!single)
					measureSpeed(now);
				const SimulationRunner::Condition check = single ? SimulationRunner::Condition() : condition;
				const double until = single ? std::numeric_limits<double>::infinity() : untilTime;
				busy = true;
				lock.unlock();

				const std::shared_ptr<const Frame> published = runSteps(steps);
				const bool reached = published->time >= until - dt / 2 || (check && check(*published));

				lock.lock();
				frame = published;
				if (reached)
					stopRun();
				const SimulationRunner::Listener notify = listener;
				lock.unlock();
				if (notify)
				{
					CS_SIM_PROFILING_BLOCK("frame listener", CS_COLOR_STAGE_1);
					notify(published);
				}
				lock.lock();
				busy = false;

				// Pacing: wait until the wall clock has caught up with the simulated time.
				if (running && anchored)
				{
					const double target = anchorWall + (published->time - anchorTime) / speed;
					const double wall = wallNow();
					if (wall - target > maximumLag)
					{
						anchorWall = wall;	// cannot keep up: run as fast as it goes from here
						anchorTime = published->time;
					}
					else if (target > wall)
						wake.wait_for(lock, std::chrono::duration<double>(target - wall), [this] { return quit || !running || !anchored; });
				}
			}
		}
	};

	SimulationRunner::SimulationRunner(std::shared_ptr<const RuntimeModel> model, bool threaded, double step)
		: m_state(std::make_unique<RunnerState>(std::move(model), step))
	{
		m_state->threaded = threaded;
		if (threaded)
			m_state->worker = std::thread([state = m_state.get()] {
				CS_PROFILING_THREAD("Simulation");
				state->loop(true);
			});
	}

	SimulationRunner::~SimulationRunner()
	{
		if (!m_state->worker.joinable())
			return;
		{
			const std::lock_guard<std::mutex> guard(m_state->mutex);
			m_state->quit = true;
		}
		m_state->wake.notify_all();
		m_state->worker.join();
	}

	bool SimulationRunner::threaded() const
	{
		return m_state->threaded;
	}

	void SimulationRunner::start()
	{
		RunnerState& s = *m_state;
		s.control([&s] {
			s.stopRun();
			s.running = true;
		});
	}

	void SimulationRunner::pause()
	{
		RunnerState& s = *m_state;
		s.control([&s] { s.stopRun(); });
	}

	void SimulationRunner::singleStep()
	{
		RunnerState& s = *m_state;
		s.control([&s] {
			if (!s.running)
				++s.singleSteps;
		});
	}

	void SimulationRunner::setSpeed(double factor)
	{
		RunnerState& s = *m_state;
		const std::lock_guard<std::mutex> guard(s.mutex);
		s.speed = factor;
		s.restartPacing();
		s.wake.notify_all();
	}

	double SimulationRunner::speed() const
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		return m_state->speed;
	}

	bool SimulationRunner::running() const
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		return m_state->running;
	}

	double SimulationRunner::speedReached() const
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		return m_state->running ? m_state->reached : 0.0;
	}

	void SimulationRunner::setWallClock(std::function<double()> seconds)
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		m_state->wallClock = std::move(seconds);
		m_state->restartPacing();
	}

	void SimulationRunner::runUntil(double time, Condition condition)
	{
		RunnerState& s = *m_state;
		s.control([&s, time, &condition] {
			s.stopRun();
			s.running = true;
			s.untilTime = time;
			s.condition = std::move(condition);
		});
	}

	bool SimulationRunner::wait(double seconds) const
	{
		std::unique_lock<std::mutex> lock(m_state->mutex);
		return m_state->idle.wait_for(lock, std::chrono::duration<double>(seconds), [this] { return m_state->isIdle(); });
	}

	void SimulationRunner::post(const Stimulus& stimulus)
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		m_state->pending.push_back(stimulus);
	}

	std::shared_ptr<const Frame> SimulationRunner::frame() const
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		return m_state->frame;
	}

	std::vector<Stimulus> SimulationRunner::stimulusLog() const
	{
		const std::lock_guard<std::mutex> guard(m_state->simulationMutex);
		return m_state->simulation.stimulusLog();
	}

	void SimulationRunner::setListener(Listener listener)
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		m_state->listener = std::move(listener);
	}

	bool signalMatches(const std::optional<SignalValue>& actual, const SignalValue& expected, double tolerance)
	{
		if (!actual || actual->index() != expected.index())
			return false;
		const double* number = std::get_if<double>(&*actual);
		return number ? std::abs(*number - std::get<double>(expected)) <= tolerance : *actual == expected;
	}

	bool signalMatches(const Frame& frame, const Project& project, const QUuid& root, const QString& notation,
					   const SignalValue& expected, double tolerance)
	{
		return signalMatches(frame.value(project, root, notation), expected, tolerance);
	}

	SimulationRunner::Condition signalCondition(const Project& project, const QUuid& root, const QString& notation,
												const SignalValue& expected, double tolerance, std::vector<Diagnostic>* diagnostics)
	{
		const SignalLookup lookup = signalFromText(project, root, notation);
		if (!lookup.ok())
		{
			if (diagnostics)
				diagnostics->insert(diagnostics->end(), lookup.diagnostics.begin(), lookup.diagnostics.end());
			return {};
		}
		return [ref = lookup.ref, expected, tolerance](const Frame& frame) { return signalMatches(frame.value(ref), expected, tolerance); };
	}
}
