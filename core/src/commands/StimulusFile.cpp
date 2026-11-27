// @file StimulusFile.cpp
// @brief readStimulusFile (shared by the CLI's stim run and sim.replay) and the replay checks (T-204).
#include "commands/StimulusFile.h"
#include "TestCommands.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kTimeEpsilon = 1e-9;	// s
	}

	QString readStimulusFile(const QString& path, StimulusFile& file, bool* unreadable)
	{
		if (unreadable)
			*unreadable = false;
		QFile input(path);
		if (!input.open(QIODevice::ReadOnly))
		{
			if (unreadable)
				*unreadable = true;
			return input.errorString();
		}
		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(input.readAll(), &parseError);
		if (!document.isObject())
			return parseError.error != QJsonParseError::NoError ? parseError.errorString() : QStringLiteral("/");
		const QJsonObject root = document.object();
		const QJsonArray stimulusList = root.value(QStringLiteral("stimuli")).toArray();
		for (int i = 0; i < stimulusList.size(); ++i)
		{
			if (!stimulusList[i].isObject())
				return QStringLiteral("/stimuli/%1").arg(i);
			file.stimuli.push_back(stimulusList[i].toObject().toVariantMap());	// sim.input checks the fields
		}
		const QJsonArray expectationList = root.value(QStringLiteral("expectations")).toArray();
		for (int i = 0; i < expectationList.size(); ++i)
		{
			const QJsonObject entry = expectationList[i].toObject();
			StimulusExpectation expectation;
			const std::optional<SignalValue> value = toSignalValue(entry.value(QStringLiteral("value")).toVariant());
			if (!entry.value(QStringLiteral("time")).isDouble() || !entry.value(QStringLiteral("signal")).isString() || !value)
				return QStringLiteral("/expectations/%1").arg(i);
			expectation.time = entry.value(QStringLiteral("time")).toDouble();
			expectation.signal = entry.value(QStringLiteral("signal")).toString();
			expectation.value = *value;
			expectation.tolerance = entry.value(QStringLiteral("tolerance")).toDouble(0.0);
			file.expectations.push_back(expectation);
		}
		std::stable_sort(file.expectations.begin(), file.expectations.end(),
						 [](const StimulusExpectation& a, const StimulusExpectation& b) { return a.time < b.time; });
		return {};
	}

	int ReplayState::done(double time) const
	{
		// A stimulus at t is applied by the step that starts at t, so a frame later than t shows it.
		const auto applied = std::lower_bound(stimulusTimes.begin(), stimulusTimes.end(), time - kTimeEpsilon);
		return int(applied - stimulusTimes.begin()) + int(results.size());
	}

	int ReplayState::passed() const
	{
		return int(std::count_if(results.begin(), results.end(), [](const TestResult& result) { return result.pass; }));
	}

	int checkReplay(CommandContext& context)
	{
		if (!context.replay || !context.runner)
			return 0;
		ReplayState& replay = *context.replay;
		const std::shared_ptr<const Frame> frame = context.runner->frame();
		if (!frame)
			return 0;
		int checked = 0;
		while (replay.results.size() < replay.expectations.size())
		{
			const ReplayState::Expectation& entry = replay.expectations[replay.results.size()];
			if (frame->time + kTimeEpsilon < entry.checkTime)
				break;
			std::optional<SignalValue> actual;
			if (entry.found)
			{
				if (const Trace* trace = frame->trace(entry.ref))
					actual = trace->valueAt(entry.checkTime);
				else if (std::abs(frame->time - entry.checkTime) < kTimeEpsilon)
					actual = frame->value(entry.ref);
			}
			TestResult result;
			result.kind = TestResult::Kind::Expect;
			result.time = entry.expected.time;
			result.signal = entry.expected.signal;
			result.expected = valueText(entry.expected.value);
			result.maxPoints = 1.0;
			result.pass = signalMatches(actual, entry.expected.value, entry.expected.tolerance);
			result.points = result.pass ? result.maxPoints : 0.0;
			if (!result.pass)
				result.actual = actual ? valueText(*actual) : QStringLiteral("nothing");
			result.locations = testLocations(context, entry.expected.signal);
			replay.results.push_back(std::move(result));
			++checked;
		}
		return checked;
	}

	Diagnostic replayDiagnostic(const TestResult& result)
	{
		if (!result.pass)
			return result.diagnostic();
		Diagnostic passed;
		passed.severity = Diagnostic::Severity::Info;
		passed.source = Diagnostic::Source::Test;
		passed.code = QStringLiteral("test.passed");
		passed.arguments = QStringList{ result.description() };
		passed.locations = result.locations;
		passed.time = result.time;
		return passed;
	}
}
