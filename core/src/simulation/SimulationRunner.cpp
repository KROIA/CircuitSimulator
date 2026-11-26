// @file SimulationRunner.cpp
// @brief SimulationRunner (03 section 8): one stepping loop, run by the worker thread or by the control calls.
#include "simulation/SimulationRunner.h"
#include "simulation/SignalNotation.h"
#include "model/Keys.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <thread>

namespace CircuitSimulator
{
	namespace
	{
		// The pause conditions of a runner with the values they watched after the last step. Only the thread that runs
		// the loop evaluates a set; setPauseConditions replaces the whole set.
		struct PauseSet
		{
			std::vector<SimulationRunner::PauseCondition> conditions;
			std::vector<std::vector<int>> tripSlots;		// protectionTrip: the signalTable indices of the `tripped` signals
			std::vector<std::vector<bool>> watched;		// per condition: the condition, or each `tripped` signal

			PauseSet(std::vector<SimulationRunner::PauseCondition> list, const Frame& frame)
				: conditions(std::move(list))
			{
				for (const SimulationRunner::PauseCondition& condition : conditions)
				{
					std::vector<int> tripped;
					if (condition.protectionTrip && frame.model)
						for (std::size_t k = 0; k < frame.model->signalTable.size(); ++k)
						{
							const SignalRef& ref = frame.model->signalTable[k];
							if (ref.kind == SignalRef::Kind::Signal && ref.name == Keys::kTripped)
								tripped.push_back(int(k));
						}
					tripSlots.push_back(std::move(tripped));
				}
				for (std::size_t c = 0; c < conditions.size(); ++c)
					watched.push_back(values(c, frame));
			}

			std::vector<bool> values(std::size_t c, const Frame& frame) const
			{
				const SimulationRunner::PauseCondition& condition = conditions[c];
				if (!condition.protectionTrip)
					return { condition.condition && condition.condition(frame) };
				std::vector<bool> result;
				for (int slot : tripSlots[c])
				{
					const SignalValue* value = std::size_t(slot) < frame.signalValues.size() ? &frame.signalValues[std::size_t(slot)] : nullptr;
					const bool* on = value ? std::get_if<bool>(value) : nullptr;
					result.push_back(on && *on);
				}
				return result;
			}

			// Updates the watched values from `frame`; the first condition with a value that turned true is the hit.
			std::optional<SimulationRunner::PauseHit> check(const Frame& frame)
			{
				std::optional<SimulationRunner::PauseHit> hit;
				for (std::size_t c = 0; c < conditions.size(); ++c)
				{
					std::vector<bool> now = values(c, frame);
					for (std::size_t k = 0; k < now.size() && !hit; ++k)
						if (now[k] && !watched[c][k])
						{
							hit = SimulationRunner::PauseHit{ int(c), frame.time, {} };
							if (conditions[c].protectionTrip && frame.model)
								hit->signal = frame.model->signalTable[std::size_t(tripSlots[c][k])];
						}
					watched[c] = std::move(now);
				}
				return hit;
			}
		};
	}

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
		std::shared_ptr<PauseSet> pauses;	// null: none
		std::optional<SimulationRunner::PauseHit> pauseHit;
		std::shared_ptr<const Frame> frame;
		SimulationRunner::Listener listener;
		std::thread worker;
		struct Snapshot
		{
			SimulationRunner::SnapshotInfo info;
			std::shared_ptr<const SimulationSnapshot> state;
		};
		std::vector<Snapshot> snapshots;	// oldest first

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

