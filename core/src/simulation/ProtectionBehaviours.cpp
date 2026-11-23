// @file ProtectionBehaviours.cpp
// @brief Protective devices (D-058, D-060 Q1; 03 section 7): the thermal and the magnetic release and the Protection
// behaviour, kinds mcb (miniature circuit breaker) and mps (motor protection switch).
#include "BehaviourSupport.h"
#include <vector>

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		const QString kProtectionTripped = QStringLiteral("runtime.protectionTripped");

		// The thermal release of one pole (D-060 Q1): a first-order heat state theta with theta' = ((I / Ir)^2 - theta) / tau,
		// integrated exactly over a step (the current is constant within it), so the trip time does not depend on the step.
		// It trips at theta >= k^2, k = tripRatio (1.13, the conventional tripping current): from cold, m x Ir trips after
		// t = -tau ln(1 - k^2 / m^2); at or below k x Ir it never trips. It cools with the same tau.
		class ThermalTrip
		{
		public:
			ThermalTrip(double timeConstant, double tripRatio)
				: m_timeConstant(std::max(timeConstant, kEpsilon))
				, m_level(tripRatio * tripRatio)
			{}

			// One step of `dt` s carrying `multiple` x the setting; true when the heat reached the trip level.
			bool advance(double multiple, double dt)
			{
				const double target = multiple * multiple;
				m_heat = target + (m_heat - target) * std::exp(-dt / m_timeConstant);
				return m_heat >= m_level;
			}

			// The heat as a share of the trip level (1 trips).
			double share() const { return m_heat / m_level; }

		private:
			double m_timeConstant;
			double m_level;
			double m_heat = 0;	// in (I / Ir)^2; 0 is cold
		};

		// The magnetic (instantaneous) release: trips within the step in which a pole carries `multiple` x the setting
		// or more.
		class MagneticTrip
		{
		public:
			explicit MagneticTrip(double multiple)
				: m_multiple(multiple)
			{}

			bool exceeded(double multiple) const { return multiple >= m_multiple; }

		private:
			double m_multiple;
		};

		// A current or setting in amperes for a message: one decimal, no trailing zero.
		QString amperes(double value)
		{
			return QString::number(std::round(value * 10) / 10);
		}

		// Protective switching device (D-058), pins pairwise, one pole per pair (line side first). Kinds:
		//   mcb  miniature circuit breaker: rated current In (`ratedCurrent`), curve B (magnetic 5 x In) or C (10 x In),
		//        thermal time constant `timeConstant` (156 s: 2 x In trips after about 60 s);
		//   mps  motor protection switch: current setting Ir (`currentSetting`), trip class `tripClass` (tau = 24 s per
		//        class unit: class 10 trips 7.2 x Ir after about 6 s), magnetic trip at `magneticTrip` x Ir (13).
		// Each pole has its own thermal release (`tripRatio` x the setting, 1.13); all poles share the magnetic one.
		// A closed pole is an ideal connection; its current is the connection's derived current (D-053). It starts open
		// (rest position). A rising `switchManual` switches it on or off; switching on is refused while a pole is hot
		// (heat above 0.9 x the trip level), and it is trip-free: switched on into a fault it trips again. A trip opens
		// all poles, sets `tripped` and `cause` (thermal or magnetic) until the next switch-on and logs
		// runtime.protectionTripped. A magnetic trip opens in the step the fault current appears, so a source breaker
		// (10 ms) never counts it to the end. It drives its device with `closed`, so linked aux contacts follow.
		class Protection : public Behaviour, public ElectricalPart
		{
		public:
			static constexpr double classTimeConstant = 24;	// s per trip class unit: class 10 has tau = 240 s
			static constexpr double switchOnLimit = 0.9;	// share of the trip level above which switching on is refused

			explicit Protection(const RuntimeModel::Component& component)
				: m_poles(int(component.pins.size() / 2))
				, m_motorProtection(text(component, Keys::kKind, Keys::kMcb) == Keys::kMps)
				, m_setting(std::max(m_motorProtection ? number(component, Keys::kCurrentSetting, 1) : number(component, Keys::kRatedCurrent, 10), kEpsilon))
				, m_magnetic(m_motorProtection ? number(component, Keys::kMagneticTrip, 13)
											   : (text(component, Keys::kCurve, Keys::kCurveB) == Keys::kCurveC ? 10 : 5))
				, m_elements(std::size_t(m_poles), -1)
			{
				const double timeConstant = m_motorProtection ? classTimeConstant * number(component, Keys::kTripClass, 10)
															  : number(component, Keys::kTimeConstant, 156);
				m_thermal.assign(std::size_t(m_poles), ThermalTrip(timeConstant, number(component, Keys::kTripRatio, 1.13)));
			}

			void applyActions(StepContext& ctx) override
			{
				const bool pressed = ctx.action(Keys::kSwitchManual);
				if (pressed && !m_pressed)
				{
					if (m_closed)
					{
						m_closed = false;
						ctx.markDirty();
					}
					else if (!hot())
					{
						m_closed = true;
						m_tripped = false;
						m_cause.clear();
						ctx.markDirty();
					}
				}
				m_pressed = pressed;
			}

			void stamp(ElectricalNetwork& net) override
			{
				for (int pole = 0; pole < m_poles; ++pole)
					m_elements[std::size_t(pole)] = m_closed ? net.connection(2 * pole, 2 * pole + 1) : -1;
			}

			void update(StepContext& ctx) override
			{
				double largest = 0;
				bool thermalTrip = false;
				bool magneticTrip = false;
				for (std::size_t pole = 0; pole < m_elements.size(); ++pole)
				{
					const double amps = m_closed ? effective(ctx.current(m_elements[pole])) : 0.0;
					const double multiple = amps / m_setting;
					thermalTrip = m_thermal[pole].advance(multiple, ctx.dt()) || thermalTrip;
					magneticTrip = magneticTrip || m_magnetic.exceeded(multiple);
					largest = std::max(largest, amps);
				}
				if (m_closed && (thermalTrip || magneticTrip))
				{
					m_closed = false;
					m_tripped = true;
					m_cause = magneticTrip ? Keys::kMagnetic : Keys::kThermal;
					ctx.markDirty();
					ctx.report(kProtectionTripped, { m_cause, amperes(largest), amperes(m_setting) });
				}
				double heat = 0;
				for (const ThermalTrip& thermal : m_thermal)
					heat = std::max(heat, thermal.share());
				ctx.setSignal(Keys::kClosed, m_closed);
				ctx.setSignal(Keys::kTripped, m_tripped);
				ctx.setSignal(Keys::kCause, m_cause);
				ctx.setSignal(Keys::kThermal, std::min(heat, 1.0));
				ctx.setSignal(Keys::kCurrent, largest);
			}

		private:
			bool hot() const
			{
				for (const ThermalTrip& thermal : m_thermal)
					if (thermal.share() > switchOnLimit)
						return true;
				return false;
			}

			int m_poles;
			bool m_motorProtection;
			double m_setting;	// A: In (mcb) or Ir (mps)
			MagneticTrip m_magnetic;
			std::vector<ThermalTrip> m_thermal;	// per pole
			std::vector<int> m_elements;		// per pole: its connection of the last stamp; -1 while open
			bool m_closed = false;
			bool m_tripped = false;
			QString m_cause;					// of the last trip; empty after a switch-on
			bool m_pressed = false;				// switchManual of the last step
		};
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createProtection(const RuntimeModel::Component& component)
	{
		return std::make_unique<Protection>(component);
	}
}
