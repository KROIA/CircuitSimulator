// @file Behaviours.cpp
// @brief The behaviours (02 section 1): Source, Earth, Transformer, Contact, Coil, Load, Motor3, Selector, Terminal; the behaviour table
// and the factory. Thresholds and constants follow the web app's step().
#include "simulation/Behaviour.h"
#include "model/Keys.h"
#include <array>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		const double kPi = std::acos(-1.0);
		constexpr double kEpsilon = 1e-9;	// s, for comparing accumulated step times with delays
		const QString kLabelL1 = QStringLiteral("L1");
		const QString kLabelL2 = QStringLiteral("L2");
		const QString kLabelL3 = QStringLiteral("L3");
		const QString kLabelN = QStringLiteral("N");
		const QString kLabelPE = QStringLiteral("PE");
		const QString kLabelM = QStringLiteral("M");
		const QString kOvervoltage = QStringLiteral("runtime.overvoltage");
		const QString kPhaseMissing = QStringLiteral("runtime.phaseMissing");
		constexpr double kOvervoltageThreshold = 1.25;	// x rated voltage (web app)

		double number(const RuntimeModel::Component& component, const QString& key, double fallback)
		{
			const auto it = component.parameters.find(key);
			const double* value = it == component.parameters.end() ? nullptr : std::get_if<double>(&it->second);
			return value ? *value : fallback;
		}

		bool flag(const RuntimeModel::Component& component, const QString& key, bool fallback)
		{
			const auto it = component.parameters.find(key);
			const bool* value = it == component.parameters.end() ? nullptr : std::get_if<bool>(&it->second);
			return value ? *value : fallback;
		}

		QString text(const RuntimeModel::Component& component, const QString& key, const QString& fallback)
		{
			const auto it = component.parameters.find(key);
			const QString* value = it == component.parameters.end() ? nullptr : std::get_if<QString>(&it->second);
			return value ? *value : fallback;
		}

		// RMS voltage between two pins.
		double voltage(const StepContext& ctx, int a, int b)
		{
			NetworkSolver::Value across = ctx.potential(a);
			const NetworkSolver::Value other = ctx.potential(b);
			across.dc -= other.dc;
			across.ac -= other.ac;
			return effective(across);
		}

		// The overvoltage condition of a load or coil (web app: on and above 1.25 x rated voltage).
		bool overvoltage(StepContext& ctx, bool on, double volts, double rated)
		{
			const bool over = on && volts > kOvervoltageThreshold * rated;
			if (over)
				ctx.raise(kOvervoltage, { QString::number(std::round(volts)), QString::number(rated) });
			else
				ctx.clear(kOvervoltage);
			return over;
		}

		// A resistance of rated voltage^2 / power between pins 0 and 1 (lamp, DC motor, coil).
		double ratedResistance(double rated, double power)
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

		// DC supply (L+ M), mains 1~ (L N PE) or mains 3~ (L1 L2 L3 N PE).
		class Source : public Behaviour, public ElectricalPart
		{
		public:
			explicit Source(const RuntimeModel::Component& component)
				: m_kind(text(component, Keys::kKind, Keys::kDc))
				, m_voltage(number(component, Keys::kVoltage, 0))
				, m_breaker(component)
			{}

			void applyActions(StepContext& ctx) override
			{
				m_breaker.applyReset(ctx);
			}

			void stamp(ElectricalNetwork& net) override
			{
				m_elements.clear();
				const bool on = !m_breaker.tripped();
				if (m_kind == Keys::kAc3)
				{
					// `voltage` is line to line; each phase source sits between its line and N.
					const double phase = m_voltage / std::sqrt(3.0);
					const double angles[] = { 0, -120, 120 };
					for (int k = 0; k < 3 && on; ++k)
						m_elements.push_back(net.voltageSource(k, 3, 0, std::polar(phase, angles[k] * kPi / 180)));
					net.tie(3);
					net.tie(4);
					const QString lines[] = { kLabelL1, kLabelL2, kLabelL3 };
					for (int k = 0; k < 3; ++k)
						net.label(k, lines[k]);
					net.label(3, kLabelN);
					net.label(4, kLabelPE);
				}
				else if (m_kind == Keys::kAc1)
				{
					if (on)
						m_elements.push_back(net.voltageSource(0, 1, 0, std::polar(m_voltage, 0.0)));
					net.tie(1);
					net.tie(2);
					net.label(0, kLabelL1);
					net.label(1, kLabelN);
					net.label(2, kLabelPE);
				}
				else
				{
					if (on)
						m_elements.push_back(net.voltageSource(0, 1, m_voltage));
					net.tie(1);
					net.label(1, kLabelM);
				}
			}

			void update(StepContext& ctx) override
			{
				double worst = 0;
				for (int element : m_elements)
					worst = std::max(worst, currentMagnitude(ctx.current(element)));
				m_breaker.check(ctx, worst);
			}

		private:
			QString m_kind;
			double m_voltage;
			Breaker m_breaker;
			std::vector<int> m_elements;
		};

		class Earth : public Behaviour, public ElectricalPart
		{
		public:
			explicit Earth(const RuntimeModel::Component&) {}

			void stamp(ElectricalNetwork& net) override
			{
				net.tie(0);
				net.label(0, kLabelPE);
			}

			void update(StepContext&) override {}
		};

		// Ideal transformer, ratio primary / secondary voltage, as the web app:
		//   1~ (1U1 1U2 2U1 2U2): one winding pair; 2U2 is anchored to the reference and labelled N.
		//   3~ Yyn (1U 1V 1W 2U 2V 2W 2N): three pairs; 2N anchored and labelled N. The primary star point is internal
		//   and tied to the reference, the earthed N of the supply (YNyn), so a phase-to-neutral load on the
		//   secondary gets its phase voltage instead of a floating star (I-002).
		// The anchor only fixes the island's potential: an earth fault on the secondary draws microamps.
		// The secondary is protected like a source: a secondary current above `shortCircuitLimit` (default 50 A)
		// for `tripDelay` (default 10 ms) trips it, so a shorted secondary trips even when the reflected primary current is small.
		class Transformer : public Behaviour, public ElectricalPart
		{
		public:
			explicit Transformer(const RuntimeModel::Component& component)
				: m_ratio(number(component, Keys::kPrimaryVoltage, 230) / number(component, Keys::kSecondaryVoltage, 24))
				, m_threePhase(component.pins.size() >= 7)
				, m_breaker(component)
			{}

			void applyActions(StepContext& ctx) override
			{
				m_breaker.applyReset(ctx);
			}

			void stamp(ElectricalNetwork& net) override
			{
				m_elements.clear();
				const int neutral = m_threePhase ? 6 : 3;
				if (!m_breaker.tripped())
				{
					if (m_threePhase)
					{
						const int star = net.internalNode();
						net.tie(star);
						for (int k = 0; k < 3; ++k)
							m_elements.push_back(net.transformer(k, star, 3 + k, neutral, m_ratio));
					}
					else
						m_elements.push_back(net.transformer(0, 1, 2, neutral, m_ratio));
				}
				net.resistance(neutral, ElectricalNetwork::ground, ElectricalNetwork::anchorResistance);
				net.label(neutral, kLabelN);
			}

			void update(StepContext& ctx) override
			{
				double worst = 0;	// secondary current: ratio x primary current
				for (int element : m_elements)
					worst = std::max(worst, currentMagnitude(ctx.current(element)) * std::abs(m_ratio));
				m_breaker.check(ctx, worst);
			}

		private:
			double m_ratio;
			bool m_threePhase;
			Breaker m_breaker;
			std::vector<int> m_elements;
		};

		// Pins pairwise, one pole per pair. Operated while `switch` or `switchManual` is on.
		class Contact : public Behaviour, public ElectricalPart
		{
		public:
			explicit Contact(const RuntimeModel::Component& component)
				: m_normallyOpen(flag(component, Keys::kNormallyOpen, true))
				, m_poles(int(component.pins.size() / 2))
				, m_closed(!m_normallyOpen)
			{}

			void applyActions(StepContext& ctx) override
			{
				const bool operated = ctx.action(Keys::kSwitch) || ctx.action(Keys::kSwitchManual);
				const bool closed = operated == m_normallyOpen;
				if (closed != m_closed)
				{
					m_closed = closed;
					ctx.markDirty();
				}
			}

			void stamp(ElectricalNetwork& net) override
			{
				if (m_closed)
					for (int pole = 0; pole < m_poles; ++pole)
						net.connection(2 * pole, 2 * pole + 1);
			}

			void update(StepContext& ctx) override
			{
				ctx.setSignal(Keys::kClosed, m_closed);
			}

		private:
			bool m_normallyOpen;
			int m_poles;
			bool m_closed;
		};

		// Selector switch 0-I-II (T-164): pins pairwise, one pole per pair (two poles); positions 0 (all open), 1 (pole 1
		// closed), 2 (pole 2 closed). It latches: a rising `switchManual` steps to the next position (after the last back
		// to 0), a rising select0 / select1 / select2 selects that position. Like a contact it switches in applyActions().
		class Selector : public Behaviour, public ElectricalPart
		{
		public:
			explicit Selector(const RuntimeModel::Component& component)
				: m_poles(int(component.pins.size() / 2))
			{}

			void applyActions(StepContext& ctx) override
			{
				int position = m_position;
				const bool now[4] = { ctx.action(Keys::kSwitchManual), ctx.action(Keys::kSelect0), ctx.action(Keys::kSelect1), ctx.action(Keys::kSelect2) };
				for (int slot = 0; slot < 4; ++slot)
				{
					const bool rising = now[slot] && !m_pressed[slot];
					m_pressed[slot] = now[slot];
					if (!rising)
						continue;
					if (slot == 0)
						position = (position + 1) % (m_poles + 1);
					else if (slot - 1 <= m_poles)
						position = slot - 1;
				}
				if (position != m_position)
				{
					m_position = position;
					ctx.markDirty();
				}
			}

			void stamp(ElectricalNetwork& net) override
			{
				if (m_position > 0 && m_position <= m_poles)
					net.connection(2 * (m_position - 1), 2 * (m_position - 1) + 1);
			}

			void update(StepContext& ctx) override
			{
				ctx.setSignal(Keys::kPosition, double(m_position));
			}

		private:
			int m_poles;
			int m_position = 0;
			bool m_pressed[4] = {};	// switchManual, select0, select1, select2: the value of the last step
		};

		// Terminal of a terminal strip, socket outlet (T-164): each pin is a connection point and nothing more. The
		// wires on a pin meet there, so a terminal passes its net through; it adds no element.
		class Terminal : public Behaviour, public ElectricalPart
		{
		public:
			explicit Terminal(const RuntimeModel::Component&) {}

			void stamp(ElectricalNetwork&) override {}

			void update(StepContext&) override {}
		};

		// Contactor, relay or timer coil (A1 A2), a resistance of rated voltage^2 / power.
		//   on:       energised; from pullInThreshold x rated voltage until it falls below dropOutThreshold x rated.
		//   armature: follows `on` after pullInDelay / dropOutDelay (D2), on top of the one-step rule.
		//   output:   the armature, then the timing: on-delay after `preset` s, off-delay holds for `preset` s.
		//   progress: share of `preset` elapsed while the timing counts; 0 otherwise.
		class Coil : public Behaviour, public ElectricalPart
		{
		public:
			explicit Coil(const RuntimeModel::Component& component)
				: m_rated(number(component, Keys::kRatedVoltage, 24))
				, m_power(number(component, Keys::kPower, 4))
				, m_timing(text(component, Keys::kTiming, Keys::kNoTiming))
				, m_preset(number(component, Keys::kPreset, 0))
				, m_pullInThreshold(number(component, Keys::kPullInThreshold, 0.7))
				, m_dropOutThreshold(number(component, Keys::kDropOutThreshold, 0.5))
				, m_pullInDelay(number(component, Keys::kPullInDelay, 0))
				, m_dropOutDelay(number(component, Keys::kDropOutDelay, 0))
			{}

			void stamp(ElectricalNetwork& net) override
			{
				net.resistance(0, 1, ratedResistance(m_rated, m_power));
			}

			void update(StepContext& ctx) override
			{
				const double volts = voltage(ctx, 0, 1);
				if (!m_on && volts >= m_pullInThreshold * m_rated)
					m_on = true;
				else if (m_on && volts < m_dropOutThreshold * m_rated)
					m_on = false;

				// The armature moves `delay` s after `on` changed (immediately for 0).
				if (m_on == m_armature)
					m_pending = 0;
				else if (m_pending >= (m_on ? m_pullInDelay : m_dropOutDelay) - kEpsilon)
				{
					m_armature = m_on;
					m_pending = 0;
				}
				else
					m_pending += ctx.dt();

				double progress = 0;
				if (m_timing == Keys::kOnDelay)
				{
					if (!m_armature)
						m_elapsed = 0;
					m_output = m_armature && m_elapsed >= m_preset - kEpsilon;
					if (m_armature && !m_output)
						m_elapsed += ctx.dt();
					progress = m_armature && m_preset > 0 ? std::min(m_elapsed / m_preset, 1.0) : 0;
				}
				else if (m_timing == Keys::kOffDelay)
				{
					if (m_armature)
					{
						m_elapsed = 0;
						m_output = true;
					}
					else if (m_output)
					{
						if (m_elapsed >= m_preset - kEpsilon)
							m_output = false;
						else
							m_elapsed += ctx.dt();
					}
					progress = !m_armature && m_output && m_preset > 0 ? std::min(m_elapsed / m_preset, 1.0) : 0;
				}
				else
					m_output = m_armature;

				ctx.setSignal(Keys::kOn, m_on);
				ctx.setSignal(Keys::kOutput, m_output);
				ctx.setSignal(Keys::kProgress, progress);
				overvoltage(ctx, m_on, volts, m_rated);
			}

		private:
			double m_rated;
			double m_power;
			QString m_timing;
			double m_preset;
			double m_pullInThreshold;
			double m_dropOutThreshold;
			double m_pullInDelay;
			double m_dropOutDelay;
			bool m_on = false;
			bool m_armature = false;
			bool m_output = false;
			double m_pending = 0;	// s since `on` differs from the armature
			double m_elapsed = 0;	// s counted by the timing
		};

		// Lamp, DC / 1~ motor: on from 0.7 x rated voltage; above 1.25 x it warns (overvoltage), as the web app.
		class Load : public Behaviour, public ElectricalPart
		{
		public:
			static constexpr double onThreshold = 0.7;

			explicit Load(const RuntimeModel::Component& component)
				: m_rated(number(component, Keys::kRatedVoltage, 0))
				, m_power(number(component, Keys::kPower, 0))
			{}

			void stamp(ElectricalNetwork& net) override
			{
				net.resistance(0, 1, ratedResistance(m_rated, m_power));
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
		};

		// Three-phase motor, three windings of `windingResistance`, as the web app:
		//   motor 3~ (U V W PE): windings U-V, V-W, W-U (delta inside);
		//   motor 3~ Y/D (U1 V1 W1 U2 V2 W2 PE): windings U1-U2, V1-V2, W1-W2, star or delta by the wiring.
		// The supply is judged by the line-to-line voltages at the line terminals (U V W, U1 V1 W1), whatever the
		// winding connection: one is live above 150 V and at least 3/4 of the largest. An open line leaves its
		// terminal between the other two (half the line voltage), so the motor is off with a phase-missing warning
		// (I-002). On with all three live; one or two live is the warning. `speed` is +1 / -1 by the phase sequence
		// (0 when off); `mode` is star below 300 V per winding, else delta (Y/D motor only, empty otherwise).
		class Motor3 : public Behaviour, public ElectricalPart
		{
		public:
			static constexpr double liveVoltage = 150;
			static constexpr double deltaVoltage = 300;
			static constexpr double balance = 0.75;

			explicit Motor3(const RuntimeModel::Component& component)
				: m_resistance(number(component, Keys::kWindingResistance, 320))
				, m_sixTerminals(component.pins.size() >= 7)
			{}

			void stamp(ElectricalNetwork& net) override
			{
				for (const auto& [a, b] : windings())
					net.resistance(a, b, m_resistance);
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
				ctx.setSignal(Keys::kOn, on);
				ctx.setSignal(Keys::kSpeed, on ? direction : 0.0);
				ctx.setSignal(Keys::kMode, on && m_sixTerminals ? (winding < deltaVoltage ? Keys::kStar : Keys::kDelta) : QString());
				ctx.setSignal(Keys::kWarning, phaseMissing);
				if (phaseMissing)
					ctx.raise(kPhaseMissing, { QString::number(live) });
				else
					ctx.clear(kPhaseMissing);
			}

		private:
			std::array<std::pair<int, int>, 3> windings() const
			{
				if (m_sixTerminals)
					return { { { 0, 3 }, { 1, 4 }, { 2, 5 } } };
				return { { { 0, 1 }, { 1, 2 }, { 2, 0 } } };
			}

			double m_resistance;
			bool m_sixTerminals;
		};

		template <typename Type>
		std::unique_ptr<Behaviour> make(const RuntimeModel::Component& component)
		{
			return std::make_unique<Type>(component);
		}

		// The signals a behaviour declares and how it is created.
		struct BehaviourType
		{
			QStringList signalNames;
			std::unique_ptr<Behaviour> (*create)(const RuntimeModel::Component&);
		};

		const std::map<QString, BehaviourType>& behaviourTypes()
		{
			static const std::map<QString, BehaviourType> types = {
				{ Keys::kSource, { { Keys::kTripped }, &make<Source> } },
				{ Keys::kEarth, { {}, &make<Earth> } },
				{ Keys::kTransformer, { { Keys::kTripped }, &make<Transformer> } },
				{ Keys::kContact, { { Keys::kClosed }, &make<Contact> } },
				{ Keys::kCoil, { { Keys::kOn, Keys::kOutput, Keys::kProgress }, &make<Coil> } },
				{ Keys::kLoad, { { Keys::kOn, Keys::kWarning }, &make<Load> } },
				{ Keys::kMotor3, { { Keys::kOn, Keys::kSpeed, Keys::kMode, Keys::kWarning }, &make<Motor3> } },
				{ Keys::kSelector, { { Keys::kPosition }, &make<Selector> } },
				{ Keys::kTerminal, { {}, &make<Terminal> } },
				// A block port has no signals and no behaviour: it only ties the inner and the outer node (T-066).
				{ Keys::kPort, { {}, nullptr } },
				// A fan-out neither: compile merges its member pins with the bus net's member nodes (T-080).
				{ Keys::kFanOut, { {}, nullptr } },
			};
			return types;
		}
	}

	const QStringList* behaviourSignals(const QString& behaviour)
	{
		const auto it = behaviourTypes().find(behaviour);
		return it == behaviourTypes().end() ? nullptr : &it->second.signalNames;
	}

	std::unique_ptr<Behaviour> createBehaviour(const RuntimeModel::Component& component)
	{
		const auto it = behaviourTypes().find(component.behaviour);
		return it == behaviourTypes().end() || !it->second.create ? nullptr : it->second.create(component);
	}
}