		// `steps` steps, each taking the stimuli posted so far; the last one publishes a frame. With pause conditions
		// every step publishes one and they are checked; one that turns true ends the batch there (`hit`).
		std::shared_ptr<const Frame> runSteps(int steps, PauseSet* pauseSet, std::optional<SimulationRunner::PauseHit>& hit)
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
				if (pauseSet)
				{
					simulation.advance(dt);
					hit = pauseSet->check(*simulation.frame());
					if (hit)
						return simulation.frame();
				}
				else if (k + 1 < steps)
					simulation.step();
				else
					simulation.advance(dt);
			}
			const std::lock_guard<std::mutex> guard(simulationMutex);
			return simulation.frame();
		}

		// Adds or removes a trace between two steps; an idle runner takes the frame the simulation published for it
		// (a running batch publishes a newer one at its end).
		template<typename Change>
		bool changeTraces(Change change)
		{
			bool changed = false;
			std::shared_ptr<const Frame> published;
			{
				const std::lock_guard<std::mutex> guard(simulationMutex);
				changed = change(simulation);
				published = simulation.frame();
			}
			const std::lock_guard<std::mutex> guard(mutex);
			if (!busy)
				frame = published;
			return changed;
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
				const std::shared_ptr<PauseSet> pauseSet = pauses && !pauses->conditions.empty() ? pauses : nullptr;
				busy = true;
				lock.unlock();

				std::optional<SimulationRunner::PauseHit> hit;
				const std::shared_ptr<const Frame> published = runSteps(steps, pauseSet.get(), hit);
				const bool reached = published->time >= until - dt / 2 || (check && check(*published));

				lock.lock();
				frame = published;
				const bool paused = hit && pauseSet == pauses;	// not when the conditions were replaced meanwhile
				if (reached || paused)
					stopRun();
				if (paused)
				{
					pauseHit = hit;
					singleSteps = 0;
				}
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
			s.pauseHit.reset();
		});
	}

	void SimulationRunner::pause()
	{
		RunnerState& s = *m_state;
		s.control([&s] {
			s.stopRun();
			s.pauseHit.reset();
		});
	}

	void SimulationRunner::singleStep()
	{
		RunnerState& s = *m_state;
		s.control([&s] {
			if (s.running)
				return;
			++s.singleSteps;
			s.pauseHit.reset();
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
			s.pauseHit.reset();
		});
	}

	void SimulationRunner::setPauseConditions(std::vector<PauseCondition> conditions)
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		m_state->pauses = conditions.empty() ? nullptr : std::make_shared<PauseSet>(std::move(conditions), *m_state->frame);
		m_state->pauseHit.reset();
	}

	std::optional<SimulationRunner::PauseHit> SimulationRunner::pauseHit() const
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		return m_state->pauseHit;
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

	bool SimulationRunner::addTrace(const SignalRef& ref)
	{
		return m_state->changeTraces([&ref](Simulation& simulation) { return simulation.addTrace(ref); });
	}

	bool SimulationRunner::removeTrace(const SignalRef& ref)
	{
		return m_state->changeTraces([&ref](Simulation& simulation) { return simulation.removeTrace(ref); });
	}

	bool SimulationRunner::takeSnapshot(const QString& name)
	{
		RunnerState& s = *m_state;
		// The control lock is held throughout, so no run starts meanwhile; the simulation lock is only ever taken after it.
		const std::lock_guard<std::mutex> guard(s.mutex);
		if (!s.isIdle())
			return false;
		RunnerState::Snapshot snapshot;
		{
			const std::lock_guard<std::mutex> simulationGuard(s.simulationMutex);
			snapshot.state = s.simulation.snapshot();
			snapshot.info = { name, s.simulation.time() };
		}
		s.snapshots.erase(std::remove_if(s.snapshots.begin(), s.snapshots.end(), [&name](const RunnerState::Snapshot& known) { return known.info.name == name; }),
						  s.snapshots.end());
		if (s.snapshots.size() >= std::size_t(maxSnapshots))
			s.snapshots.erase(s.snapshots.begin());
		s.snapshots.push_back(std::move(snapshot));
		return true;
	}

	bool SimulationRunner::restoreSnapshot(const QString& name)
	{
		RunnerState& s = *m_state;
		Listener notify;
		std::shared_ptr<const Frame> published;
		{
			const std::lock_guard<std::mutex> guard(s.mutex);
			const auto found = std::find_if(s.snapshots.begin(), s.snapshots.end(), [&name](const RunnerState::Snapshot& known) { return known.info.name == name; });
			if (!s.isIdle() || found == s.snapshots.end())
				return false;
			{
				const std::lock_guard<std::mutex> simulationGuard(s.simulationMutex);
				s.simulation.restore(*found->state);
				published = s.simulation.frame();
			}
			s.pending.clear();
			s.frame = published;
			if (s.pauses)
				s.pauses = std::make_shared<PauseSet>(s.pauses->conditions, *published);
			s.pauseHit.reset();
			notify = s.listener;
		}
		if (notify)
			notify(published);
		return true;
	}

	std::vector<SimulationRunner::SnapshotInfo> SimulationRunner::snapshots() const
	{
		const std::lock_guard<std::mutex> guard(m_state->mutex);
		std::vector<SnapshotInfo> list;
		for (const RunnerState::Snapshot& snapshot : m_state->snapshots)
			list.push_back(snapshot.info);
		return list;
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
