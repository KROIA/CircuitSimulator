// @file TST_tunable.h
// @brief Tunable parameters and analog actions, core (T-180, D-060 Q11, D8, D-019): raising Motor3 `load` to 1.4 at
// t = 1 s raises the current at the next step and trips the motor protection switch at the time the thermal model
// predicts, and the recorder holds the higher current; a tunable Ir trips it too; a source voltage step re-solves at the
// next step; parameters that are not tunable are refused with sim.notTunable (simulation and command); adjust and set
// clamp an analog action to its range; a run replays identically from its stimulus log and from sim.saveRecording
// (frames and traces); the analog-action golden round-trips byte for byte and keeps the keys a reader before T-180
// knows; a stimulus file with the kinds parameter, analog and adjust runs through the CLI; the library's tunable flags.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_file.h"
#include "tests/TST_protection.h"
#include "tests/TST_traces.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <cmath>

namespace TunableTestHelpers
{
	using namespace CircuitSimulator;
	using namespace SimulationTestHelpers;

	const QUuid kAnalogRoot("7a180000-0000-4000-8000-000000000180");
	const QString kDim = QStringLiteral("dim");

	inline QString analogGoldenPath() { return QStringLiteral(CS_FIXTURES_DIR "/analog/analog.csim"); }
	inline QString analogStimuliPath() { return QStringLiteral(CS_FIXTURES_DIR "/analog/analog.stim.json"); }

	// DC supply G1 (24 V) at (2,10) and lamp H1 at (6,10). The lamp's copy gains the analog action `dim` (0 to 10 V in
	// 0.5 V steps, the mouse wheel and the key pair Up/Down); H1 starts at 2.5. No behaviour reads `dim`: its value is a
	// signal like any action value.
	inline Project analogProject(const Project& library)
	{
		Project project = buildCircuit(library, { { "supply", 2, 10, "G1" }, { "lamp", 6, 10, "H1" } }, { { 2, 8, 6, 8 }, { 2, 12, 6, 12 } }, kAnalogRoot);
		ActionDecl dim;
		dim.key = kDim;
		dim.type = ActionType::Analog;
		dim.minimum = 0.0;
		dim.maximum = 10.0;
		dim.step = 0.5;
		dim.unit = QStringLiteral("V");
		dim.label = { { "de", "Dimmer" }, { "en", "Dimmer" } };
		ActionSource wheel;
		wheel.kind = ActionSource::Kind::Mouse;
		ActionSource keys;
		keys.kind = ActionSource::Kind::Key;
		keys.key = QStringLiteral("Up");
		keys.keyDown = QStringLiteral("Down");
		dim.defaultBinding = { wheel, keys };
		project.definition(LibraryTestHelpers::stableId("lamp"))->actions.push_back(dim);
		Definition* root = project.definition(kAnalogRoot);
		for (const Sheet& sheet : root->sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.definition == LibraryTestHelpers::stableId("lamp"))
					root->instance(instance.id())->analogValues[kDim] = 2.5;
		return project;
	}

	inline Stimulus parameterStimulus(const Project& project, const char* part, const QString& key, double value, double time)
	{
		Stimulus stimulus;
		stimulus.time = time;
		stimulus.target = partOf(project, part);
		stimulus.action = key;
		stimulus.kind = Stimulus::Kind::SetParameter;
		stimulus.amount = value;
		return stimulus;
	}

	inline Stimulus analogStimulus(const Project& project, Stimulus::Kind kind, double amount, double time)
	{
		Stimulus stimulus;
		stimulus.time = time;
		stimulus.target = partOf(project, "H1.on");
		stimulus.action = kDim;
		stimulus.kind = kind;
		stimulus.amount = amount;
		return stimulus;
	}

	// Heat (share of (I / Ir)^2) after `seconds` at the multiple `m` from `heat` (D-060 Q1, exact per step).
	inline double heated(double heat, double m, double seconds, double timeConstant)
	{
		return m * m + (heat - m * m) * std::exp(-seconds / timeConstant);
	}

	// Seconds from `heat` at the multiple `m` to the trip level 1.13^2.
	inline double secondsToTrip(double heat, double m, double timeConstant)
	{
		const double level = ProtectionTestHelpers::kTripRatio * ProtectionTestHelpers::kTripRatio;
		return -timeConstant * std::log((m * m - level) / (m * m - heat));
	}

