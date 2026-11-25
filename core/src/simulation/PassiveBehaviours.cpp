// @file PassiveBehaviours.cpp
// @brief Passive components (T-175, D-060 Q7): resistor, inductor, capacitor, potentiometer and rheostat, linear
// impedances in the quasi-static engine (no transients: energising is instant).
#include "BehaviourSupport.h"
#include <limits>

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		// Passive part, by `kind`:
		//   resistor (1-2):      `resistance`, the same in DC and AC;
		//   inductor (1-2):      its series `resistance` in DC, resistance + j omega `inductance` in AC;
		//   capacitor (1-2):     open in DC, 1 / (j omega `capacitance`) in AC;
		//   potentiometer:       `resistance` from pin 1 to pin 3 with the wiper at pin 2; the analog action `position`
		//                        (its range, e.g. 0..100 %) moves the wiper from pin 1 (minimum) to pin 3 (maximum):
		//                        1-2 is share x resistance, 2-3 the rest. With two pins it is a rheostat: 1-2 is
		//                        share x resistance.
		// omega = 2 pi f, f the model's frequency (ElectricalNetwork::frequency()). Every resistance has the floor
		// ElectricalNetwork::minimumResistance, so a wiper at its end or a zero value stays finite. `resistance`,
		// `inductance` and `capacitance` take a new value while running when the part declares them tunable (D8).
		class Passive : public BehaviourOf<Passive>, public ElectricalPart
		{
		public:
			explicit Passive(const RuntimeModel::Component& component)
				: m_kind(text(component, Keys::kKind, Keys::kResistor))
				, m_resistance(number(component, Keys::kResistance, 0))
				, m_inductance(number(component, Keys::kInductance, 0))
				, m_capacitance(number(component, Keys::kCapacitance, 0))
				, m_rheostat(component.pins.size() < 3)
			{
				const auto wiper = component.analog.find(Keys::kPosition);
				if (wiper != component.analog.end())
				{
					m_range = wiper->second.range;
					m_position = wiper->second.initial;
				}
			}

			void applyActions(StepContext& ctx) override
			{
				if (m_kind != Keys::kPotentiometer)
					return;
				const double position = ctx.analog(Keys::kPosition);
				if (position != m_position)
				{
					m_position = position;
					ctx.markDirty();
				}
			}

			bool setParameter(const QString& key, const LiteralValue& value) override
			{
				const double* number = std::get_if<double>(&value);
				if (!number)
					return false;
				if (key == Keys::kResistance)
					m_resistance = *number;
				else if (key == Keys::kInductance && m_kind == Keys::kInductor)
					m_inductance = *number;
				else if (key == Keys::kCapacitance && m_kind == Keys::kCapacitor)
					m_capacitance = *number;
				else
					return false;
				return true;
			}

			void stamp(ElectricalNetwork& net) override
			{
				const double omega = 2 * kPi * net.frequency();
				if (m_kind == Keys::kInductor)
				{
					const double ohm = floored(m_resistance);
					net.impedance(0, 1, ohm, NetworkSolver::Complex(ohm, omega * m_inductance));
				}
				else if (m_kind == Keys::kCapacitor)
				{
					const double susceptance = omega * m_capacitance;
					const NetworkSolver::Complex ac = susceptance > 0 ? NetworkSolver::Complex(0, -1 / susceptance)
																		: NetworkSolver::Complex(std::numeric_limits<double>::infinity());
					net.impedance(0, 1, std::numeric_limits<double>::infinity(), ac);
				}
				else if (m_kind == Keys::kPotentiometer)
				{
					const double span = m_range.maximum - m_range.minimum;
					const double share = span > 0 ? std::clamp((m_position - m_range.minimum) / span, 0.0, 1.0) : 0.0;
					net.resistance(0, 1, floored(share * m_resistance));
					if (!m_rheostat)
						net.resistance(1, 2, floored((1 - share) * m_resistance));
				}
				else
					net.resistance(0, 1, floored(m_resistance));
			}

			void update(StepContext&) override {}

		private:
			static double floored(double ohm)
			{
				return std::max(ohm, ElectricalNetwork::minimumResistance);
			}

			QString m_kind;
			double m_resistance;
			double m_inductance;
			double m_capacitance;
			bool m_rheostat;
			AnalogRange m_range;
			double m_position = 0;
		};
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createPassive(const RuntimeModel::Component& component)
	{
		return std::make_unique<Passive>(component);
	}
}
