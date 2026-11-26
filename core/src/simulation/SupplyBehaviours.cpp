// @file SupplyBehaviours.cpp
// @brief The behavioural power supply (T-179, A2, D-060 Q10): an AC input drawing the output power over the efficiency
// and a DC output with constant-current limiting. Not a nonlinear element of the electrical engine (A2): the behaviour
// sets a linear source and a linear input resistance from a solution; the output limit settles in the same step (I-046).
#include "BehaviourSupport.h"
#include <limits>

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		const QString kSupplyOverload = QStringLiteral("runtime.supplyOverload");

		// Power supply, pins L N PE (input) and L+ M (output):
		//   on:      the input voltage L-N (RMS) is at least pullInThreshold x inputVoltage (0.85); it switches off below
		//            dropOutThreshold x inputVoltage (0.75). The definition drives its device with `on`, so a linked
		//            contact signals "DC OK" one step later.
		//   output:  while on, a voltage source L+ to M; M is tied to the reference and labelled M (as the DC supply).
		//            Its value is ratedVoltage, or less when the load would draw more than ratedCurrent: from a
		//            solution the load is R = value / current, and the value is min(ratedVoltage, ratedCurrent x R)
		//            (constant-current limiting). settle() does this right after each solve of the step, so the engine
		//            re-solves before any part reads the solution: for a linear load no update ever sees more than
		//            ratedCurrent, not even in the step a short appears (I-046), and the limit releases in the step the
		//            load goes back. A short through ideal connections is the fault resistance of the solver (0.1 ohm),
		//            so the output then holds ratedCurrent at 0.5 V. While it limits, runtime.supplyOverload (the
		//            current the load would draw at ratedVoltage, ratedCurrent) is active, its arguments following the
		//            load.
		//   input:   a resistance L-N drawing P / efficiency, P the output power the next solve will have
		//            (value^2 / R), R = U^2 efficiency / P with U the last input voltage; idle (P = 0) it is 10 Mohm.
		// The network is marked dirty only when on/off, the output value or the input resistance changes.
		// Signals: `on`, `current` (output A), `load` (current / ratedCurrent, 0..1).
		class PowerSupply : public BehaviourOf<PowerSupply>, public ElectricalPart
		{
		public:
			static constexpr double kIdleResistance = ElectricalNetwork::anchorResistance;
			static constexpr double kChange = 1e-6;		// relative change of the output value or input resistance that re-solves
			static constexpr double kNoCurrent = 1e-9;	// A

			explicit PowerSupply(const RuntimeModel::Component& component)
				: m_inputVoltage(number(component, Keys::kInputVoltage, 230))
				, m_ratedVoltage(number(component, Keys::kRatedVoltage, 24))
				, m_ratedCurrent(number(component, Keys::kRatedCurrent, 5))
				, m_efficiency(number(component, Keys::kEfficiency, 0.9))
				, m_onThreshold(number(component, Keys::kPullInThreshold, 0.85))
				, m_offThreshold(number(component, Keys::kDropOutThreshold, 0.75))
				, m_value(m_ratedVoltage)
			{}

			// ratedVoltage, ratedCurrent and efficiency are tunable: the output value follows at once for a new rated
			// voltage (limited by the last load), otherwise at the next update.
			bool setParameter(const QString& key, const LiteralValue& value) override
			{
				const double* number = std::get_if<double>(&value);
				if (!number)
					return false;
				if (key == Keys::kRatedVoltage)
				{
					m_ratedVoltage = *number;
					m_value = limited();
				}
				else if (key == Keys::kRatedCurrent)
				{
					m_ratedCurrent = *number;
					m_value = limited();
				}
				else if (key == Keys::kEfficiency)
				{
					m_efficiency = *number;
					m_inputOhm = inputResistance();
				}
				else
					return false;
				return true;
			}

			void stamp(ElectricalNetwork& net) override
			{
				net.resistance(0, 1, m_inputOhm);
				m_output = m_on ? net.voltageSource(3, 4, m_value) : -1;
				net.tie(4);
				net.label(4, kLabelM);
			}

			// The limit for the load of this solve; a new output value (and the input resistance for it) re-solves
			// in this step.
			void settle(StepContext& ctx) override
			{
				if (!m_on || m_output < 0)
					return;
				const double current = std::abs(ctx.current(m_output).dc);
				m_loadOhm = current > kNoCurrent ? m_value / current : std::numeric_limits<double>::infinity();
				const double value = limited();
				if (!changed(value, m_value))
					return;
				m_value = value;
				m_inputOhm = inputResistance();
				ctx.markDirty();
			}

			void update(StepContext& ctx) override
			{
				m_inputVolts = voltage(ctx, 0, 1);
				const double current = m_output >= 0 ? std::abs(ctx.current(m_output).dc) : 0;
				m_loadOhm = current > kNoCurrent ? m_value / current : std::numeric_limits<double>::infinity();

				const bool on = m_on ? m_inputVolts >= m_offThreshold * m_inputVoltage : m_inputVolts >= m_onThreshold * m_inputVoltage;
				if (on != m_on)
				{
					m_on = on;
					m_loadOhm = std::numeric_limits<double>::infinity();	// the load is learnt from the first solve
					ctx.markDirty();
				}
				const double value = limited();
				if (changed(value, m_value))
				{
					m_value = value;
					ctx.markDirty();
				}
				const double ohm = inputResistance();
				if (changed(ohm, m_inputOhm))
				{
					m_inputOhm = ohm;
					ctx.markDirty();
				}

				const bool overload = m_on && m_value < m_ratedVoltage * (1 - kChange);
				if (overload)
				{
					const QStringList arguments = { QString::number(m_ratedVoltage / m_loadOhm, 'f', 2), QString::number(m_ratedCurrent) };
					ctx.raise(kSupplyOverload, arguments);
					ctx.setArguments(kSupplyOverload, arguments);	// while active: the numbers follow the load
				}
				else
					ctx.clear(kSupplyOverload);
				ctx.setSignal(Keys::kOn, m_on);
				ctx.setSignal(Keys::kCurrent, current);
				ctx.setSignal(Keys::kLoadFactor, m_ratedCurrent > 0 ? std::min(current / m_ratedCurrent, 1.0) : 0.0);
			}

		private:
			static bool changed(double next, double last)
			{
				return std::abs(next - last) > kChange * std::max(std::abs(last), 1e-3);
			}

			// The output value for the last load: rated voltage, or less where the load would draw over the rated current.
			double limited() const
			{
				const double limit = std::isfinite(m_loadOhm) ? m_ratedCurrent * m_loadOhm : m_ratedVoltage;
				return std::max(std::min(m_ratedVoltage, limit), 0.0);
			}

			// The input resistance for the output power of the next solve (value^2 / load) over the efficiency.
			double inputResistance() const
			{
				const double power = m_on && std::isfinite(m_loadOhm) && m_loadOhm > 0 ? m_value * m_value / m_loadOhm : 0;
				if (power <= 0 || m_efficiency <= 0 || m_inputVolts <= 0)
					return kIdleResistance;
				return std::clamp(m_inputVolts * m_inputVolts * m_efficiency / power, ElectricalNetwork::minimumResistance, kIdleResistance);
			}

			double m_inputVoltage;
			double m_ratedVoltage;
			double m_ratedCurrent;
			double m_efficiency;
			double m_onThreshold;
			double m_offThreshold;
			double m_value;									// V of the output source
			double m_inputOhm = kIdleResistance;
			double m_inputVolts = 0;						// RMS L-N of the last solve
			double m_loadOhm = std::numeric_limits<double>::infinity();	// output value / current of the last solve
			bool m_on = false;
			int m_output = -1;								// the output source of the last stamp, -1 while off
		};
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createPowerSupply(const RuntimeModel::Component& component)
	{
		return std::make_unique<PowerSupply>(component);
	}
}