	inline int events(const Frame& frame, const char* code)
	{
		return count(frame, LogEntry::Kind::Event, code);
	}

	// The registry runs the stimulus file entries as CliRun does: `parameter` through sim.setParameter, the others
	// through sim.input.
	inline bool replayEntry(const CommandRegistry& registry, CommandContext& context, QVariantMap entry)
	{
		const bool parameter = entry.value(QStringLiteral("kind")).toString() == QLatin1String("parameter");
		if (parameter)
			entry.remove(QStringLiteral("kind"));
		return registry.run(parameter ? QStringLiteral("sim.setParameter") : QStringLiteral("sim.input"), context, entry).ok;
	}
}

class TST_tunable : public UnitTest::Test
{
	TEST_CLASS(TST_tunable)
public:
	TST_tunable()
		: Test("TST_tunable")
	{
		ADD_TEST(TST_tunable::motorLoadTripsMps);
		ADD_TEST(TST_tunable::currentSettingTrips);
		ADD_TEST(TST_tunable::sourceVoltageStep);
		ADD_TEST(TST_tunable::notTunableRefused);
		ADD_TEST(TST_tunable::analogClampsToRange);
		ADD_TEST(TST_tunable::analogCommands);
		ADD_TEST(TST_tunable::recordingReplays);
		ADD_TEST(TST_tunable::analogGolden);
		ADD_TEST(TST_tunable::cliStimulusKinds);
		ADD_TEST(TST_tunable::libraryTunableFlags);
	}

private:
	// Motor at load 1 behind Q1 (Ir = 2.2 A = In); load 1.4 from t = 1 s: the next frame shows 1.4 x In, the recorder
	// has the step, and Q1 trips thermally when the heat from its state at 1 s reaches 1.13^2 at m = 1.4 (about 253 s
	// later). The stimulus log replays the run identically.
	TEST_FUNCTION(motorLoadTripsMps)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace TunableTestHelpers;

		const Project project = mpsCircuit(loadOrEmpty(kLibraryPath), 2.2);
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		Simulation simulation(model, 0.5);
		click(simulation, project, "Q1.tripped", 0.5);	// on from the step at 0; t = 1
		TEST_COMPARE_F(simulation.time(), 1.0, 1e-12);
		TEST_ASSERT(flag(simulation, project, "Q1.closed"));
		TEST_COMPARE_F(number(simulation, project, "M1.current"), 2.2, 0.01);
		const int solves = simulation.solveCount();
		simulation.post(parameterStimulus(project, "M1.on", Keys::kLoadFactor, 1.4, 1.0));
		simulation.advance(0.5);
		TEST_COMPARE_F(number(simulation, project, "M1.current"), 1.4 * 2.2, 0.01);
		TEST_COMPARE_F(number(simulation, project, "Q1.current"), 1.4 * 2.2, 0.01);
		TEST_ASSERT(simulation.solveCount() > solves);	// the parameter marked the engine dirty
		TEST_COMPARE(int(simulation.stimulusLog().size()), 3);
		TEST_ASSERT(simulation.stimulusLog().back().kind == Stimulus::Kind::SetParameter && simulation.stimulusLog().back().amount == 1.4);

		// The recorder holds the effect: M1.current 2.2 A up to the frame at 1 s, 3.08 A from 1.5 s.
		const Trace* current = simulation.frame()->trace(refOf(project, "M1.current"));
		TEST_ASSERT(current != nullptr);
		const std::optional<LiteralValue> before = current->valueAt(1.0);
		const std::optional<LiteralValue> after = current->valueAt(1.5);
		TEST_ASSERT(before && after && std::holds_alternative<double>(*before) && std::holds_alternative<double>(*after));
		TEST_COMPARE_F(std::get<double>(*before), 2.2, 0.01);
		TEST_COMPARE_F(std::get<double>(*after), 3.08, 0.01);

