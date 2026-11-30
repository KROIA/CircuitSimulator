// @file BehaviourSupport.h
// @brief Shared helpers of the behaviour files (internal to the core, not installed): parameter readers, the voltage
// across two pins, the overvoltage condition, the rated resistance, the source breaker (D3) and the factories of the
// behaviours that live outside Behaviours.cpp. Thresholds and constants follow the web app's step().
#pragma once

#include "simulation/Behaviour.h"
#include "model/Keys.h"
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace BehaviourSupport
	{
		inline const double kPi = std::acos(-1.0);
		constexpr double kEpsilon = 1e-9;	// s, for comparing accumulated step times with delays
		inline const QString kLabelL1 = QStringLiteral("L1");
		inline const QString kLabelL2 = QStringLiteral("L2");
		inline const QString kLabelL3 = QStringLiteral("L3");
		inline const QString kLabelN = QStringLiteral("N");
		inline const QString kLabelPE = QStringLiteral("PE");
		inline const QString kLabelM = QStringLiteral("M");
		inline const QString kOvervoltage = QStringLiteral("runtime.overvoltage");
		inline const QString kPhaseMissing = QStringLiteral("runtime.phaseMissing");
		constexpr double kOvervoltageThreshold = 1.25;	// x rated voltage (web app)

		inline double number(const RuntimeModel::Component& component, const QString& key, double fallback)
		{
			const auto it = component.parameters.find(key);
			const double* value = it == component.parameters.end() ? nullptr : std::get_if<double>(&it->second);
			return value ? *value : fallback;
		}

		inline bool flag(const RuntimeModel::Component& component, const QString& key, bool fallback)
		{
			const auto it = component.parameters.find(key);
			const bool* value = it == component.parameters.end() ? nullptr : std::get_if<bool>(&it->second);
			return value ? *value : fallback;
		}

		inline QString text(const RuntimeModel::Component& component, const QString& key, const QString& fallback)
		{
			const auto it = component.parameters.find(key);
			const QString* value = it == component.parameters.end() ? nullptr : std::get_if<QString>(&it->second);
			return value ? *value : fallback;
		}

		// RMS voltage between two pins.
		inline double voltage(const StepContext& ctx, int a, int b)
		{
			NetworkSolver::Value across = ctx.potential(a);
			const NetworkSolver::Value other = ctx.potential(b);
			across.dc -= other.dc;
			across.ac -= other.ac;
			return effective(across);
		}

		// The overvoltage condition of a load or coil (web app: on and above 1.25 x rated voltage).
		inline bool overvoltage(StepContext& ctx, bool on, double volts, double rated)
		{
			const bool over = on && volts > kOvervoltageThreshold * rated;
			if (over)
				ctx.raise(kOvervoltage, { QString::number(std::round(volts)), QString::number(rated) });
			else
				ctx.clear(kOvervoltage);
			return over;
		}

		// A resistance of rated voltage^2 / power between pins 0 and 1 (lamp, DC motor, coil).
		inline double ratedResistance(double rated, double power)
		{
			return std::max(rated * rated / power, ElectricalNetwork::minimumResistance);
		}

		// Over-current protection of a source or a transformer secondary (D3): a current above `shortCircuitLimit` for
		// `tripDelay` trips it; it stays off until a rising `reset`. Owners remove their sources while tripped.
		class Breaker
		{
		public:
			static constexpr double defaultTripDelay = 0.010;	// s (03 section 7)

			explicit Breaker(const RuntimeModel::Component& component)
				: m_limit(number(component, Keys::kShortCircuitLimit, 50))
				, m_tripDelay(number(component, Keys::kTripDelay, defaultTripDelay))
			{}

			bool tripped() const { return m_tripped; }

			void applyReset(StepContext& ctx)
			{
				const bool reset = ctx.action(Keys::kReset);
				if (reset && !m_reset && m_tripped)
				{
					m_tripped = false;
					m_overCurrentTime = 0;
					ctx.clearShortCircuit();
					ctx.markDirty();
				}
				m_reset = reset;
			}

			// `current`: the largest current of the owner this step.
			void check(StepContext& ctx, double current)
			{
				if (!m_tripped && current > m_limit)
				{
					m_overCurrentTime += ctx.dt();
					if (m_overCurrentTime >= m_tripDelay - kEpsilon)
					{
						m_tripped = true;
						ctx.reportShortCircuit(current, m_limit);
						ctx.markDirty();
					}
				}
				else
					m_overCurrentTime = 0;
				ctx.setSignal(Keys::kTripped, m_tripped);
			}

		private:
			double m_limit;
			double m_tripDelay;
			bool m_tripped = false;
			bool m_reset = false;
			double m_overCurrentTime = 0;
		};

		// Factories of the behaviours outside Behaviours.cpp, for its behaviour table.
		std::unique_ptr<Behaviour> createLoad(const RuntimeModel::Component& component);	// MachineBehaviours.cpp
		std::unique_ptr<Behaviour> createMotor3(const RuntimeModel::Component& component);	// MachineBehaviours.cpp
		std::unique_ptr<Behaviour> createProtection(const RuntimeModel::Component& component);	// ProtectionBehaviours.cpp
		std::unique_ptr<Behaviour> createPassive(const RuntimeModel::Component& component);	// PassiveBehaviours.cpp
		std::unique_ptr<Behaviour> createInstrument(const RuntimeModel::Component& component);	// InstrumentBehaviours.cpp
		std::unique_ptr<Behaviour> createPowerSupply(const RuntimeModel::Component& component);	// SupplyBehaviours.cpp
		std::unique_ptr<Behaviour> createGate(const RuntimeModel::Component& component);	// LogicBehaviours.cpp
		std::unique_ptr<Behaviour> createClock(const RuntimeModel::Component& component);	// LogicBehaviours.cpp
		std::unique_ptr<Behaviour> createConstant(const RuntimeModel::Component& component);	// LogicBehaviours.cpp
		std::unique_ptr<Behaviour> createLogicSwitch(const RuntimeModel::Component& component);	// LogicBehaviours.cpp
		std::unique_ptr<Behaviour> createIndicator(const RuntimeModel::Component& component);	// LogicBehaviours.cpp
		std::unique_ptr<Behaviour> createDisplay(const RuntimeModel::Component& component);	// LogicBehaviours.cpp
		std::unique_ptr<Behaviour> createBridge(const RuntimeModel::Component& component);	// BridgeBehaviours.cpp
		std::unique_ptr<Behaviour> createTimer(const RuntimeModel::Component& component);	// LogicBlockBehaviours.cpp
		std::unique_ptr<Behaviour> createCounter(const RuntimeModel::Component& component);	// LogicBlockBehaviours.cpp
		std::unique_ptr<Behaviour> createFlipFlop(const RuntimeModel::Component& component);	// LogicBlockBehaviours.cpp
		std::unique_ptr<Behaviour> createEdge(const RuntimeModel::Component& component);	// LogicBlockBehaviours.cpp
		std::unique_ptr<Behaviour> createCompare(const RuntimeModel::Component& component);	// LogicBlockBehaviours.cpp
		std::unique_ptr<Behaviour> createArithmetic(const RuntimeModel::Component& component);	// LogicBlockBehaviours.cpp
		std::unique_ptr<Behaviour> createConvert(const RuntimeModel::Component& component);	// LogicBlockBehaviours.cpp
	}
}
