// @file Behaviours.cpp
// @brief The behaviours (02 section 1): Source, Earth, Transformer, Contact, Selector, Terminal, Coil; the behaviour table
// and the factory. Thresholds and constants follow the web app's step().
#include "BehaviourSupport.h"
#include <QStringList>

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		// DC supply (L+ M), mains 1~ (L N PE), mains 3~ (L1 L2 L3 N PE) or signal source (kind point, one pin; T-219).
		// The phasors carry no frequency: an AC source's `frequency` (default 50 Hz) is read by compile as the model's
		// (RuntimeModel::frequency, T-175), which the impedances of the AC pass use.
		// Reference model: every source refers to the solver's ground, the one earthed 0 V. The N of the mains, the M of a
		// DC supply and an earth (PE) are tied to it, and each phase source sits between its line and that N. A signal
		// source therefore stamps L1, L2 and L3 as phase sources of `voltage` (to N; at 0, -120 and +120 degrees) from its
		// pin to ground, L+ as a DC source of `dcVoltage` to ground, and N, PE and M as a tie to ground. So its L1 is the L1
		// of a mains 3/N/PE with the same phase voltage (there 400 V / sqrt 3 = 230.9 V, here 230 V by default), and its M
		// is the M of a DC supply.
		class Source : public BehaviourOf<Source>, public ElectricalPart
		{
		public:
			explicit Source(const RuntimeModel::Component& component)
				: m_kind(text(component, Keys::kKind, Keys::kDc))
				, m_potential(text(component, Keys::kPotential, Keys::kPotentialN))
				, m_voltage(number(component, Keys::kVoltage, 0))
				, m_dcVoltage(number(component, Keys::kDcVoltage, 24))
				, m_breaker(component)
			{}

			void applyActions(StepContext& ctx) override
			{
				m_breaker.applyReset(ctx);
			}

			// `voltage` is tunable (T-180), and a signal source's `dcVoltage` (T-219): the next solve stamps the new value.
			bool setParameter(const QString& key, const LiteralValue& value) override
			{
				const double* volts = std::get_if<double>(&value);
				if (!volts || (key != Keys::kVoltage && key != Keys::kDcVoltage))
					return false;
				(key == Keys::kVoltage ? m_voltage : m_dcVoltage) = *volts;
				return true;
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
				else if (m_kind == Keys::kPoint)
					stampPoint(net, on);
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
			// The signal source (see the reference model above). An unknown potential is a tie without a name.
			void stampPoint(ElectricalNetwork& net, bool on)
			{
				const QString phases[] = { Keys::kPotentialL1, Keys::kPotentialL2, Keys::kPotentialL3 };
				const double angles[] = { 0, -120, 120 };
				for (int k = 0; k < 3; ++k)
					if (m_potential == phases[k])
					{
						if (on)
							m_elements.push_back(net.voltageSource(0, ElectricalNetwork::ground, 0, std::polar(m_voltage, angles[k] * kPi / 180)));
						net.label(0, phases[k]);
						return;
					}
				if (m_potential == Keys::kPotentialLPlus)
				{
					if (on)
						m_elements.push_back(net.voltageSource(0, ElectricalNetwork::ground, m_dcVoltage));
					return;
				}
				net.tie(0);
				if (m_potential == Keys::kPotentialN || m_potential == Keys::kPotentialPE || m_potential == Keys::kPotentialM)
					net.label(0, m_potential);
			}

			QString m_kind;
			QString m_potential;
			double m_voltage;
			double m_dcVoltage;
			Breaker m_breaker;
			std::vector<int> m_elements;
		};

		class Earth : public BehaviourOf<Earth>, public ElectricalPart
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
		class Transformer : public BehaviourOf<Transformer>, public ElectricalPart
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

		// Pins pairwise, one pole per pair. Operated while `switch` or `switchManual` is on. Every pole is normallyOpen,
		// unless the part lists its contacts (T-221, contactTypes "no,nc,..."): then pole k is NO or NC as listed, and
		// all of them switch together. `closed` is the state of the first pole.
		class Contact : public BehaviourOf<Contact>, public ElectricalPart
		{
		public:
			explicit Contact(const RuntimeModel::Component& component)
				: m_normallyOpen(std::size_t(component.pins.size() / 2), flag(component, Keys::kNormallyOpen, true))
			{
				const QStringList types = text(component, Keys::kContactTypes, QString()).split(QLatin1Char(','), Qt::SkipEmptyParts);
				for (qsizetype pole = 0; pole < types.size() && std::size_t(pole) < m_normallyOpen.size(); ++pole)
					m_normallyOpen[std::size_t(pole)] = types[pole].trimmed() != QLatin1String("nc");
			}

			void applyActions(StepContext& ctx) override
			{
				const bool operated = ctx.action(Keys::kSwitch) || ctx.action(Keys::kSwitchManual);
				if (operated != m_operated)
				{
					m_operated = operated;
					ctx.markDirty();
				}
			}

			void stamp(ElectricalNetwork& net) override
			{
				for (std::size_t pole = 0; pole < m_normallyOpen.size(); ++pole)
					if (m_operated == m_normallyOpen[pole])
						net.connection(int(2 * pole), int(2 * pole + 1));
			}

			void update(StepContext& ctx) override
			{
				const bool first = m_normallyOpen.empty() || m_normallyOpen.front();
				ctx.setSignal(Keys::kClosed, m_operated == first);
			}

		private:
			std::vector<bool> m_normallyOpen;	// per pole
			bool m_operated = false;
		};

		// Selector switch 0-I-II (T-164): pins pairwise, one pole per pair (two poles); positions 0 (all open), 1 (pole 1
		// closed), 2 (pole 2 closed). It latches: a rising `switchManual` steps to the next position (after the last back
		// to 0), a rising select0 / select1 / select2 selects that position. Like a contact it switches in applyActions().
		class Selector : public BehaviourOf<Selector>, public ElectricalPart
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
		class Terminal : public BehaviourOf<Terminal>, public ElectricalPart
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
		class Coil : public BehaviourOf<Coil>, public ElectricalPart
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

		template <typename Type>
		std::unique_ptr<Behaviour> make(const RuntimeModel::Component& component)
		{
			return std::make_unique<Type>(component);
		}

		// The signals a behaviour declares, how it is created and the names of its logic output pins (T-196).
		struct BehaviourType
		{
			QStringList signalNames;
			std::unique_ptr<Behaviour> (*create)(const RuntimeModel::Component&);
			QStringList logicOutputs = {};
			QStringList analogSignals = {};	// of signalNames: the analog quantities (T-231, not shown by the Scope)
		};

		const std::map<QString, BehaviourType>& behaviourTypes()
		{
			static const std::map<QString, BehaviourType> types = {
				{ Keys::kSource, { { Keys::kTripped }, &make<Source> } },
				{ Keys::kEarth, { {}, &make<Earth> } },
				{ Keys::kTransformer, { { Keys::kTripped }, &make<Transformer> } },
				{ Keys::kContact, { { Keys::kClosed }, &make<Contact> } },
				{ Keys::kCoil, { { Keys::kOn, Keys::kOutput, Keys::kProgress }, &make<Coil>, {}, { Keys::kProgress } } },
				{ Keys::kLoad, { { Keys::kOn, Keys::kWarning }, &createLoad } },
				{ Keys::kMotor3, { { Keys::kOn, Keys::kSpeed, Keys::kMode, Keys::kWarning, Keys::kCurrent }, &createMotor3, {}, { Keys::kSpeed, Keys::kCurrent } } },
				{ Keys::kProtection,
				  { { Keys::kClosed, Keys::kTripped, Keys::kCause, Keys::kThermal, Keys::kCurrent, Keys::kResidual, Keys::kBlown }, &createProtection, {},
					{ Keys::kThermal, Keys::kCurrent, Keys::kResidual } } },
				{ Keys::kSelector, { { Keys::kPosition }, &make<Selector> } },
				{ Keys::kPassive, { {}, &createPassive } },
				{ Keys::kInstrument, { { Keys::kValue, Keys::kUnit, Keys::kContinuity }, &createInstrument, {}, { Keys::kValue } } },
				{ Keys::kTerminal, { {}, &make<Terminal> } },
				{ Keys::kPowerSupply, { { Keys::kOn, Keys::kCurrent, Keys::kLoadFactor }, &createPowerSupply, {}, { Keys::kCurrent, Keys::kLoadFactor } } },
				// A block port has no signals and no behaviour: it only ties the inner and the outer node (T-066).
				{ Keys::kPort, { {}, nullptr } },
				// A fan-out neither: compile merges its member pins with the bus net's member nodes (T-080).
				{ Keys::kFanOut, { {}, nullptr } },
				// Logic parts (M6): the output pins are declared for compile (logic nets, drivers, T-196); the behaviours
				// run in the logic engine (T-197, LogicBehaviours.cpp).
				{ Keys::kGate, { {}, &createGate, { QStringLiteral("OUT") } } },
				{ Keys::kClock, { {}, &createClock, { QStringLiteral("OUT") } } },
				{ Keys::kConstant, { {}, &createConstant, { QStringLiteral("OUT") } } },
				{ Keys::kLogicSwitch, { { Keys::kOn }, &createLogicSwitch, { QStringLiteral("OUT") } } },
				{ Keys::kIndicator, { { Keys::kOn }, &createIndicator } },
				{ Keys::kDisplay, { { Keys::kValue }, &createDisplay } },
				// Electrical <-> logic bridges (T-200, BridgeBehaviours.cpp): an input drives OUT, an output reads IN.
				{ Keys::kBridge, { { Keys::kOn }, &createBridge, { QStringLiteral("OUT") } } },
				// IEC 61131-3 function blocks (T-199, LogicBlockBehaviours.cpp): the outputs in the order the blocks drive them.
				{ Keys::kTimer, { {}, &createTimer, { QStringLiteral("Q"), QStringLiteral("ET") } } },
				{ Keys::kCounter, { {}, &createCounter, { QStringLiteral("Q"), QStringLiteral("CV") } } },
				{ Keys::kFlipFlop, { {}, &createFlipFlop, { QStringLiteral("Q1") } } },
				{ Keys::kEdge, { {}, &createEdge, { QStringLiteral("Q") } } },
				{ Keys::kCompare, { {}, &createCompare, { QStringLiteral("OUT") } } },
				{ Keys::kArithmetic, { {}, &createArithmetic, { QStringLiteral("OUT") } } },
				{ Keys::kConvert, { {}, &createConvert, { QStringLiteral("OUT") } } },
			};
			return types;
		}
	}

	const QStringList* behaviourSignals(const QString& behaviour)
	{
		const auto it = behaviourTypes().find(behaviour);
		return it == behaviourTypes().end() ? nullptr : &it->second.signalNames;
	}

	QStringList behaviourLogicOutputs(const QString& behaviour)
	{
		const auto it = behaviourTypes().find(behaviour);
		return it == behaviourTypes().end() ? QStringList() : it->second.logicOutputs;
	}

	bool behaviourSignalAnalog(const QString& behaviour, const QString& name)
	{
		const auto it = behaviourTypes().find(behaviour);
		return it != behaviourTypes().end() && it->second.analogSignals.contains(name, Qt::CaseInsensitive);
	}

	QStringList implementedBehaviours()
	{
		QStringList keys;
		for (const auto& [key, type] : behaviourTypes())
			if (type.create)
				keys.append(key);
		return keys;
	}

	std::unique_ptr<Behaviour> createBehaviour(const RuntimeModel::Component& component)
	{
		const auto it = behaviourTypes().find(component.behaviour);
		return it == behaviourTypes().end() || !it->second.create ? nullptr : it->second.create(component);
	}
}
