// @file MachineBehaviours.cpp
// @brief Machine and load behaviours (02 section 1): Load (lamp, horn, DC / 1~ motor) and Motor3.
#include "BehaviourSupport.h"
#include <array>

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		const QString kMotorOverload = QStringLiteral("runtime.motorOverload");

		// An impedance of magnitude `ohm` at the power factor `cosPhi` (inductive, T-175, D-060 Q7) between two terminals:
		// |Z| in the DC pass, |Z| at the angle acos(cos phi) in the AC pass. At cos phi 1 (or outside 0..1) it is the plain
		// resistance, as before T-175.
		int stampAtPowerFactor(ElectricalNetwork& net, int a, int b, double ohm, double cosPhi)
		{
			if (!(cosPhi > 0 && cosPhi < 1))
				return net.resistance(a, b, ohm);
			return net.impedance(a, b, ohm, std::polar(ohm, std::acos(cosPhi)));
		}

		// Lamp, DC / 1~ motor: on from 0.7 x rated voltage; above 1.25 x it warns (overvoltage), as the web app.
		// |Z| = rated voltage^2 / power; `cosPhi` (T-175, default 1: lamps and horns stay resistive) gives a 1~ motor its
		// angle in the AC pass, so |I| is unchanged and the current lags the voltage by acos(cos phi); DC sees |Z|.
		class Load : public BehaviourOf<Load>, public ElectricalPart
		{
		public:
			static constexpr double onThreshold = 0.7;

			explicit Load(const RuntimeModel::Component& component)
				: m_rated(number(component, Keys::kRatedVoltage, 0))
				, m_power(number(component, Keys::kPower, 0))
				, m_cosPhi(number(component, Keys::kCosPhi, 1))
			{}

			void stamp(ElectricalNetwork& net) override
			{
				stampAtPowerFactor(net, 0, 1, ratedResistance(m_rated, m_power), m_cosPhi);
			}

			void update(StepContext& ctx) override
			{
				const double volts = voltage(ctx, 0, 1);
				const bool on = volts >= onThreshold * m_rated;
				ctx.setSignal(Keys::kOn, on);
				ctx.setSignal(Keys::kWarning, overvoltage(ctx, on, volts, m_rated));
			}

		private:
			double m_rated;
			double m_power;
			double m_cosPhi;
		};

		// Three-phase motor, three windings, as the web app:
		//   motor 3~ (U V W PE): windings U-V, V-W, W-U (delta inside);
		//   motor 3~ Y/D (U1 V1 W1 U2 V2 W2 PE): windings U1-U2, V1-V2, W1-W2, star or delta by the wiring.
		// Winding impedance (D-060 Q2): from the rated data, |Z| = ratedVoltage / (ratedCurrent / sqrt 3) / max(load, 0.3)
		// (ratedVoltage and ratedCurrent in delta; 0.3 is the idle floor), so in delta at rated voltage and load 1 it draws
		// ratedCurrent and in star a third of it. Without `ratedCurrent` (definitions before T-165) the windings are
		// `windingResistance`. With rated data the winding is |Z| at the angle acos(cosPhi) in the AC pass (T-175, D-060
		// Q7; |Z| in DC), so the current magnitudes stay and lag the winding voltage by phi. starVoltage and ratedPower are
		// nameplate data.
		// The supply is judged by the line-to-line voltages at the line terminals (U V W, U1 V1 W1), whatever the
		// winding connection: one is live above 150 V and at least 3/4 of the largest. An open line leaves its
		// terminal between the other two (half the line voltage), so the motor is off with a phase-missing warning
		// (I-002). On with all three live; one or two live is the warning. `speed` is +1 / -1 by the phase sequence
		// (0 when off); `mode` is star below 3/4 of the rated voltage per winding (300 V at 400 V), else delta (Y/D
		// motor only, empty otherwise). `current` is the largest line current (A, RMS): at the terminals for U V W; for
		// Y/D the largest winding current, times sqrt 3 in delta (balanced supply). Above 1.05 x ratedCurrent it raises
		// runtime.motorOverload.
		class Motor3 : public BehaviourOf<Motor3>, public ElectricalPart
		{
		public:
			static constexpr double liveVoltage = 150;
			static constexpr double balance = 0.75;
			static constexpr double idleLoad = 0.3;		// smallest load share for the impedance
			static constexpr double overload = 1.05;	// x ratedCurrent

			explicit Motor3(const RuntimeModel::Component& component)
				: m_sixTerminals(component.pins.size() >= 7)
				, m_ratedVoltage(number(component, Keys::kRatedVoltage, 400))
				, m_ratedCurrent(number(component, Keys::kRatedCurrent, 0))
				, m_resistance(m_ratedCurrent > 0 ? loadedResistance(number(component, Keys::kLoadFactor, 1)) : number(component, Keys::kWindingResistance, 320))
				, m_cosPhi(m_ratedCurrent > 0 ? number(component, Keys::kCosPhi, 1) : 1)
			{}

			// `load` is tunable (T-180) on a motor with rated data: the next solve stamps the new winding impedance.
			bool setParameter(const QString& key, const LiteralValue& value) override
			{
				const double* share = std::get_if<double>(&value);
				if (key != Keys::kLoadFactor || !share || m_ratedCurrent <= 0)
					return false;
				m_resistance = loadedResistance(*share);
				return true;
			}

			void stamp(ElectricalNetwork& net) override
			{
				const auto pairs = windings();
				for (std::size_t w = 0; w < pairs.size(); ++w)
					m_elements[w] = stampAtPowerFactor(net, pairs[w].first, pairs[w].second, m_resistance, m_cosPhi);
			}

			void update(StepContext& ctx) override
			{
				NetworkSolver::Complex line[3];
				double largest = 0;
				for (int k = 0; k < 3; ++k)
				{
					line[k] = ctx.potential(k).ac - ctx.potential((k + 1) % 3).ac;
					largest = std::max(largest, std::abs(line[k]));
				}
				int live = 0;
				for (const NetworkSolver::Complex& voltage : line)
					live += std::abs(voltage) > liveVoltage && std::abs(voltage) >= balance * largest ? 1 : 0;
				const bool on = live == 3;
				const double cross = line[0].imag() * line[1].real() - line[0].real() * line[1].imag();
				const double direction = cross < 0 ? -1.0 : 1.0;
				const bool phaseMissing = live > 0 && live < 3;
				double winding = 0;	// mean winding voltage
				for (const auto& [a, b] : windings())
					winding += std::abs(ctx.potential(a).ac - ctx.potential(b).ac) / 3;
				const bool delta = winding >= balance * m_ratedVoltage;
				const double amps = lineCurrent(ctx, delta);
				ctx.setSignal(Keys::kOn, on);
				ctx.setSignal(Keys::kSpeed, on ? direction : 0.0);
				ctx.setSignal(Keys::kMode, on && m_sixTerminals ? (delta ? Keys::kDelta : Keys::kStar) : QString());
				ctx.setSignal(Keys::kWarning, phaseMissing);
				ctx.setSignal(Keys::kCurrent, amps);
				if (phaseMissing)
					ctx.raise(kPhaseMissing, { QString::number(live) });
				else
					ctx.clear(kPhaseMissing);
				if (m_ratedCurrent > 0 && amps > overload * m_ratedCurrent)
					ctx.raise(kMotorOverload, { QString::number(std::round(amps * 10) / 10), QString::number(m_ratedCurrent) });
				else
					ctx.clear(kMotorOverload);
			}

		private:
			// Winding |Z| at a load share (rated data only): ratedVoltage x sqrt 3 / ratedCurrent / max(load, idleLoad).
			double loadedResistance(double load) const
			{
				return std::max(m_ratedVoltage * std::sqrt(3.0) / m_ratedCurrent / std::max(load, idleLoad), ElectricalNetwork::minimumResistance);
			}

			std::array<std::pair<int, int>, 3> windings() const
			{
				if (m_sixTerminals)
					return { { { 0, 3 }, { 1, 4 }, { 2, 5 } } };
				return { { { 0, 1 }, { 1, 2 }, { 2, 0 } } };
			}

			// The largest line current: U V W from the winding currents at each terminal (into U-V minus out of W-U);
			// Y/D the largest winding current, sqrt 3 times that in delta.
			double lineCurrent(const StepContext& ctx, bool delta) const
			{
				double largest = 0;
				for (int k = 0; k < 3; ++k)
				{
					NetworkSolver::Value amps = ctx.current(m_elements[std::size_t(k)]);
					if (!m_sixTerminals)
					{
						const NetworkSolver::Value back = ctx.current(m_elements[std::size_t((k + 2) % 3)]);
						amps.dc -= back.dc;
						amps.ac -= back.ac;
					}
					largest = std::max(largest, effective(amps));
				}
				return m_sixTerminals && delta ? largest * std::sqrt(3.0) : largest;
			}

			bool m_sixTerminals;
			double m_ratedVoltage;	// V, delta
			double m_ratedCurrent;	// A, delta line current; 0 without rated data
			double m_resistance;	// winding |Z|
			double m_cosPhi;		// 1 without rated data
			std::array<int, 3> m_elements = { -1, -1, -1 };	// winding elements of the last stamp
		};
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createLoad(const RuntimeModel::Component& component)
	{
		return std::make_unique<Load>(component);
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createMotor3(const RuntimeModel::Component& component)
	{
		return std::make_unique<Motor3>(component);
	}
}
