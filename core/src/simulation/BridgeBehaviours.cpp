// @file BridgeBehaviours.cpp
// @brief The electrical <-> logic bridges (T-200, D-065 Q1/Q8): digital input 24 V DC, digital output 24 V DC (high-side),
// relay output, analog input and analog output 0-10 V. Each is an electrical part and a logic part: an input reads this
// step's electrical solution in the logic settle (phase 3b); an output reads the logic value in applyActions(), one step
// after the logic set it (one-step rule), and re-solves the electrical network when it changes.
#include "BehaviourSupport.h"
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		const QString kOutputOverload = QStringLiteral("runtime.outputOverload");

		// A bridge (`kind` parameter, default di). Its electrical pins come first in declared order, its logic pin is the
		// last one:
		//   di     I, M, OUT: a resistance I-M (`resistance`, 3.3 kOhm, about 7 mA at 24 V; IEC 61131-2 type 1). OUT is 1 from
		//          `highThreshold` (15 V) up and 0 at `lowThreshold` (5 V) and below, negative voltages included; in between
		//          it holds (hysteresis). The DC voltage I-M is read. Signal on: OUT.
		//   do     L+, Q, M, IN: an ideal connection L+ -> Q while IN is 1. A current above `ratedCurrent` (0.5 A) for
		//          overloadDelay (10 ms) switches it off and raises runtime.outputOverload (current, rated current) until
		//          IN returns to 0. M is the module's reference and carries nothing. Signal on: the output conducts.
		//   relay  11, 14, IN: its own make contact 11-14 closes `pullInDelay` (10 ms) after IN rose and opens `dropOutDelay`
		//          (5 ms) after it fell. Signal on: the contact, so a part that drives its device with `on` switches the
		//          bound auxiliary contacts one step later (one-step rule, like a coil).
		//   ai     U, M, OUT: a resistance U-M (`resistance`, 100 kOhm); OUT (real) = scaleMin + V / 10 x (scaleMax -
		//          scaleMin), V the DC voltage U-M clamped to 0..10 V.
		//   ao     U, M, IN: a voltage source U-M of 10 x (IN - scaleMin) / (scaleMax - scaleMin) V clamped to 0..10 V (0 V for
		//          X and for scaleMin = scaleMax).
		// The thresholds and the scaling read the settled solution, so the outputs are the same in every delta cycle.
		class Bridge : public BehaviourOf<Bridge>, public ElectricalPart, public LogicPart
		{
		public:
			enum class Kind
			{
				Di,
				Do,
				Relay,
				Ai,
				Ao
			};

			static constexpr double fullScale = 10.0;		// V of the analog parts
			static constexpr double overloadDelay = 0.010;	// s an over-current lasts before a digital output switches off

			explicit Bridge(const RuntimeModel::Component& component)
				: m_kind(kindOf(text(component, Keys::kKind, Keys::kDi)))
				, m_pins(int(component.pins.size()))
				, m_highThreshold(number(component, Keys::kHighThreshold, 15))
				, m_lowThreshold(number(component, Keys::kLowThreshold, 5))
				, m_resistance(number(component, Keys::kResistance, m_kind == Kind::Ai ? 100e3 : 3.3e3))
				, m_ratedCurrent(number(component, Keys::kRatedCurrent, 0.5))
				, m_pullInDelay(number(component, Keys::kPullInDelay, 0.010))
				, m_dropOutDelay(number(component, Keys::kDropOutDelay, 0.005))
				, m_scaleMin(number(component, Keys::kScaleMin, 0))
				, m_scaleMax(number(component, Keys::kScaleMax, fullScale))
			{}

			// ---- the electrical side ----

			void applyActions(StepContext& ctx) override
			{
				if (m_pins < 2)
					return;
				const LogicValue in = ctx.logic(logicPin());
				switch (m_kind)
				{
				case Kind::Do:
				{
					const bool command = in.high();
					if (!command && m_tripped)
					{
						m_tripped = false;
						ctx.clear(kOutputOverload);
					}
					const bool on = command && !m_tripped;
					if (on != m_on)
					{
						m_on = on;
						m_overTime = 0;
						ctx.markDirty();
					}
					break;
				}
				case Kind::Relay:
				{
					// As the coil's armature: the contact moves `delay` s after the command changed (at once for 0).
					const bool command = in.high();
					if (command == m_on)
						m_pending = 0;
					else if (m_pending >= (command ? m_pullInDelay : m_dropOutDelay) - kEpsilon)
					{
						m_on = command;
						m_pending = 0;
						ctx.markDirty();
					}
					else
						m_pending += ctx.dt();
					break;
				}
				case Kind::Ao:
				{
					const double volts = outputVolts(in);
					if (volts != m_volts)
					{
						m_volts = volts;
						ctx.markDirty();
					}
					break;
				}
				default:
					break;
				}
			}

			void stamp(ElectricalNetwork& net) override
			{
				m_element = -1;
				if (m_pins < 2)
					return;
				switch (m_kind)
				{
				case Kind::Di:
				case Kind::Ai:
					net.resistance(0, 1, std::max(m_resistance, ElectricalNetwork::minimumResistance));
					break;
				case Kind::Do:
				case Kind::Relay:
					if (m_on)
						m_element = net.connection(0, 1);
					break;
				case Kind::Ao:
					net.voltageSource(0, 1, m_volts);
					break;
				}
			}

			void update(StepContext& ctx) override
			{
				if (m_kind == Kind::Do && m_on)
				{
					const double amps = currentMagnitude(ctx.current(m_element));
					if (amps > m_ratedCurrent)
					{
						m_overTime += ctx.dt();
						if (m_overTime >= overloadDelay - kEpsilon)
						{
							m_on = false;
							m_tripped = true;
							m_overTime = 0;
							ctx.markDirty();	// open from the next step's solve
							ctx.raise(kOutputOverload, { QString::number(amps, 'f', 2), QString::number(m_ratedCurrent) });
						}
					}
					else
						m_overTime = 0;
				}
				const bool on = m_kind == Kind::Di ? m_pins >= 3 && ctx.logic(logicPin()).high() : m_on;
				ctx.setSignal(Keys::kOn, on);
			}

			// ---- the logic side ----

			bool readsElectrical() const override { return m_kind == Kind::Di || m_kind == Kind::Ai; }

			void evaluate(LogicContext& ctx) const override
			{
				if (m_pins < 3 || !readsElectrical())
					return;
				const double volts = inputVolts(ctx);
				ctx.output(logicPin(), m_kind == Kind::Di ? LogicValue::bit(nextHigh(volts)) : LogicValue::fromReal(scaled(volts)));
			}

			void commit(LogicContext& ctx) override
			{
				if (m_kind == Kind::Di && m_pins >= 3)
					m_high = nextHigh(inputVolts(ctx));
			}

		private:
			static Kind kindOf(const QString& kind)
			{
				if (kind == Keys::kDo)
					return Kind::Do;
				if (kind == Keys::kRelay)
					return Kind::Relay;
				if (kind == Keys::kAi)
					return Kind::Ai;
				if (kind == Keys::kAo)
					return Kind::Ao;
				return Kind::Di;
			}

			int logicPin() const { return m_pins - 1; }

			static double inputVolts(const LogicContext& ctx)
			{
				return ctx.potential(0).dc - ctx.potential(1).dc;
			}

			bool nextHigh(double volts) const
			{
				if (volts >= m_highThreshold)
					return true;
				if (volts <= m_lowThreshold)
					return false;
				return m_high;
			}

			double scaled(double volts) const
			{
				const double clamped = std::isfinite(volts) ? std::clamp(volts, 0.0, fullScale) : 0.0;
				return m_scaleMin + clamped / fullScale * (m_scaleMax - m_scaleMin);
			}

			double outputVolts(const LogicValue& in) const
			{
				double value = 0;
				switch (in.kind)
				{
				case LogicValue::Kind::Bit:
				case LogicValue::Kind::Int:
					value = double(in.integer);
					break;
				case LogicValue::Kind::Real:
					value = in.real;
					break;
				default:
					return 0;
				}
				const double span = m_scaleMax - m_scaleMin;
				if (span == 0 || !std::isfinite(value))
					return 0;
				const double volts = (value - m_scaleMin) / span * fullScale;
				return std::isfinite(volts) ? std::clamp(volts, 0.0, fullScale) : 0.0;
			}

			Kind m_kind;
			int m_pins;
			double m_highThreshold;
			double m_lowThreshold;
			double m_resistance;
			double m_ratedCurrent;
			double m_pullInDelay;
			double m_dropOutDelay;
			double m_scaleMin;
			double m_scaleMax;
			bool m_high = false;	// di: the committed state (hysteresis)
			bool m_on = false;		// do: the output conducts; relay: the contact is closed
			bool m_tripped = false;	// do: switched off by an overload until IN returns to 0
			double m_overTime = 0;	// do: s the current has been above ratedCurrent
			double m_pending = 0;	// relay: s since the command differs from the contact
			double m_volts = 0;		// ao: the output voltage
			int m_element = -1;		// do, relay: the connection of the last stamp
		};
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createBridge(const RuntimeModel::Component& component)
	{
		return std::make_unique<Bridge>(component);
	}
}
