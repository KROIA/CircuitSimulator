// @file Behaviours.cpp
// @brief The behaviours Source, Earth, Load and Contact (02 section 1), the behaviour table and the factory.
#include "simulation/Behaviour.h"
#include "model/Keys.h"
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		const double kPi = std::acos(-1.0);
		const QString kLabelL1 = QStringLiteral("L1");
		const QString kLabelL2 = QStringLiteral("L2");
		const QString kLabelL3 = QStringLiteral("L3");
		const QString kLabelN = QStringLiteral("N");
		const QString kLabelPE = QStringLiteral("PE");
		const QString kLabelM = QStringLiteral("M");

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

		// DC supply, mains 1~ (L N PE) or mains 3~ (L1 L2 L3 N PE). A current above the short-circuit limit for
		// the trip delay trips it: its voltage sources are removed until a rising `reset` (D3).
		class Source : public Behaviour, public ElectricalPart
		{
		public:
			// ponytail: one trip delay for every source; a `tripDelay` parameter when a part needs another.
			static constexpr double tripDelay = 0.010;	// s (03 section 7)

			explicit Source(const RuntimeModel::Component& component)
				: m_kind(text(component, Keys::kKind, Keys::kDc))
				, m_voltage(number(component, Keys::kVoltage, 0))
				, m_limit(number(component, Keys::kShortCircuitLimit, 50))
			{}

			void applyActions(StepContext& ctx) override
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

			void stamp(ElectricalNetwork& net) override
			{
				m_elements.clear();
				if (m_kind == Keys::kAc3)
				{
					// `voltage` is line to line; each phase source sits between its line and N.
					const double phase = m_voltage / std::sqrt(3.0);
					const double angles[] = { 0, -120, 120 };
					for (int k = 0; k < 3 && !m_tripped; ++k)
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
					if (!m_tripped)
						m_elements.push_back(net.voltageSource(0, 1, 0, std::polar(m_voltage, 0.0)));
					net.tie(1);
					net.tie(2);
					net.label(0, kLabelL1);
					net.label(1, kLabelN);
					net.label(2, kLabelPE);
				}
				else
				{
					if (!m_tripped)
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
				if (!m_tripped && worst > m_limit)
				{
					m_overCurrentTime += ctx.dt();
					if (m_overCurrentTime >= tripDelay - 1e-9)
					{
						m_tripped = true;
						ctx.reportShortCircuit(worst, m_limit);
						ctx.markDirty();
					}
				}
				else
					m_overCurrentTime = 0;
				ctx.setSignal(Keys::kTripped, m_tripped);
			}

		private:
			QString m_kind;
			double m_voltage;
			double m_limit;
			bool m_tripped = false;
			bool m_reset = false;
			double m_overCurrentTime = 0;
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

		// Lamp, DC / 1~ motor: a resistance of rated voltage^2 / power. On from 0.7 x rated voltage; above 1.25 x
		// it warns (overvoltage), as the web app.
		class Load : public Behaviour, public ElectricalPart
		{
		public:
			static constexpr double onThreshold = 0.7;
			static constexpr double overvoltageThreshold = 1.25;

			explicit Load(const RuntimeModel::Component& component)
				: m_rated(number(component, Keys::kRatedVoltage, 0))
				, m_power(number(component, Keys::kPower, 0))
			{}

			void stamp(ElectricalNetwork& net) override
			{
				net.resistance(0, 1, std::max(m_rated * m_rated / m_power, ElectricalNetwork::wireResistance));
			}

			void update(StepContext& ctx) override
			{
				NetworkSolver::Value across = ctx.potential(0);
				const NetworkSolver::Value other = ctx.potential(1);
				across.dc -= other.dc;
				across.ac -= other.ac;
				const double volts = effective(across);
				const bool on = volts >= onThreshold * m_rated;
				const bool warning = on && volts > overvoltageThreshold * m_rated;
				ctx.setSignal(Keys::kOn, on);
				ctx.setSignal(Keys::kWarning, warning);
				if (warning)
					ctx.raise(QStringLiteral("runtime.overvoltage"), { QString::number(std::round(volts)), QString::number(m_rated) });
				else
					ctx.clear(QStringLiteral("runtime.overvoltage"));
			}

		private:
			double m_rated;
			double m_power;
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

		template <typename Type>
		std::unique_ptr<Behaviour> make(const RuntimeModel::Component& component)
		{
			return std::make_unique<Type>(component);
		}

		// The signals a behaviour declares and how it is created; create is nullptr until it is implemented.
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
				{ Keys::kTransformer, { {}, nullptr } },	// T-016
				{ Keys::kContact, { { Keys::kClosed }, &make<Contact> } },
				{ Keys::kCoil, { { Keys::kOn, Keys::kOutput, Keys::kProgress }, nullptr } },	// T-016
				{ Keys::kLoad, { { Keys::kOn, Keys::kWarning }, &make<Load> } },
				{ Keys::kMotor3, { { Keys::kOn, Keys::kSpeed, Keys::kMode, Keys::kWarning }, nullptr } },	// T-016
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
