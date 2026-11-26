// @file TST_traces.h
// @brief Signal recording (T-172, D-060 Q5; 03-simulation-engine section 6): the latch trace holds exactly its change
// points and every trace gives the value every frame showed; the cap drops the oldest points and raises
// sim.traceTruncated once; threaded and unthreaded runs record the same traces; the CSV of the star-delta stimulus run
// matches its golden; query.trace windows, trace.add / remove / list and trace.exportCsv; an MCB trip is in
// F1.tripped. Fixed step, no wall-clock time.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_protection.h"
#include "tests/TST_runner.h"
#include <QFile>
#include <QTemporaryDir>

namespace TraceTestHelpers
{
	using namespace CircuitSimulator;
	using namespace RunnerTestHelpers;

	const QString kStarDeltaProject = QStringLiteral(":/examples/stardelta.csim");
	const QString kStarDeltaStimuli = QStringLiteral(":/examples/stardelta.stim.json");
	const QString kTraceSignals = QStringLiteral("K1.output,K2.output,K3.output,T1.output,M1.on,M1.mode,M1.speed");

	inline QString traceGoldenPath() { return QStringLiteral(CS_FIXTURES_DIR "/reports/stardelta-trace.csv"); }

	// Start (S2) pressed from 10 to 60 ms, stop (S1) from 400 to 450 ms, as TST_runner.
	inline std::vector<Stimulus> latchStimuli(const Project& project)
	{
		return { timed(project, "S2.closed", true, 0.010), timed(project, "S2.closed", false, 0.060),
				 timed(project, "S1.closed", true, 0.400), timed(project, "S1.closed", false, 0.450) };
	}

	// The points of a trace as text, one "time value" per point.
	inline std::string pointsText(const Trace& trace)
	{
		std::string text;
		for (const TracePoint& point : trace)
			text += QString::number(point.time, 'g', 12).toStdString() + " " + valueText(point.value).toStdString() + "; ";
		return text;
	}

	// Every trace of a frame as text: equal text means equal recordings.
	inline std::string tracesText(const Frame& frame)
	{
		std::string text;
		for (const Trace& trace : frame.traces)
			text += pointsText(trace) + "\n";
		return text;
	}

	inline QString firstCode(const CommandResult& result)
	{
		return result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
	}
}

class TST_traces : public UnitTest::Test
{
	TEST_CLASS(TST_traces)
public:
	TST_traces()
		: Test("TST_traces")
	{
		ADD_TEST(TST_traces::latchChangePoints);
		ADD_TEST(TST_traces::capDropsOldest);
		ADD_TEST(TST_traces::recorderCut);
		ADD_TEST(TST_traces::threadedAndUnthreadedEqual);
		ADD_TEST(TST_traces::starDeltaCsvGolden);
		ADD_TEST(TST_traces::traceCommands);
		ADD_TEST(TST_traces::protectionTripRecorded);
	}

private:
	// K1.output of the latch changes three times: false from the start, true at 26 ms (the step that ends there, as
	// TST_runner), false again after the stop. Every trace gives, at each step's time, the value that step's frame showed,
	// and holds a point only where the value changed. An added potential and pin current follow the frames too.
	TEST_FUNCTION(latchChangePoints)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TraceTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		for (const Stimulus& stimulus : latchStimuli(project))
			simulation.post(stimulus);
		const SignalRef potential = refOf(project, "K1.A1");
		const SignalRef current = refOf(project, "K1.A1.i");
		TEST_ASSERT(simulation.addTrace(potential) && simulation.addTrace(current));
		TEST_ASSERT(simulation.addTrace(refOf(project, "K1.output")));	// recorded anyway: nothing added
		TEST_COMPARE(simulation.addedTraces().size(), std::size_t(2));

		std::vector<std::shared_ptr<const Frame>> frames = { simulation.frame() };
		while (simulation.time() < 1.0 - 1e-9)
		{
			simulation.advance(Simulation::defaultStep);
			frames.push_back(simulation.frame());
		}
		const Frame& last = *frames.back();
		TEST_COMPARE(last.traces.size(), model->signalTable.size() + 2);

		const Trace* output = last.trace(refOf(project, "K1.output"));
		TEST_ASSERT(output != nullptr);
		if (!output)
			return;
		TEST_COMPARE(output->size(), std::size_t(3));
		if (output->size() == 3)
		{
			TEST_COMPARE_F((*output)[0].time, 0.0, 1e-12);
			TEST_ASSERT((*output)[0].value == SignalValue(false));
			TEST_COMPARE_F((*output)[1].time, 0.026, 1e-9);
			TEST_ASSERT((*output)[1].value == SignalValue(true));
			TEST_ASSERT((*output)[2].time > 0.4 && (*output)[2].time < 0.6);
			TEST_ASSERT((*output)[2].value == SignalValue(false));
		}