		// Heat at 1 s: 1 s at m = 1 from cold; then m = 1.4.
		const double heat = heated(0, 1.0, 1.0, kMpsTimeConstant);
		const double expected = 1.0 + secondsToTrip(heat, 1.4, kMpsTimeConstant);
		TEST_COMPARE_F(expected, 1.0 + 252.9, 0.5);
		const double tripped = runUntilTripped(simulation, project, "Q1.tripped", 7200, 0.5);
		TEST_ASSERT_M(tripped >= expected && tripped <= expected + 0.5, std::to_string(tripped) + " expected " + std::to_string(expected));
		TEST_COMPARE(cause(simulation, project, "Q1.cause"), QString("thermal"));

		// Replay: the log on a new simulation gives the same frame and the same traces.
		Simulation replay(model, 0.5);
		for (const Stimulus& stimulus : simulation.stimulusLog())
			replay.post(stimulus);
		replay.advance(simulation.time());
		TEST_ASSERT(dump(*replay.frame()) == dump(*simulation.frame()));
		TEST_ASSERT(TraceTestHelpers::tracesText(*replay.frame()) == TraceTestHelpers::tracesText(*simulation.frame()));
	}

	// The current setting Ir of the motor protection switch is a dial: 2.2 A -> 1.6 A at 1 s trips at m = 1.375.
	TEST_FUNCTION(currentSettingTrips)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProtectionTestHelpers;
		using namespace TunableTestHelpers;

		const Project project = mpsCircuit(loadOrEmpty(kLibraryPath), 2.2);
		Simulation simulation(compiled(project), 0.5);
		click(simulation, project, "Q1.tripped", 0.5);
		simulation.post(parameterStimulus(project, "Q1.tripped", Keys::kCurrentSetting, 1.6, 1.0));
		const double heat = heated(0, 1.0, 1.0, kMpsTimeConstant);	// the heat keeps its value; only Ir changes
		const double expected = 1.0 + secondsToTrip(heat, 2.2 / 1.6, kMpsTimeConstant);
		const double tripped = runUntilTripped(simulation, project, "Q1.tripped", 7200, 0.5);
		TEST_ASSERT_M(tripped >= expected && tripped <= expected + 0.5, std::to_string(tripped) + " expected " + std::to_string(expected));
		TEST_COMPARE(events(*simulation.frame(), "sim.notTunable"), 0);
	}

	// Source voltage 24 V -> 12 V at 10 ms: the frame at 10 ms still shows 24 V, the next one 12 V (one more solve).
	TEST_FUNCTION(sourceVoltageStep)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TunableTestHelpers;

		const Project project = analogProject(loadOrEmpty(kLibraryPath));
		Simulation simulation(compiled(project));
		simulation.advance(0.010);
		TEST_COMPARE_F(number(simulation, project, "H1.X1"), 24.0, 1e-9);
		const int solves = simulation.solveCount();
		simulation.post(parameterStimulus(project, "G1.tripped", Keys::kVoltage, 12.0, 0.010));
		simulation.advance(0.001);
		TEST_COMPARE_F(number(simulation, project, "H1.X1"), 12.0, 1e-9);
		TEST_COMPARE(simulation.solveCount(), solves + 1);
		simulation.advance(0.010);
		TEST_COMPARE(simulation.solveCount(), solves + 1);	// nothing changed since
		TEST_COMPARE_F(number(simulation, project, "H1.X1"), 12.0, 1e-9);
	}

	// A parameter that is not declared tunable (G1 shortCircuitLimit), or that the part does not have, is not applied
	// and not logged; the runtime log has sim.notTunable at the part. The command refuses before posting.
	TEST_FUNCTION(notTunableRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TunableTestHelpers;
		using namespace CommandTestHelpers;

		const Project project = analogProject(loadOrEmpty(kLibraryPath));
		Simulation simulation(compiled(project));
		simulation.post(parameterStimulus(project, "G1.tripped", Keys::kShortCircuitLimit, 1.0, 0));
		simulation.post(parameterStimulus(project, "H1.on", Keys::kVoltage, 1.0, 0));
		simulation.advance(0.002);
		TEST_ASSERT(simulation.stimulusLog().empty());
		TEST_COMPARE(events(*simulation.frame(), "sim.notTunable"), 2);
		const Diagnostic& refused = simulation.frame()->log[0].diagnostic;
		TEST_ASSERT(refused.severity == Diagnostic::Severity::Warning && refused.source == Diagnostic::Source::Runtime);
		TEST_ASSERT(refused.arguments == QStringList{ Keys::kShortCircuitLimit });
		TEST_ASSERT(refused.locations.size() == 1 && refused.locations.front().element == partOf(project, "G1.tripped").back());
		TEST_COMPARE_F(number(simulation, project, "H1.X1"), 24.0, 1e-9);

		QTemporaryDir dir;
		const QString path = dir.filePath(QStringLiteral("analog.csim"));
		Diagnostic error;
		TEST_ASSERT(dir.isValid() && saveProject(path, project, error, false));
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", path } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		const auto setParameter = [&](const QString& target, const QString& key, const QVariant& value) {
			return firstCode(registry.run(QStringLiteral("sim.setParameter"), context, { { "target", target }, { "key", key }, { "value", value } }));
		};
		TEST_COMPARE(setParameter("G1", "shortCircuitLimit", 10.0), QString("sim.notTunable"));
		TEST_COMPARE(setParameter("G1", "bogus", 10.0), QString("notation.unknownName"));
		TEST_COMPARE(setParameter("Z9", "voltage", 10.0), QString("notation.unknownName"));
		TEST_COMPARE(setParameter("G1", "voltage", 0.0), QString("command.badArgument"));	// below the minimum 0.1 V
		TEST_COMPARE(setParameter("-g1", "voltage", 12.0), QString());
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.002 } }).ok);
		TEST_COMPARE_F(registry.run(QStringLiteral("query.signal"), context, { { "signal", "H1.X1" } }).data.toDouble(), 12.0, 1e-9);
		TEST_COMPARE(int(context.runner->stimulusLog().size()), 1);
	}

	// The analog action starts at the instance's value (2.5) and stays within 0..10: adjust by steps of 0.5, set, and
	// both clamped. Boolean kinds on it and analog kinds on a boolean action are not applied.
	TEST_FUNCTION(analogClampsToRange)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TunableTestHelpers;

		const Project project = analogProject(loadOrEmpty(kLibraryPath));
		const std::shared_ptr<const RuntimeModel> model = compiled(project);
		TEST_ASSERT(model != nullptr);
		const RuntimeModel::Component& lamp = model->components[std::size_t(model->component(partOf(project, "H1.on")))];
		TEST_ASSERT(lamp.analog.count(kDim) == 1);
		TEST_COMPARE_F(lamp.analog.at(kDim).initial, 2.5, 0);
		TEST_COMPARE_F(lamp.analog.at(kDim).range.step, 0.5, 0);
		Simulation simulation(model);
		simulation.advance(0.001);
		TEST_COMPARE_F(number(simulation, project, "H1.dim"), 2.5, 0);
		const auto apply = [&](Stimulus::Kind kind, double amount) {
			simulation.post(analogStimulus(project, kind, amount, simulation.time()));
			simulation.advance(0.001);
			return number(simulation, project, "H1.dim");
		};
		TEST_COMPARE_F(apply(Stimulus::Kind::Adjust, 3), 4.0, 1e-12);
		TEST_COMPARE_F(apply(Stimulus::Kind::Adjust, -1), 3.5, 1e-12);
		TEST_COMPARE_F(apply(Stimulus::Kind::Adjust, 100), 10.0, 0);
		TEST_COMPARE_F(apply(Stimulus::Kind::Adjust, -1000), 0.0, 0);
		TEST_COMPARE_F(apply(Stimulus::Kind::SetAnalog, 7.25), 7.25, 0);
		TEST_COMPARE_F(apply(Stimulus::Kind::SetAnalog, 20), 10.0, 0);
		TEST_COMPARE_F(apply(Stimulus::Kind::SetAnalog, -5), 0.0, 0);
		TEST_COMPARE(int(simulation.stimulusLog().size()), 7);
		// Wrong kinds are not applied and not logged.
		TEST_COMPARE_F(apply(Stimulus::Kind::ToggleInput, 0), 0.0, 0);
		Stimulus onBoolean = analogStimulus(project, Stimulus::Kind::SetAnalog, 1, simulation.time());
		onBoolean.target = partOf(project, "G1.tripped");
		onBoolean.action = Keys::kReset;
		simulation.post(onBoolean);
		simulation.advance(0.001);
		TEST_ASSERT(!flag(simulation, project, "G1.reset"));
		TEST_COMPARE(int(simulation.stimulusLog().size()), 7);

		// An instance value outside the range starts clamped; no instance value starts at the minimum.
		Project outside = project;
		Definition* root = outside.definition(kAnalogRoot);
		root->instance(partOf(outside, "H1.on").back())->analogValues[kDim] = 50;
		TEST_COMPARE_F(compiled(outside)->components[std::size_t(model->component(partOf(project, "H1.on")))].analog.at(kDim).initial, 10.0, 0);
		root->instance(partOf(outside, "H1.on").back())->analogValues.clear();
		TEST_COMPARE_F(compiled(outside)->components[std::size_t(model->component(partOf(project, "H1.on")))].analog.at(kDim).initial, 0.0, 0);
	}

	// sim.input kinds analog and adjust on the analog action; set or toggle on it and analog on a boolean action are
	// command.badArgument (kind); missing value or steps command.missingArgument.
	TEST_FUNCTION(analogCommands)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", TunableTestHelpers::analogGoldenPath() } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		const auto input = [&](const QVariantMap& args) { return firstCode(registry.run(QStringLiteral("sim.input"), context, args)); };
		const auto dim = [&]() { return registry.run(QStringLiteral("query.signal"), context, { { "signal", "H1.dim" } }).data.toDouble(); };
		TEST_COMPARE(input({ { "target", "H1.dim" }, { "kind", "adjust" }, { "steps", 2 } }), QString());
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.001 } }).ok);
		TEST_COMPARE_F(dim(), 3.5, 1e-12);
		TEST_COMPARE(input({ { "target", "h1.DIM" }, { "kind", "analog" }, { "value", 8 } }), QString());
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.001 } }).ok);
		TEST_COMPARE_F(dim(), 8.0, 0);
		TEST_COMPARE(input({ { "target", "H1.dim" }, { "kind", "set" }, { "value", true } }), QString("command.badArgument"));
		TEST_COMPARE(input({ { "target", "H1.dim" }, { "kind", "toggle" } }), QString("command.badArgument"));
		TEST_COMPARE(input({ { "target", "G1.reset" }, { "kind", "analog" }, { "value", 1 } }), QString("command.badArgument"));
		TEST_COMPARE(input({ { "target", "H1.dim" }, { "kind", "analog" }, { "value", true } }), QString("command.badArgument"));
		TEST_COMPARE(input({ { "target", "H1.dim" }, { "kind", "analog" } }), QString("command.missingArgument"));
		TEST_COMPARE(input({ { "target", "H1.dim" }, { "kind", "adjust" } }), QString("command.missingArgument"));
		TEST_COMPARE(input({ { "target", "H1.dim" }, { "kind", "wiggle" } }), QString("command.badArgument"));
		TEST_COMPARE(input({ { "target", "H1.on" }, { "kind", "analog" }, { "value", 1 } }), QString("sim.notAnAction"));
	}

	// A run with all three new kinds saved by sim.saveRecording and replayed from that file gives the same frame and
	// traces; the file has the kinds parameter (target G1, key voltage), analog and adjust.
	TEST_FUNCTION(recordingReplays)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TunableTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString saved = dir.filePath(QStringLiteral("recording.stim.json"));
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext first;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), first, { { "path", analogGoldenPath() } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), first).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.setParameter"), first, { { "target", "G1" }, { "key", "voltage" }, { "value", 12.0 }, { "time", 0.1 } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), first, { { "target", "H1.dim" }, { "kind", "analog" }, { "value", 4.0 }, { "time", 0.2 } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), first, { { "target", "H1.dim" }, { "kind", "adjust" }, { "steps", -3 }, { "time", 0.3 } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), first, { { "target", "G1.reset" }, { "value", true }, { "time", 0.35 } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), first, { { "to", 0.5 } }).ok);
		const CommandResult written = registry.run(QStringLiteral("sim.saveRecording"), first, { { "path", saved } });
		TEST_ASSERT(written.ok);
		TEST_COMPARE(written.data.toInt(), 4);

		QFile file(saved);
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		const QJsonArray entries = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("stimuli")).toArray();
		TEST_COMPARE(int(entries.size()), 4);
		const QJsonObject parameter = entries[0].toObject();
		TEST_COMPARE(parameter.value(QStringLiteral("kind")).toString(), QString("parameter"));
		TEST_COMPARE(parameter.value(QStringLiteral("target")).toString(), QString("G1"));
		TEST_COMPARE(parameter.value(QStringLiteral("key")).toString(), QString("voltage"));
		TEST_COMPARE_F(parameter.value(QStringLiteral("value")).toDouble(), 12.0, 0);
		TEST_COMPARE(entries[1].toObject().value(QStringLiteral("kind")).toString(), QString("analog"));
		TEST_COMPARE(entries[2].toObject().value(QStringLiteral("kind")).toString(), QString("adjust"));
		TEST_COMPARE_F(entries[2].toObject().value(QStringLiteral("steps")).toDouble(), -3.0, 0);

		CommandContext second;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), second, { { "path", analogGoldenPath() } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), second).ok);
		for (const QJsonValue& entry : entries)
			TEST_ASSERT(replayEntry(registry, second, entry.toObject().toVariantMap()));
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), second, { { "to", 0.5 } }).ok);
		const std::shared_ptr<const Frame> original = first.runner->frame();
		const std::shared_ptr<const Frame> replayed = second.runner->frame();
		TEST_ASSERT(dump(*replayed) == dump(*original));
		TEST_ASSERT(TraceTestHelpers::tracesText(*replayed) == TraceTestHelpers::tracesText(*original));
		TEST_ASSERT(first.runner->stimulusLog() == second.runner->stimulusLog());
		TEST_COMPARE_F(registry.run(QStringLiteral("query.signal"), second, { { "signal", "H1.dim" } }).data.toDouble(), 2.5, 1e-12);
	}

	// The golden of an analog action: written byte for byte from the model, read back to the same model. A reader before
	// T-180 loads it: its sources keep the kinds mouse and key, and the new keys sit beside the keys it reads (it keeps
	// them as unknown keys, T-022).
	TEST_FUNCTION(analogGolden)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TunableTestHelpers;

		const Project project = analogProject(loadOrEmpty(kLibraryPath));
		const QByteArray written = FileTestHelpers::withCurrentVersion(writeProject(project));
		QFile golden(analogGoldenPath());
		TEST_ASSERT(golden.open(QIODevice::ReadOnly));
		const QByteArray expected = FileTestHelpers::withCurrentVersion(golden.readAll());	// I-055: "writtenBy" ignored
		TEST_ASSERT_M(written == expected, FileTestHelpers::firstDifference(written, expected));

		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, read, error), LibraryTestHelpers::describe(error));
		TEST_ASSERT(writeProject(read) == expected);
		const Definition* lamp = read.definition(LibraryTestHelpers::stableId("lamp"));
		TEST_ASSERT(lamp != nullptr && !lamp->actions.empty());
		const ActionDecl& dim = lamp->actions.back();
		TEST_ASSERT(dim.key == kDim && dim.type == ActionType::Analog && dim.minimum == 0.0 && dim.maximum == 10.0 && dim.step == 0.5 && dim.unit == "V");
		TEST_ASSERT(dim.extra.isEmpty() && dim.defaultBinding.size() == 2 && dim.defaultBinding[1].keyDown == "Down" && dim.defaultBinding[1].extra.isEmpty());
		TEST_ASSERT(*lamp == *project.definition(LibraryTestHelpers::stableId("lamp")));
		TEST_ASSERT(*read.definition(kAnalogRoot) == *project.definition(kAnalogRoot));

		// What a reader before T-180 sees: every action object still has its old keys, every source an old kind.
		const QJsonArray definitions = QJsonDocument::fromJson(expected).object().value(QStringLiteral("definitions")).toArray();
		int analogActions = 0;
		int analogInstances = 0;
		for (const QJsonValue& definition : definitions)
		{
			for (const QJsonValue& action : definition.toObject().value(QStringLiteral("actions")).toArray())
			{
				const QJsonObject object = action.toObject();
				for (const char* key : { "key", "default", "required", "exposure", "label" })
					TEST_ASSERT(object.contains(QLatin1String(key)));
				for (const QJsonValue& source : object.value(QStringLiteral("default")).toArray())
					TEST_ASSERT(QStringList({ "mouse", "key", "device" }).contains(source.toObject().value(QStringLiteral("kind")).toString()));
				analogActions += object.value(QStringLiteral("type")).toString() == QLatin1String("analog") ? 1 : 0;
			}
			for (const QJsonValue& sheet : definition.toObject().value(QStringLiteral("sheets")).toArray())
				for (const QJsonValue& instance : sheet.toObject().value(QStringLiteral("instances")).toArray())
					analogInstances += instance.toObject().contains(QStringLiteral("analog")) ? 1 : 0;
		}
		TEST_COMPARE(analogActions, 1);
		TEST_COMPARE(analogInstances, 1);
		TEST_ASSERT(expected.contains("\"keyDown\": \"Down\"") && expected.contains("\"step\": 0.5") && expected.contains("\"type\": \"analog\""));
	}

	// The stimulus file with the kinds parameter, analog and adjust through the CLI: every expectation passes.
	TEST_FUNCTION(cliStimulusKinds)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		CliOptions options;
		options.project = TunableTestHelpers::analogGoldenPath();
		options.stimuli = TunableTestHelpers::analogStimuliPath();
		options.watch = { QStringLiteral("H1.dim"), QStringLiteral("H1.X1") };
		int exitCode = -1;
		const QString output = cliOutput(options, exitCode);
		TEST_ASSERT_M(exitCode == 0 && output.endsWith(QStringLiteral("result pass\n")) && !output.contains(QStringLiteral("FAIL")), output.toStdString());
		TEST_COMPARE(int(output.count(QStringLiteral(": pass"))), 7);
		TEST_ASSERT_M(output.contains(QStringLiteral("signal H1.dim 0\n")) && output.contains(QStringLiteral("signal H1.X1 12\n")), output.toStdString());
	}

	// Tunable in the library: the source voltages, the motor load, Ir of the motor protection switch and of the overload
	// relay. Not tunable: the rated current of MCB and fuse, I delta n of the RCD (fixed by the device).
	TEST_FUNCTION(libraryTunableFlags)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const auto tunable = [&](const char* part, const QString& key) {
			const Definition* definition = library.definition(stableId(part));
			for (const ParameterDecl& decl : definition ? definition->parameters : std::vector<ParameterDecl>())
				if (decl.key == key)
					return decl.tunable ? 1 : 0;
			return -1;
		};
		for (const char* source : { "supply", "grid1", "grid3" })
			TEST_COMPARE(tunable(source, Keys::kVoltage), 1);
		for (const char* motor : { "motor3", "motor3yd" })
			TEST_COMPARE(tunable(motor, Keys::kLoadFactor), 1);
		for (const char* setting : { "mps3", "olr3" })
			TEST_COMPARE(tunable(setting, Keys::kCurrentSetting), 1);
		TEST_COMPARE(tunable("mcb1", Keys::kRatedCurrent), 0);
		TEST_COMPARE(tunable("fuse1", Keys::kRatedCurrent), 0);
		TEST_COMPARE(tunable("rcd2", Keys::kResidualCurrent), 0);
		TEST_COMPARE(tunable("motor3", Keys::kRatedCurrent), 0);
		TEST_COMPARE(tunable("resistor", Keys::kResistance), 1);	// T-175
		TEST_COMPARE(tunable("inductor", Keys::kInductance), 1);
		TEST_COMPARE(tunable("capacitor", Keys::kCapacitance), 1);
		TEST_COMPARE(tunable("potentiometer", Keys::kResistance), 0);
		TEST_COMPARE(tunable("multimeter", Keys::kMode), 1);	// T-178
		for (const QString& key : { Keys::kRatedVoltage, Keys::kRatedCurrent, Keys::kEfficiency })	// T-179
			TEST_COMPARE(tunable("psu", key), 1);
		TEST_COMPARE(tunable("psu", Keys::kInputVoltage), 0);
		int count = 0;
		for (const auto& [id, definition] : library.definitions())
		{
			CS_UNUSED(id);
			for (const ParameterDecl& decl : definition.parameters)
				count += decl.tunable ? 1 : 0;
		}
		TEST_COMPARE(count, 66);	// 16 (signal source voltage and dcVoltage: T-219) and Ir of the 23 setting-range variants of the motor protection switch (I-040) and of the 27 of the overload relay (I-049)
	}
};

TEST_INSTANTIATE(TST_tunable);
