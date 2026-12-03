// @file TST_scopeable.h
// @brief scopeable() (T-231, D-071): the Scope shows logic and boolean signals only. Per kind: a part's boolean and
// choice signals, a boolean action and a device command yes; its analog signals (current, speed, progress, thermal,
// an instrument's value) and an analog action no; the potential of an electrical pin, a pin current and a measurement
// no; a logic pin (bit and int) yes; a display's value yes; a ref that names nothing no.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "simulation/Behaviour.h"

namespace ScopeableTestHelpers
{
	using namespace CircuitSimulator;

	inline Project load(const QString& path)
	{
		Project project;
		Diagnostic error;
		loadProject(path, project, error);
		return project;
	}
}

class TST_scopeable : public UnitTest::Test
{
	TEST_CLASS(TST_scopeable)
public:
	TST_scopeable()
		: Test("TST_scopeable")
	{
		ADD_TEST(TST_scopeable::perKind);
		ADD_TEST(TST_scopeable::analogBehaviourSignals);
	}

private:
	TEST_FUNCTION(perKind)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ScopeableTestHelpers;

		struct Case
		{
			QString project;
			const char* text;
			SignalRef::Kind kind;
			bool expected;
		};
		const QString starDelta = QStringLiteral(":/examples/stardelta-doc.csim");
		const QString measurement = QStringLiteral(":/examples/measurement.csim");
		const QString analog = QStringLiteral(CS_FIXTURES_DIR "/analog/analog.csim");
		const QString counter = QStringLiteral(":/examples/logic-counter.csim");
		const Case cases[] = {
			{ starDelta, "Q1.output", SignalRef::Kind::Signal, true },		// boolean signal
			{ starDelta, "Q0.tripped", SignalRef::Kind::Signal, true },
			{ starDelta, "M1.mode", SignalRef::Kind::Signal, true },		// choice
			{ starDelta, "M1.current", SignalRef::Kind::Signal, false },	// analog signals
			{ starDelta, "M1.speed", SignalRef::Kind::Signal, false },
			{ starDelta, "K1.progress", SignalRef::Kind::Signal, false },
			{ starDelta, "Q0.thermal", SignalRef::Kind::Signal, false },
			{ starDelta, "S1.switchManual", SignalRef::Kind::Signal, true },	// boolean action
			{ starDelta, "Q1.actuated", SignalRef::Kind::Command, true },	// command
			{ starDelta, "M1.U1", SignalRef::Kind::Potential, false },		// 230/400 V AC potential
			{ starDelta, "M1.U1.i", SignalRef::Kind::Current, false },
			{ starDelta, "M1.p", SignalRef::Kind::Measure, false },
			{ measurement, "P1.value", SignalRef::Kind::Signal, false },	// an instrument's reading
			{ measurement, "P1.unit", SignalRef::Kind::Signal, true },
			{ measurement, "M1.pf", SignalRef::Kind::Measure, false },
			{ analog, "H1.dim", SignalRef::Kind::Signal, false },			// analog action
			{ analog, "H1.on", SignalRef::Kind::Signal, true },
			{ counter, "K3.CV", SignalRef::Kind::Potential, true },			// logic pin, int
			{ counter, "K3.Q", SignalRef::Kind::Potential, true },			// logic pin, bit
		};
		for (const Case& item : cases)
		{
			const Project project = load(item.project);
			const SignalLookup lookup = signalFromText(project, project.root, QString::fromLatin1(item.text));
			TEST_ASSERT_M(lookup.ok(), item.text);
			if (!lookup.ok())
				continue;
			TEST_ASSERT_M(lookup.ref.kind == item.kind, item.text);
			TEST_ASSERT_M(scopeable(project, project.root, lookup.ref) == item.expected, item.text);
		}

		// A display's value (a logic value as text) is shown; a ref that names nothing is not.
		const Project logic = load(counter);
		const Definition* root = logic.definition(logic.root);
		TEST_ASSERT(root != nullptr);
		if (!root)
			return;
		int displays = 0;
		for (const Sheet& sheet : root->sheets())
			for (const Instance& instance : sheet.instances())
			{
				const Definition* part = logic.definitionOf(instance);
				if (!part || part->behaviour != Keys::kDisplay)
					continue;
				++displays;
				SignalRef ref;
				ref.instance = instance.id();
				ref.name = Keys::kValue;
				TEST_ASSERT(scopeable(logic, logic.root, ref));
			}
		TEST_ASSERT(displays >= 1);
		SignalRef nothing;
		nothing.instance = 999999;
		nothing.name = Keys::kOn;
		TEST_ASSERT(!scopeable(logic, logic.root, nothing));
		nothing.kind = SignalRef::Kind::Command;
		nothing.device = 999999;
		TEST_ASSERT(!scopeable(logic, logic.root, nothing));
		TEST_ASSERT(!scopeable(logic, QUuid(), SignalRef()));
	}

	TEST_FUNCTION(analogBehaviourSignals)
	{
		TEST_START;
		using namespace CircuitSimulator;

		TEST_ASSERT(behaviourSignalAnalog(Keys::kMotor3, Keys::kCurrent));
		TEST_ASSERT(behaviourSignalAnalog(Keys::kMotor3, QStringLiteral("CURRENT")));	// case-insensitive
		TEST_ASSERT(!behaviourSignalAnalog(Keys::kMotor3, Keys::kMode));
		TEST_ASSERT(behaviourSignalAnalog(Keys::kInstrument, Keys::kValue));
		TEST_ASSERT(!behaviourSignalAnalog(Keys::kDisplay, Keys::kValue));
		TEST_ASSERT(!behaviourSignalAnalog(Keys::kSelector, Keys::kPosition));
		TEST_ASSERT(behaviourSignalAnalog(Keys::kPowerSupply, Keys::kLoadFactor));
		TEST_ASSERT(!behaviourSignalAnalog(QStringLiteral("noSuchBehaviour"), Keys::kOn));
		// Every analog name is one of the behaviour's signals.
		for (const QString& behaviour : implementedBehaviours())
		{
			const QStringList* declared = behaviourSignals(behaviour);
			for (const QString& name : { Keys::kProgress, Keys::kSpeed, Keys::kCurrent, Keys::kThermal, Keys::kResidual, Keys::kLoadFactor, Keys::kValue })
				if (behaviourSignalAnalog(behaviour, name))
					TEST_ASSERT_M(declared && declared->contains(name), (behaviour + QLatin1Char('.') + name).toStdString());
		}
	}
};

TEST_INSTANTIATE(TST_scopeable);