		// Every signal-table trace against every frame: the value at the frame's time, and a point exactly where it changed.
		std::string problems;
		for (std::size_t slot = 0; slot < model->signalTable.size(); ++slot)
		{
			const Trace& trace = last.traces[slot];
			std::size_t changes = 1;
			for (std::size_t k = 0; k < frames.size(); ++k)
			{
				const std::optional<SignalValue> value = trace.valueAt(frames[k]->time);
				if (!value || *value != frames[k]->signalValues[slot])
					problems += "slot " + std::to_string(slot) + " at " + std::to_string(frames[k]->time) + "\n";
				if (k > 0 && frames[k]->signalValues[slot] != frames[k - 1]->signalValues[slot])
					++changes;
			}
			if (trace.size() != changes)
				problems += "slot " + std::to_string(slot) + " has " + std::to_string(trace.size()) + " points for " + std::to_string(changes) + " values\n";
		}
		TEST_ASSERT_M(problems.empty(), problems);

		// The added potential and current read as the frames do, and change only with the circuit (a handful of points).
		for (const SignalRef& ref : { potential, current })
		{
			const Trace* trace = last.trace(ref);
			TEST_ASSERT(trace != nullptr && !trace->empty() && trace->size() < 10);
			if (!trace)
				continue;
			for (const std::shared_ptr<const Frame>& frame : frames)
			{
				const double expected = std::get<double>(*frame->value(ref));
				const std::optional<SignalValue> value = trace->valueAt(frame->time);
				TEST_ASSERT_M(value && std::abs(std::get<double>(*value) - expected) <= 1e-9 * std::max(1.0, std::abs(expected)), std::to_string(frame->time));
			}
		}
		TEST_ASSERT_M(std::abs(std::get<double>(*last.trace(current)->valueAt(0.2))) > 1e-3, pointsText(*last.trace(current)) + " / " + pointsText(*last.trace(potential)));	// K1 holds
		TEST_ASSERT(std::abs(std::get<double>(*last.trace(current)->valueAt(0.005))) < 1e-6);	// before the start

