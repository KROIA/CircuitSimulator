// @file TST_runner.h
// @brief Tests of the SimulationRunner (03-simulation-engine, section 8): the same recording gives the same frames
// threaded and unthreaded, live input applies at the next step, and the controls. No sleeps, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_simulation.h"

namespace RunnerTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SimulationTestHelpers;

	constexpr double kTimeout = 30.0;	// s; only reached when the runner hangs

	inline Stimulus timed(const Project& project, const char* part, bool value, double time)
	{
		Stimulus stimulus;
		stimulus.time = time;
		stimulus.target = partOf(project, part);
		stimulus.action = Keys::kSwitchManual;
		stimulus.kind = Stimulus::Kind::SetInput;
		stimulus.value = value;
		return stimulus;
	}

	inline bool flagOf(const Frame& frame, const Project& project, const char* notation)
	{
		const std::optional<SignalValue> value = frame.value(project, project.root, QString::fromLatin1(notation));
		const bool* on = value ? std::get_if<bool>(&*value) : nullptr;
		return on && *on;
	}

	// The latch example from a pre-timed recording: start (S2) until K1 pulls in, run on to 0.6 s past the stop
	// (S1), one single step. Returns every published frame as text, then the recording.
	inline std::vector<std::string> latchRun(const Project& project, const std::shared_ptr<const RuntimeModel>& model, bool threaded)
	{
		std::vector<std::string> frames;
		SimulationRunner runner(model, threaded);
		runner.setListener([&frames](const std::shared_ptr<const Frame>& frame) { frames.push_back(dump(*frame)); });
		runner.setSpeed(SimulationRunner::asFastAsPossible);
		for (const Stimulus& stimulus : { timed(project, "S2.closed", true, 0.010), timed(project, "S2.closed", false, 0.060),
										  timed(project, "S1.closed", true, 0.400), timed(project, "S1.closed", false, 0.450) })
			runner.post(stimulus);

		runner.runUntil(0.2, [&project](const Frame& frame) { return flagOf(frame, project, "K1.output"); });
		frames.push_back(runner.wait(kTimeout) ? "until K1" : "timeout");
		runner.runUntil(0.6);
		frames.push_back(runner.wait(kTimeout) ? "until 0.6" : "timeout");
		runner.singleStep();
		frames.push_back(runner.wait(kTimeout) ? "step" : "timeout");
		for (const Stimulus& applied : runner.stimulusLog())
			frames.push_back(std::to_string(applied.time) + " " + applied.action.toStdString() + (applied.value ? " on" : " off"));
		return frames;
	}
}

class TST_runner : public UnitTest::Test
{
	TEST_CLASS(TST_runner)
public:
	TST_runner()
		: Test("TST_runner")
	{
		ADD_TEST(TST_runner::sameFramesThreadedAndNot);
		ADD_TEST(TST_runner::liveInputAtNextStep);
		ADD_TEST(TST_runner::controls);
	}

private:
	TEST_FUNCTION(sameFramesThreadedAndNot)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace RunnerTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;

		const std::vector<std::string> reference = latchRun(project, model, false);
		const auto marker = std::find(reference.begin(), reference.end(), "until K1");
		TEST_ASSERT(marker != reference.end() && marker != reference.begin());
		TEST_ASSERT(std::find(reference.begin(), reference.end(), "timeout") == reference.end());
		TEST_COMPARE(std::count_if(reference.begin(), reference.end(), [](const std::string& line) { return line.find("switchManual") != std::string::npos; }), 4);
		// The condition stops at the first frame with K1 pulled in: the step 15 ms after the press at 10 ms, ending at 26 ms.
		if (marker != reference.end() && marker != reference.begin())
		{
			const double stoppedAt = std::stod((marker - 1)->substr(2));
			TEST_ASSERT_M(std::abs(stoppedAt - 0.026) < 1e-9, std::to_string(stoppedAt));
		}

		// The worker runs the same recording to the same frames, every time.
		for (int k = 0; k < 20; ++k)
		{
			TEST_ASSERT_M(latchRun(project, model, true) == reference, "iteration " + std::to_string(k));
		}
	}

	// Live input (a past time) applies at the next step boundary and is logged with that step's time.
	TEST_FUNCTION(liveInputAtNextStep)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace RunnerTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		SimulationRunner runner(compiled(project), true);
		TEST_ASSERT(runner.threaded());
		runner.setSpeed(SimulationRunner::asFastAsPossible);
		runner.runUntil(0.1);
		TEST_ASSERT(runner.wait(kTimeout));
		TEST_COMPARE_F(runner.frame()->time, 0.1, 1e-12);

		runner.post(timed(project, "S2.closed", true, 0.0));
		TEST_ASSERT(runner.stimulusLog().empty());	// paused: nothing applies
		runner.singleStep();
		TEST_ASSERT(runner.wait(kTimeout));
		const std::vector<Stimulus> log = runner.stimulusLog();
		TEST_COMPARE(log.size(), std::size_t(1));
		TEST_ASSERT(!log.empty() && std::abs(log.front().time - 0.1) < 1e-12);
		TEST_COMPARE_F(runner.frame()->time, 0.101, 1e-12);
		TEST_ASSERT(flagOf(*runner.frame(), project, "S2.closed"));
	}

	TEST_FUNCTION(controls)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace RunnerTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);

		// Unthreaded: the calls run on this thread and return stopped.
		{
			SimulationRunner runner(model, false);
			TEST_COMPARE_F(runner.frame()->time, 0.0, 1e-12);
			runner.singleStep();
			TEST_COMPARE_F(runner.frame()->time, 0.001, 1e-12);
			runner.setSpeed(SimulationRunner::asFastAsPossible);
			runner.runUntil(0.05);
			TEST_COMPARE_F(runner.frame()->time, 0.05, 1e-12);
			// start() runs until the listener pauses it; unpaced frames come every 20 ms.
			int frames = 0;
			runner.setListener([&runner, &frames](const std::shared_ptr<const Frame>& frame) {
				++frames;
				if (frame->time >= 0.1)
					runner.pause();
			});
			runner.start();
			TEST_COMPARE_F(runner.frame()->time, 0.11, 1e-12);
			TEST_COMPARE(frames, 3);
			TEST_ASSERT(runner.wait(0));
		}

		// Threaded: start returns at once; pause stops it; the destructor stops a running worker.
		{
			SimulationRunner runner(model, true);
			runner.setSpeed(SimulationRunner::asFastAsPossible);
			runner.start();
			runner.pause();
			TEST_ASSERT(runner.wait(kTimeout));
			const double stopped = runner.frame()->time;
			runner.singleStep();
			TEST_ASSERT(runner.wait(kTimeout));
			TEST_COMPARE_F(runner.frame()->time, stopped + 0.001, 1e-9);
			runner.start();
		}
	}
};

TEST_INSTANTIATE(TST_runner);
