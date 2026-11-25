// @file InstrumentBehaviours.cpp
// @brief Measuring instruments (T-178, D9, D-060 Q9): voltmeter, ammeter, wattmeter 1~ and multimeter. They read the
// solution like a real instrument and show it on the symbol through a value-text rule (02 section 7).
#include "BehaviourSupport.h"

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		const QString kOhmmeterLive = QStringLiteral("runtime.ohmmeterLive");

		// A reading of a voltage or current: the signed DC value when there is no AC part, else the RMS of both (as
		// Measurements' partVoltage).
		double reading(const NetworkSolver::Value& value)
		{
			return std::abs(value.ac) <= 1e-12 * std::max(1.0, std::abs(value.dc)) ? value.dc : effective(value);
		}

		NetworkSolver::Value across(const StepContext& ctx, int a, int b)
		{
			NetworkSolver::Value value = ctx.potential(a);
			const NetworkSolver::Value other = ctx.potential(b);
			value.dc -= other.dc;
			value.ac -= other.ac;
			return value;
		}

		// Instrument, by `kind`:
		//   voltmeter (+ -):        10 Mohm between the pins; value = the voltage + to - (reading()), unit V;
		//   ammeter (+ -):          an ideal connection (D-053); value = its current from + to -, unit A;
		//   wattmeter (I+ I- U+ U-): current path I+ to I- an ideal connection, voltage path U+ to U- 10 Mohm;
		//                           value = P = Vdc Idc + Re(V conj(I)) (W, RMS phasors), unit W;
		//   multimeter (COM V/ohm A): `mode` (tunable) 0 V DC (10 Mohm V-COM, the DC part), 1 V AC (the AC part, RMS),
		//                           2 A (A-COM an ideal connection; A open otherwise), 3 ohm, 4 continuity.
		// Ohm and continuity (D9, Q9) measure only a de-energized circuit, with a test source of 3 V behind 1 kohm from
		// V/ohm to COM: R = V 1 kohm / (3 V - V); above 40 Mohm the value is "OL"; `continuity` is true below 50 ohm.
		// Before the test source is switched on, a step with the 10 Mohm input checks the terminals: above 0.1 V there is
		// voltage present, the value is empty (the symbol shows the no-value dash) and the condition
		// runtime.ohmmeterLive (volts) is raised until it is gone. While the test source is on, a reading that changes
		// (the circuit was switched) or leaves 0..3 V or has an AC part checks again; the shown value is kept meanwhile.
		// Signals: `value` (number; text "OL" or "" as above), `unit` (V, A, W, ohm sign), `continuity`.
		class Instrument : public BehaviourOf<Instrument>, public ElectricalPart
		{
		public:
			static constexpr double kInputResistance = 10e6;	// voltmeter and voltage path (Q9)
			static constexpr double kTestVoltage = 3.0;
			static constexpr double kTestResistance = 1000.0;
			static constexpr double kOverRange = 40e6;			// ohm: above it reads "OL"
			static constexpr double kContinuityLimit = 50.0;	// ohm
			static constexpr double kLiveVoltage = 0.1;			// V on the terminals of an ohmmeter: voltage present

			enum Mode
			{
				VoltsDc = 0,
				VoltsAc = 1,
				Amps = 2,
				Ohms = 3,
				Continuity = 4
			};

			explicit Instrument(const RuntimeModel::Component& component)
				: m_kind(text(component, Keys::kKind, Keys::kVoltmeter))
				, m_mode(modeOf(number(component, Keys::kMode, VoltsDc)))
			{}

			bool setParameter(const QString& key, const LiteralValue& value) override
			{
				const double* number = std::get_if<double>(&value);
				if (!number || key != Keys::kMode || m_kind != Keys::kMultimeter)
					return false;
				m_mode = modeOf(*number);
				m_testing = false;
				m_accepted = false;
				m_continuity = false;
				m_value = QString();
				return true;
			}

			void stamp(ElectricalNetwork& net) override
			{
				m_element = -1;
				if (m_kind == Keys::kAmmeter)
					m_element = net.connection(0, 1);
				else if (m_kind == Keys::kWattmeter)
				{
					m_element = net.connection(0, 1);
					net.resistance(2, 3, kInputResistance);
				}
				else if (m_kind == Keys::kMultimeter)
				{
					// Pins COM (0), V/ohm (1), A (2).
					if (m_mode == Amps)
						m_element = net.connection(2, 0);
					else if (ohmmeter() && m_testing)
					{
						const int inner = net.internalNode();
						net.voltageSource(inner, 0, kTestVoltage);
						net.resistance(inner, 1, kTestResistance);
					}
					else
						net.resistance(1, 0, kInputResistance);
				}
				else
					net.resistance(0, 1, kInputResistance);
			}

			void update(StepContext& ctx) override
			{
				bool continuity = false;
				if (m_kind == Keys::kAmmeter)
					m_value = reading(ctx.current(m_element));
				else if (m_kind == Keys::kWattmeter)
				{
					const NetworkSolver::Value volts = across(ctx, 2, 3);
					const NetworkSolver::Value amps = ctx.current(m_element);
					m_value = volts.dc * amps.dc + (volts.ac * std::conj(amps.ac)).real();
				}
				else if (m_kind != Keys::kMultimeter)
					m_value = reading(across(ctx, 0, 1));
				else if (m_mode == VoltsDc)
					m_value = across(ctx, 1, 0).dc;
				else if (m_mode == VoltsAc)
					m_value = std::abs(across(ctx, 1, 0).ac);
				else if (m_mode == Amps)
					m_value = reading(ctx.current(m_element));
				else
					continuity = measureResistance(ctx);
				if (m_live && !ohmmeter())
				{
					m_live = false;
					ctx.clear(kOhmmeterLive);
				}
				ctx.setSignal(Keys::kValue, m_value);
				ctx.setSignal(Keys::kUnit, unit());
				ctx.setSignal(Keys::kContinuity, continuity);
			}

		private:
			static Mode modeOf(double value)
			{
				const int mode = int(std::lround(value));
				return mode >= VoltsDc && mode <= Continuity ? Mode(mode) : VoltsDc;
			}

			bool ohmmeter() const
			{
				return m_kind == Keys::kMultimeter && (m_mode == Ohms || m_mode == Continuity);
			}

			QString unit() const
			{
				if (m_kind == Keys::kAmmeter || (m_kind == Keys::kMultimeter && m_mode == Amps))
					return QStringLiteral("A");
				if (m_kind == Keys::kWattmeter)
					return QStringLiteral("W");
				if (ohmmeter())
					return QString(QChar(0x03a9));
				return QStringLiteral("V");
			}

			// Ohm and continuity: checks for voltage, then reads with the test source (see the class). True while the
			// reading is below the continuity limit in mode continuity.
			bool measureResistance(StepContext& ctx)
			{
				const NetworkSolver::Value volts = across(ctx, 1, 0);
				if (!m_testing)
				{
					const double present = std::abs(volts.dc) + std::abs(volts.ac);
					if (present > kLiveVoltage)
					{
						m_value = QString();
						if (!m_live)
							ctx.raise(kOhmmeterLive, { QString::number(present, 'g', 3) });
						m_live = true;
						return false;
					}
					if (m_live)
						ctx.clear(kOhmmeterLive);
					m_live = false;
					m_testing = true;	// the test source from the next step on
					ctx.markDirty();
					return m_continuity;
				}
				const double v = volts.dc;
				const bool energised = std::abs(volts.ac) > 1e-9 || v < -1e-9 || v > kTestVoltage + 1e-9;
				const bool changed = m_accepted && std::abs(v - m_acceptedVolts) > 1e-9 * std::max(1.0, std::abs(v));
				if (energised || changed)
				{
					m_testing = false;	// check the terminals again; the shown value stays meanwhile
					m_accepted = false;
					ctx.markDirty();
					return m_continuity;
				}
				if (!m_accepted)
				{
					m_accepted = true;
					m_acceptedVolts = v;
					const double drop = kTestVoltage - v;
					const double ohm = drop > 0 ? v * kTestResistance / drop : kOverRange * 2;
					if (ohm > kOverRange)
						m_value = QStringLiteral("OL");
					else
						m_value = std::max(ohm, 0.0);
					m_continuity = m_mode == Continuity && ohm < kContinuityLimit;
				}
				return m_continuity;
			}

			QString m_kind;
			Mode m_mode;
			int m_element = -1;
			SignalValue m_value = QString();
			bool m_testing = false;		// ohmmeter: the test source is on
			bool m_accepted = false;	// ohmmeter: m_value is the reading at m_acceptedVolts
			double m_acceptedVolts = 0;
			bool m_continuity = false;
			bool m_live = false;		// runtime.ohmmeterLive is raised
		};
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createInstrument(const RuntimeModel::Component& component)
	{
		return std::make_unique<Instrument>(component);
	}
}