		// A trace removed stops; its points stay with the frames that have it.
		TEST_ASSERT(simulation.removeTrace(potential));
		TEST_ASSERT(!simulation.removeTrace(potential));
		TEST_ASSERT(!simulation.removeTrace(refOf(project, "K1.output")));
		TEST_ASSERT(simulation.frame()->trace(potential) == nullptr && simulation.frame()->trace(current) != nullptr);
		TEST_ASSERT(last.trace(potential) != nullptr && !last.trace(potential)->empty());
	}

	// A limit of 40 points above the signals while S1's action flips every step: the oldest points go, sim.traceTruncated is raised once
	// (info) however often it cuts, the total stays at the limit, a trace that never changed keeps its one point, and
	// what is left is exact.
	TEST_FUNCTION(capDropsOldest)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TraceTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		const std::size_t limit = model->signalTable.size() + 40;
		simulation.setTraceLimit(limit);
		std::vector<std::shared_ptr<const Frame>> frames = { simulation.frame() };
		for (int k = 0; k < 400; ++k)
		{
			post(simulation, project, "S1.closed", Keys::kSwitchManual, Stimulus::Kind::ToggleInput);
			simulation.advance(Simulation::defaultStep);
			frames.push_back(simulation.frame());
		}
		const Frame& last = *frames.back();
		std::size_t total = 0;
		for (const Trace& trace : last.traces)
			total += trace.size();
		TEST_ASSERT_M(total <= limit, std::to_string(total));
		TEST_COMPARE(count(last, LogEntry::Kind::Event, "sim.traceTruncated"), 1);
		for (const LogEntry& entry : last.log)
			if (entry.diagnostic.code == QLatin1String("sim.traceTruncated"))
			{
				TEST_ASSERT(entry.diagnostic.severity == Diagnostic::Severity::Info);
				TEST_COMPARE(entry.diagnostic.arguments, QStringList{ QString::number(limit) });
			}

		const Trace* action = last.trace(refOf(project, "S1.switchManual"));
		const Trace* output = last.trace(refOf(project, "K1.output"));
		TEST_ASSERT(action && output);
		if (!action || !output)
			return;
		TEST_ASSERT_M(!action->empty() && action->front().time > 0.3, pointsText(*action));	// the oldest are gone
		TEST_COMPARE_F(action->back().time, 0.4, 1e-9);
		TEST_COMPARE(output->size(), std::size_t(1));	// never changed: its one point from the start stays
		TEST_COMPARE_F(output->front().time, 0.0, 1e-12);
		std::string problems;
		for (std::size_t slot = 0; slot < model->signalTable.size(); ++slot)
			for (const std::shared_ptr<const Frame>& frame : frames)
			{
				const Trace& trace = last.traces[slot];
				if (trace.empty() || frame->time < trace.front().time)
					continue;
				if (trace.valueAt(frame->time) != std::optional<SignalValue>(frame->signalValues[slot]))
					problems += "slot " + std::to_string(slot) + " at " + std::to_string(frame->time) + "\n";
			}
		TEST_ASSERT_M(problems.empty(), problems);
		// An early frame still sees the points that were dropped since.
		TEST_ASSERT(frames[5]->trace(refOf(project, "S1.switchManual"))->front().time < 1e-12);
	}

	// The cut on the recorder itself: trace 0 changes every time, trace 1 never; past the limit of 16 the oldest of
	// trace 0 go down to 14 points over both, trace 1 keeps its point.
	TEST_FUNCTION(recorderCut)
	{
		TEST_START;
		using namespace CircuitSimulator;

		TraceRecorder recorder(2);
		recorder.setLimit(16);
		TEST_ASSERT(recorder.record(1, 0.0, LiteralValue(QStringLiteral("idle"))));
		TEST_ASSERT(!recorder.record(1, 0.0, LiteralValue(QStringLiteral("idle"))));
		for (int k = 0; k < 15; ++k)
			TEST_ASSERT(recorder.record(0, k, LiteralValue(double(k))));
		TEST_ASSERT(!recorder.record(0, 15, LiteralValue(14.0 + 1e-12), 1e-9));	// within the relative tolerance
		TEST_ASSERT(!recorder.enforceLimit());	// 16 points: at the limit
		TEST_ASSERT(recorder.record(0, 15, LiteralValue(15.0)) && recorder.record(0, 16, LiteralValue(16.0)));
		TEST_COMPARE(recorder.points(), std::size_t(18));
		TEST_ASSERT(recorder.enforceLimit());
		TEST_ASSERT(recorder.truncated());
		TEST_ASSERT_M(recorder.points() <= 14, std::to_string(recorder.points()));
		const Trace changing = recorder.trace(0);
		const Trace constant = recorder.trace(1);
		TEST_COMPARE(constant.size(), std::size_t(1));
		TEST_COMPARE(changing.size(), recorder.points() - 1);
		TEST_COMPARE_F(changing.back().time, 16.0, 0.0);
		TEST_COMPARE_F(changing.front().time, double(17 - changing.size()), 0.0);
		TEST_ASSERT(!changing.valueAt(changing.front().time - 0.5));
		TEST_ASSERT(changing.valueAt(10.5) == std::optional<LiteralValue>(LiteralValue(10.0)));
		TEST_ASSERT(constant.valueAt(100) == std::optional<LiteralValue>(LiteralValue(QStringLiteral("idle"))));
	}

	// The latch run of TST_runner (run until K1, to 0.6 s, a single step) with an added pin current records the same
	// traces threaded and unthreaded.
	TEST_FUNCTION(threadedAndUnthreadedEqual)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TraceTestHelpers;

		const Project project = loadOrEmpty(kLatchPath);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		std::vector<std::string> recorded;
		for (const bool threaded : { false, true })
		{
			SimulationRunner runner(model, threaded);
			runner.setSpeed(SimulationRunner::asFastAsPossible);
			TEST_ASSERT(runner.addTrace(refOf(project, "K1.A1.i")));
			TEST_ASSERT(runner.frame()->trace(refOf(project, "K1.A1.i")) != nullptr);	// the frame has it at once
			for (const Stimulus& stimulus : latchStimuli(project))
				runner.post(stimulus);
			runner.runUntil(0.2, [&project](const Frame& frame) { return flagOf(frame, project, "K1.output"); });
			TEST_ASSERT(runner.wait(kTimeout));
			runner.runUntil(0.6);
			TEST_ASSERT(runner.wait(kTimeout));
			runner.singleStep();
			TEST_ASSERT(runner.wait(kTimeout));
			TEST_COMPARE_F(runner.frame()->time, 0.601, 1e-9);
			recorded.push_back(tracesText(*runner.frame()));
		}
		TEST_ASSERT(recorded[0].find("0.026 true") != std::string::npos);
		TEST_ASSERT(recorded[0] == recorded[1]);
	}

	// CircuitSimCli's run of stardelta.stim.json with --signals and --trace writes the golden CSV (every change).
	TEST_FUNCTION(starDeltaCsvGolden)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TraceTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		CliOptions options;
		options.project = kStarDeltaProject;
		options.stimuli = kStarDeltaStimuli;
		options.watch = kTraceSignals.split(QLatin1Char(','));
		options.trace = dir.filePath(QStringLiteral("stardelta-trace.csv"));
		QString output;
		QTextStream out(&output);
		TEST_COMPARE(runCli(options, out), 0);
		TEST_ASSERT_M(output.contains(QStringLiteral("trace 7 signals ")), output.toStdString());
		QFile written(options.trace);
		QFile golden(traceGoldenPath());
		TEST_ASSERT(written.open(QIODevice::ReadOnly) && golden.open(QIODevice::ReadOnly));
		const QByteArray actual = written.readAll();
		TEST_ASSERT_M(actual == golden.readAll(), actual.toStdString());
		TEST_ASSERT(actual.startsWith("time,K1.output,K2.output,K3.output,T1.output,M1.on,M1.mode,M1.speed\r\n0,false,false,false,false,false,"));
	}

	// The trace commands on the latch: query.trace windows, trace.add / remove / list, trace.exportCsv sampled, and the
	// refusals.
	TEST_FUNCTION(traceCommands)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TraceTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("query.trace"), context, { { "signal", "K1.output" } })), QString("command.disabled"));
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		const CommandResult added = registry.run(QStringLiteral("trace.add"), context, { { "signal", "h1.x1" } });
		TEST_ASSERT(added.ok);
		TEST_COMPARE(added.data.toString(), QString("H1.X1"));
		TEST_ASSERT(registry.run(QStringLiteral("trace.add"), context, { { "signal", "K1.output" } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), context, { { "target", "S2.switchManual" }, { "value", true }, { "time", 0.010 } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), context, { { "target", "S2.switchManual" }, { "value", false }, { "time", 0.060 } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), context, { { "target", "S1.switchManual" }, { "value", true }, { "time", 0.400 } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), context, { { "target", "S1.switchManual" }, { "value", false }, { "time", 0.450 } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "to", 1.0 } }).ok);

		const auto points = [&](const QVariantMap& args) {
			const CommandResult result = registry.run(QStringLiteral("query.trace"), context, args);
			QStringList text;
			for (const QVariant& point : result.data.toList())
				text << QString::number(point.toMap().value("time").toDouble(), 'g', 12) + QLatin1Char(' ') + point.toMap().value("value").toString();
			return result.ok ? text.join(QStringLiteral("; ")) : QStringLiteral("error ") + firstCode(result);
		};
		const QString all = points({ { "signal", "K1.output" } });
		TEST_ASSERT_M(all.startsWith(QStringLiteral("0 false; 0.026 true; 0.")) && all.endsWith(QStringLiteral(" false")) && all.count(QLatin1Char(';')) == 2, all.toStdString());
		TEST_COMPARE(points({ { "signal", "K1.output" }, { "from", 0.02 }, { "to", 0.3 } }), QString("0 false; 0.026 true"));
		TEST_COMPARE(points({ { "signal", "K1.output" }, { "from", 0.1 }, { "to", 0.2 } }), QString("0.026 true"));	// the value at `from`
		TEST_COMPARE(points({ { "signal", "K1.output" }, { "from", 0.026 }, { "to", 0.026 } }), QString("0.026 true"));
		TEST_COMPARE(points({ { "signal", "K1.output" }, { "to", 0.01 } }), QString("0 false"));
		TEST_COMPARE(points({ { "signal", "K1.output" }, { "from", 0.3 }, { "to", 0.2 } }), QString("error command.badArgument"));
		TEST_COMPARE(points({ { "signal", "K9.output" } }), QString("error notation.unknownName"));
		TEST_COMPARE(points({ { "signal", "H1.X2" } }), QString("error query.noValue"));	// a potential that was not added
		const QString potential = points({ { "signal", "H1.X1" }, { "from", 0.1 }, { "to", 0.1 } });
		TEST_ASSERT_M(!potential.isEmpty() && !potential.startsWith(QStringLiteral("error")) && !potential.contains(QLatin1Char(';')), potential.toStdString());

		// trace.list: the signals with a notation, then the added potential.
		const QVariantList list = registry.run(QStringLiteral("trace.list"), context).data.toList();
		TEST_ASSERT(list.size() > 5);
		const QVariantMap lastEntry = list.isEmpty() ? QVariantMap() : list.back().toMap();
		TEST_COMPARE(lastEntry.value("signal").toString(), QString("H1.X1"));
		TEST_ASSERT(lastEntry.value("added").toBool());
		bool outputListed = false;
		for (const QVariant& entry : list)
			if (entry.toMap().value("signal").toString() == QLatin1String("K1.output"))
				outputListed = entry.toMap().value("points").toInt() == 3 && !entry.toMap().value("added").toBool();
		TEST_ASSERT(outputListed);

		// trace.exportCsv every 0.1 s: the header and 11 rows (0 to 1 s).
		QTemporaryDir dir;
		const QString file = dir.filePath(QStringLiteral("latch.csv"));
		const CommandResult exported = registry.run(QStringLiteral("trace.exportCsv"), context, { { "file", file }, { "signals", "K1.output, H1.X1" }, { "step", 0.1 } });
		TEST_ASSERT(exported.ok);
		TEST_COMPARE(exported.data.toInt(), 11);
		QFile csv(file);
		TEST_ASSERT(csv.open(QIODevice::ReadOnly));
		const QList<QByteArray> lines = csv.readAll().split('\n');
		TEST_COMPARE(lines.size(), qsizetype(13));	// 12 lines, each ending in CRLF
		if (lines.size() == 13)
		{
			TEST_COMPARE(lines[0], QByteArray("time,K1.output,H1.X1\r"));
			TEST_ASSERT(lines[1].startsWith("0,false,"));
			TEST_ASSERT_M(lines[3].startsWith("0.2,true,"), lines[3].toStdString());
			TEST_ASSERT(lines[11].startsWith("1,false,"));
		}
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("trace.exportCsv"), context, { { "file", dir.filePath("x.txt") }, { "signals", "K1.output" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("trace.exportCsv"), context, { { "file", file }, { "signals", " , " } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("trace.exportCsv"), context, { { "file", file }, { "signals", "K1.output" }, { "step", 0 } })), QString("command.badArgument"));

		// trace.remove: only an added trace.
		TEST_ASSERT(registry.run(QStringLiteral("trace.remove"), context, { { "signal", "H1.X1" } }).ok);
		TEST_COMPARE(points({ { "signal", "H1.X1" } }), QString("error query.noValue"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("trace.remove"), context, { { "signal", "H1.X1" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("trace.remove"), context, { { "signal", "K1.output" } })), QString("command.badArgument"));
	}

	// An MCB (T-165) switched on, then shorted by S1: F1.tripped records the trip at the step of the short, with the
	// cause magnetic, and F1.closed opens there.
	TEST_FUNCTION(protectionTripRecorded)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using TraceTestHelpers::pointsText;

		const Project project = mcbLoop(loadOrEmpty(kLibraryPath), 10, Keys::kCurveB, 1);
		Simulation simulation(compiled(project));
		click(simulation, project, "F1.tripped");
		simulation.advance(0.05);
		post(simulation, project, "S1.13", Keys::kSwitchManual, Stimulus::Kind::SetInput, true);
		simulation.advance(Simulation::defaultStep);
		const double tripStep = simulation.time();
		TEST_ASSERT(flag(simulation, project, "F1.tripped"));
		simulation.advance(0.1);
		const std::shared_ptr<const Frame> frame = simulation.frame();
		const Trace* tripped = frame->trace(refOf(project, "F1.tripped"));
		const Trace* cause = frame->trace(refOf(project, "F1.cause"));
		TEST_ASSERT(tripped && cause);
		if (!tripped || !cause)
			return;
		TEST_COMPARE(tripped->size(), std::size_t(2));
		TEST_ASSERT_M(tripped->size() == 2 && tripped->back().value == SignalValue(true) && std::abs(tripped->back().time - tripStep) < 1e-9, pointsText(*tripped));
		TEST_ASSERT(cause->valueAt(tripStep) == std::optional<SignalValue>(SignalValue(QStringLiteral("magnetic"))));
		TEST_ASSERT(!cause->valueAt(tripStep - Simulation::defaultStep) || cause->valueAt(tripStep - Simulation::defaultStep) != std::optional<SignalValue>(SignalValue(QStringLiteral("magnetic"))));
	}
};

TEST_INSTANTIATE(TST_traces);
