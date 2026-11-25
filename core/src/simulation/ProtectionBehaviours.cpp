// @file ProtectionBehaviours.cpp
// @brief Protective devices (D-058, D-060 Q1/Q3; 03 section 7): the thermal and the magnetic release and the Protection
// behaviour, kinds mcb (miniature circuit breaker), mps (motor protection switch), fuse (gG fuse link), rcd (residual
// current device) and overload (thermal overload relay).
#include "BehaviourSupport.h"
#include <limits>
#include <vector>

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		const QString kProtectionTripped = QStringLiteral("runtime.protectionTripped");
		const QString kFuseBlown = QStringLiteral("runtime.fuseBlown");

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

			// A new, cold element (a replaced fuse link).
			void cool() { m_heat = 0; }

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

		// A residual current in milliamperes for a message: whole milliamperes.
		QString milliamperes(double value)
		{
			return QString::number(std::round(value * 1000));
		}

		// Protective device (D-058), pins pairwise, one pole per pair (line side first). Kinds:
		//   mcb       miniature circuit breaker: rated current In (`ratedCurrent`), curve B (magnetic 5 x In) or C (10 x In),
		//             thermal time constant `timeConstant` (156 s: 2 x In trips after about 60 s);
		//   mps       motor protection switch: current setting Ir (`currentSetting`), trip class `tripClass` (tau = 24 s per
		//             class unit: class 10 trips 7.2 x Ir after about 6 s), magnetic trip at `magneticTrip` x Ir (13);
		//   fuse      gG fuse links (T-171): the thermal release alone with fuse constants (`ratedCurrent` In, `timeConstant`
		//             20 s, `tripRatio` 1.5). A pole whose link reaches the trip level blows: it opens alone and stays open
		//             until `replace` puts in new links (cold). 230 x In (a 0.1 ohm short on a 10 A fuse) blows within
		//             1 ms. `switchManual` removes and inserts the links (the switch-disconnector); it starts inserted;
		//   rcd       residual current device (T-171, Q3): the residual current is |sum of the signed pole currents| (line to
		//             load, N included; DC and the AC phasor); at `residualCurrent` (I delta n) or more for `tripDelay` (20 ms)
		//             it trips. No overcurrent release. `test` (held) puts the test resistance from the load side of the
		//             first pole to the line side of the last one (N): 230 V / (2 x I delta n);
		//   overload  thermal overload relay (T-171): the main poles (all pairs but the last two) always conduct and carry
		//             the thermal release (`currentSetting` Ir, `tripClass`); no magnetic release. The last two pairs are
		//             its auxiliary contacts 95-96 (NC) and 97-98 (NO): a trip opens 95-96 and closes 97-98 until `reset`,
		//             which is refused while hot. Its device follows `tripped`, so linked aux contacts switch with them.
		// Each pole has its own thermal release (`tripRatio` x the setting, 1.13); all poles share the magnetic one.
		// A closed pole is an ideal connection; its current is the connection's derived current (D-053). The switching
		// kinds (mcb, mps, rcd) start open (rest position). A rising `switchManual` switches them on or off; switching on is
		// refused while a pole is hot (heat above 0.9 x the trip level), and it is trip-free: switched on into a fault it
		// trips again. A trip opens all poles, sets `tripped` and `cause` (thermal, magnetic, residual) until the next
		// switch-on and logs runtime.protectionTripped. A magnetic trip opens in the step the fault current appears, so a
		// source breaker (10 ms) never counts it to the end. The device follows `closed` (the switch position), except
		// for the overload relay.
		class Protection : public BehaviourOf<Protection>, public ElectricalPart
		{
		public:
			static constexpr double classTimeConstant = 24;	// s per trip class unit: class 10 has tau = 240 s
			static constexpr double switchOnLimit = 0.9;	// share of the trip level above which switching on is refused
			static constexpr double testVoltage = 230;		// V the RCD test resistance is sized for
			static constexpr double testMultiple = 2;		// x I delta n the test button draws at that voltage

			enum class Kind
			{
				Mcb,
				Mps,
				Fuse,
				Rcd,
				Overload
			};

			explicit Protection(const RuntimeModel::Component& component)
				: m_kind(kindOf(text(component, Keys::kKind, Keys::kMcb)))
				, m_poles(int(component.pins.size() / 2))
				, m_mainPoles(m_kind == Kind::Overload && m_poles >= 3 ? m_poles - 2 : m_poles)
				, m_setting(std::max(usesCurrentSetting() ? number(component, Keys::kCurrentSetting, 1) : number(component, Keys::kRatedCurrent, 10), kEpsilon))
				, m_magnetic(magneticMultiple(component))
				, m_residualLimit(std::max(number(component, Keys::kResidualCurrent, 0.03), kEpsilon))
				, m_residualDelay(number(component, Keys::kTripDelay, 0.02))
				, m_elements(std::size_t(m_poles), -1)
				, m_blown(std::size_t(m_mainPoles), false)
				, m_closed(m_kind == Kind::Fuse || m_kind == Kind::Overload)
			{
				if (m_kind == Kind::Rcd)
					return;	// no overcurrent release
				const bool fuse = m_kind == Kind::Fuse;
				const double timeConstant = usesCurrentSetting() ? classTimeConstant * number(component, Keys::kTripClass, 10)
																 : number(component, Keys::kTimeConstant, fuse ? 20 : 156);
				m_thermal.assign(std::size_t(m_mainPoles), ThermalTrip(timeConstant, number(component, Keys::kTripRatio, fuse ? 1.5 : 1.13)));
			}

			// The current setting Ir of the motor protection switch and the overload relay is a dial, so it is tunable
			// (T-180); the heat keeps its share of the trip level, the next step compares with the new Ir. The rated
			// current of an MCB or fuse and the I delta n of an RCD are fixed by the device: not tunable.
			bool setParameter(const QString& key, const LiteralValue& value) override
			{
				const double* amps = std::get_if<double>(&value);
				if (key != Keys::kCurrentSetting || !amps || !usesCurrentSetting())
					return false;
				m_setting = std::max(*amps, kEpsilon);
				return true;
			}

			void applyActions(StepContext& ctx) override
			{
				const bool pressed = ctx.action(Keys::kSwitchManual);
				const bool replace = ctx.action(Keys::kReplace);
				const bool test = ctx.action(Keys::kTest);
				const bool reset = ctx.action(Keys::kReset);
				const bool switched = pressed && !m_pressed;
				if (m_kind == Kind::Fuse)
				{
					// A click (both actions) on a blown fuse replaces it; otherwise it removes or inserts the links.
					if (replace && !m_replace && m_tripped)
						replaceLinks(ctx);
					else if (switched)
					{
						m_closed = !m_closed;
						ctx.markDirty();
					}
				}
				else if (m_kind == Kind::Overload)
				{
					if (reset && !m_reset && m_tripped && !hot())
					{
						m_tripped = false;
						m_cause.clear();
						ctx.markDirty();
					}
				}
				else if (switched)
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
				if (m_kind == Kind::Rcd && test != m_testing)
				{
					m_testing = test;
					ctx.markDirty();
				}
				m_pressed = pressed;
				m_replace = replace;
				m_reset = reset;
			}

			void stamp(ElectricalNetwork& net) override
			{
				for (int pole = 0; pole < m_poles; ++pole)
					m_elements[std::size_t(pole)] = conducts(pole) ? net.connection(2 * pole, 2 * pole + 1) : -1;
				if (m_kind == Kind::Rcd && m_testing && m_poles >= 2)
					net.resistance(1, 2 * (m_poles - 1), testVoltage / (testMultiple * m_residualLimit));
			}

			void update(StepContext& ctx) override
			{
				double largest = 0;
				double largestBlown = 0;
				bool thermalTrip = false;
				bool magneticTrip = false;
				bool blew = false;
				NetworkSolver::Value sum;
				for (std::size_t pole = 0; pole < std::size_t(m_mainPoles); ++pole)
				{
					const NetworkSolver::Value flow = ctx.current(m_elements[pole]);
					sum.dc += flow.dc;
					sum.ac += flow.ac;
					const double amps = effective(flow);
					const double multiple = amps / m_setting;
					largest = std::max(largest, amps);
					if (m_thermal.empty())
						continue;
					const bool hotEnough = m_thermal[pole].advance(multiple, ctx.dt());
					if (m_kind == Kind::Fuse)
					{
						if (hotEnough && conducts(int(pole)))
						{
							m_blown[pole] = true;
							blew = true;
							largestBlown = std::max(largestBlown, amps);
						}
						continue;
					}
					thermalTrip = hotEnough || thermalTrip;
					magneticTrip = magneticTrip || m_magnetic.exceeded(multiple);
				}
				const double residual = m_kind == Kind::Rcd ? effective(sum) : 0.0;

				if (blew)
				{
					m_tripped = true;
					m_cause = Keys::kBlown;
					ctx.markDirty();
					ctx.report(kProtectionTripped, { m_cause, amperes(largestBlown), amperes(m_setting) });
					ctx.raise(kFuseBlown, { amperes(largestBlown), amperes(m_setting) });
				}
				else if (m_kind == Kind::Overload)
				{
					if (thermalTrip && !m_tripped)
					{
						m_tripped = true;
						m_cause = Keys::kThermal;
						ctx.markDirty();	// the auxiliary contacts
						ctx.report(kProtectionTripped, { m_cause, amperes(largest), amperes(m_setting) });
					}
				}
				else if (m_kind == Kind::Rcd)
				{
					m_residualTime = m_closed && residual >= m_residualLimit ? m_residualTime + ctx.dt() : 0.0;
					if (m_closed && m_residualTime >= m_residualDelay - kEpsilon)
						trip(ctx, Keys::kResidual, { Keys::kResidual, milliamperes(residual), milliamperes(m_residualLimit) });
				}
				else if (m_closed && (thermalTrip || magneticTrip))
				{
					const QString cause = magneticTrip ? Keys::kMagnetic : Keys::kThermal;
					trip(ctx, cause, { cause, amperes(largest), amperes(m_setting) });
				}

				double heat = 0;
				for (const ThermalTrip& thermal : m_thermal)
					heat = std::max(heat, thermal.share());
				int blown = 0;
				for (std::size_t pole = 0; pole < m_blown.size(); ++pole)
					blown |= m_blown[pole] ? 1 << int(pole) : 0;
				ctx.setSignal(Keys::kClosed, m_closed);
				ctx.setSignal(Keys::kTripped, m_tripped);
				ctx.setSignal(Keys::kCause, m_cause);
				ctx.setSignal(Keys::kThermal, std::min(heat, 1.0));
				ctx.setSignal(Keys::kCurrent, largest);
				ctx.setSignal(Keys::kResidual, residual);
				ctx.setSignal(Keys::kBlown, double(blown));
			}

		private:
			static Kind kindOf(const QString& kind)
			{
				if (kind == Keys::kMps)
					return Kind::Mps;
				if (kind == Keys::kFuse)
					return Kind::Fuse;
				if (kind == Keys::kRcd)
					return Kind::Rcd;
				if (kind == Keys::kOverload)
					return Kind::Overload;
				return Kind::Mcb;
			}

			// The motor protection switch and the overload relay are set to Ir; the others have a rated current In.
			bool usesCurrentSetting() const { return m_kind == Kind::Mps || m_kind == Kind::Overload; }

			double magneticMultiple(const RuntimeModel::Component& component) const
			{
				if (m_kind == Kind::Mps)
					return number(component, Keys::kMagneticTrip, 13);
				if (m_kind == Kind::Mcb)
					return text(component, Keys::kCurve, Keys::kCurveB) == Keys::kCurveC ? 10 : 5;
				return std::numeric_limits<double>::infinity();	// fuse, RCD, overload relay: no magnetic release
			}

			// Whether pole `pole` (a pin pair) conducts in the present state.
			bool conducts(int pole) const
			{
				if (m_kind == Kind::Overload)
				{
					if (pole < m_mainPoles)
						return true;
					return pole == m_mainPoles ? !m_tripped : m_tripped;	// 95-96 (NC), 97-98 (NO)
				}
				if (m_kind == Kind::Fuse)
					return m_closed && !m_blown[std::size_t(pole)];
				return m_closed;
			}

			bool hot() const
			{
				for (const ThermalTrip& thermal : m_thermal)
					if (thermal.share() > switchOnLimit)
						return true;
				return false;
			}

			// A switching kind trips: all poles open, `tripped` and `cause` until the next switch-on.
			void trip(StepContext& ctx, const QString& cause, const QStringList& arguments)
			{
				m_closed = false;
				m_tripped = true;
				m_cause = cause;
				m_residualTime = 0;
				ctx.markDirty();
				ctx.report(kProtectionTripped, arguments);
			}

			// New, cold fuse links for every pole (the blown ones conduct again if the fuse is inserted).
			void replaceLinks(StepContext& ctx)
			{
				for (ThermalTrip& thermal : m_thermal)
					thermal.cool();
				m_blown.assign(m_blown.size(), false);
				m_tripped = false;
				m_cause.clear();
				ctx.clear(kFuseBlown);
				ctx.markDirty();
			}

			Kind m_kind;
			int m_poles;
			int m_mainPoles;					// the poles with a release; the overload relay's auxiliary contacts follow
			double m_setting;					// A: In (mcb, fuse) or Ir (mps, overload)
			MagneticTrip m_magnetic;
			double m_residualLimit;				// A: I delta n (rcd)
			double m_residualDelay;				// s (rcd)
			std::vector<ThermalTrip> m_thermal;	// per main pole; empty for the RCD
			std::vector<int> m_elements;		// per pole: its connection of the last stamp; -1 while open
			std::vector<bool> m_blown;			// per main pole: its fuse link blew (fuse)
			bool m_closed;						// switched on / fuse inserted; the overload relay is always closed
			bool m_tripped = false;
			QString m_cause;					// of the last trip; empty after a switch-on, replace or reset
			bool m_pressed = false;				// switchManual of the last step
			bool m_replace = false;				// replace of the last step (fuse)
			bool m_reset = false;				// reset of the last step (overload)
			bool m_testing = false;				// test held (rcd)
			double m_residualTime = 0;			// s the residual current has been at or above I delta n (rcd)
		};
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createProtection(const RuntimeModel::Component& component)
	{
		return std::make_unique<Protection>(component);
	}
}
