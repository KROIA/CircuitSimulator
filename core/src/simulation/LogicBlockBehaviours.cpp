// @file LogicBlockBehaviours.cpp
// @brief The IEC 61131-3 function blocks of the logic library (T-199, D-065 Q1/Q2/Q4): timers (TON, TOF, TP), counters
// (CTU, CTD), flip-flops (SR, RS), edge detectors (R_TRIG, F_TRIG), comparisons, arithmetic and type conversions. Each is
// a logic part only: evaluate() is a pure function of the inputs and the committed state, commit() takes the state once
// per step, a running timer asks for the next step. Pins: the logic inputs in declared order, then the outputs in the
// order of behaviourLogicOutputs() (Behaviours.cpp).
#include "BehaviourSupport.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		const QString kDivisionByZero = QStringLiteral("runtime.logicDivisionByZero");
		constexpr std::int32_t kIntMax = std::numeric_limits<std::int32_t>::max();
		constexpr std::int32_t kIntMin = std::numeric_limits<std::int32_t>::min();

		// The logic pins of a block in declared order: its first two inputs (logic pins that are not outputs) and its first
		// two outputs; -1 where it has fewer.
		struct BlockPins
		{
			int inputs[2] = { -1, -1 };
			int outputs[2] = { -1, -1 };
		};

		BlockPins blockPins(const LogicContext& ctx)
		{
			BlockPins pins;
			int inputs = 0;
			int outputs = 0;
			for (int pin = 0; pin < ctx.pinCount(); ++pin)
			{
				if (!ctx.isLogic(pin))
					continue;
				if (ctx.isOutput(pin))
				{
					if (outputs < 2)
						pins.outputs[outputs++] = pin;
				}
				else if (inputs < 2)
					pins.inputs[inputs++] = pin;
			}
			return pins;
		}

		// A bit input of a stateful block: 1 only for a known 1; X, Z, an open input and a missing pin read 0.
		bool bitAt(const LogicContext& ctx, int pin)
		{
			return pin >= 0 && ctx.input(pin).high();
		}

		// A value input (Z as 0 of the net's type, X as X); a missing pin reads bit 0.
		LogicValue valueAt(const LogicContext& ctx, int pin)
		{
			return pin >= 0 ? ctx.input(pin) : LogicValue::bit(false);
		}

		void drive(LogicContext& ctx, int pin, const LogicValue& value)
		{
			if (pin >= 0)
				ctx.output(pin, value);
		}

		// Two's-complement wrap to 32 bits (D-065 Q2: int overflows like a PLC's DINT).
		std::int32_t wrapped(std::int64_t value)
		{
			return std::int32_t(std::uint32_t(std::uint64_t(value)));
		}

		// A counter preset as a whole number: rounded half away from zero, clamped to the int range (NaN: 0).
		std::int32_t presetCount(double value)
		{
			if (std::isnan(value))
				return 0;
			return std::int32_t(std::clamp(std::round(value), double(kIntMin), double(kIntMax)));
		}

		// A known int or real as a double (a bit as 0 or 1).
		double realOf(const LogicValue& value)
		{
			return value.kind == LogicValue::Kind::Real ? value.real : double(value.integer);
		}

		// A timer (`kind` ton, tof or tp; IEC 61131-3), its preset PT = `preset` s (tunable, 5 s by default), counted in whole
		// steps: the elapsed time grows by dt at the commit of every step it runs, so ET reads n x dt in the n-th step after
		// the start and Q switches in the step in which ET reaches PT (PT / dt steps after the start).
		//   ton  Q rises PT after IN rose and falls with IN; ET counts from 0 while IN is 1 and stays at PT; 0 while IN is 0.
		//   tof  Q is 1 while IN is 1 and falls PT after IN fell; ET counts from 0 after the fall and stays at PT until IN
		//        rises again (0 then).
		//   tp   a rising IN while no pulse runs starts a pulse: Q is 1 for PT whatever IN does (not retriggerable); ET counts
		//        from 0 during the pulse and then stays at PT while IN is 1, 0 once IN is 0.
		// A PT changed while running acts at once: lowered to or below ET, the timer is done in that step (ET = PT); raised,
		// it counts on. A done TON or a timed-out TOF keeps Q (and ET) when PT changes afterwards. An X input reads 0.
		class Timer : public BehaviourOf<Timer>, public LogicPart
		{
		public:
			enum class Kind
			{
				Ton,
				Tof,
				Tp
			};

			static constexpr double defaultPreset = 5.0;	// s (C7)

			explicit Timer(const RuntimeModel::Component& component)
				: m_kind(kindOf(text(component, Keys::kKind, Keys::kTon)))
				, m_preset(number(component, Keys::kPreset, defaultPreset))
			{}

			void update(StepContext&) override {}

			bool setParameter(const QString& key, const LiteralValue& value) override
			{
				const double* number = std::get_if<double>(&value);
				if (key != Keys::kPreset || !number)
					return false;
				m_preset = *number;
				return true;
			}

			void evaluate(LogicContext& ctx) const override
			{
				const BlockPins pins = blockPins(ctx);
				const bool in = bitAt(ctx, pins.inputs[0]);
				const double pt = preset();
				bool q = false;
				double et = 0;
				switch (m_kind)
				{
				case Kind::Ton:
					if (!in)
						break;
					if (m_done)
					{
						q = true;
						et = m_elapsed;
					}
					else
					{
						q = reached();
						et = q ? pt : m_elapsed;
					}
					break;
				case Kind::Tof:
					if (in)
						q = true;
					else if (m_active)
					{
						q = !reached();
						et = q ? m_elapsed : pt;
					}
					else
						et = m_elapsed;
					break;
				case Kind::Tp:
					if (m_active && !reached())
					{
						q = true;
						et = m_elapsed;
					}
					else if (startsPulse(in))
						q = true;
					else
						et = in ? std::min(m_elapsed, pt) : 0.0;
					break;
				}
				drive(ctx, pins.outputs[0], LogicValue::bit(q));
				drive(ctx, pins.outputs[1], LogicValue::fromReal(et));
			}

			void commit(LogicContext& ctx) override
			{
				const bool in = bitAt(ctx, blockPins(ctx).inputs[0]);
				const double pt = preset();
				switch (m_kind)
				{
				case Kind::Ton:
					if (!in)
					{
						m_elapsed = 0;
						m_done = false;
					}
					else if (!m_done)
						count(ctx, m_done, true, pt);
					break;
				case Kind::Tof:
					if (in)
					{
						m_active = true;
						m_elapsed = 0;
					}
					else if (m_active)
						count(ctx, m_active, false, pt);
					break;
				case Kind::Tp:
					if (m_active && !reached())
					{
						m_elapsed += ctx.dt();
						ctx.wakeNextStep();
					}
					else if (startsPulse(in))
					{
						m_active = true;
						m_elapsed = ctx.dt();	// ET was 0 in this step
						ctx.wakeNextStep();
					}
					else
					{
						if (m_active)
						{
							m_active = false;
							m_elapsed = std::min(m_elapsed, pt);
						}
						if (!in)
							m_elapsed = 0;
					}
					m_lastIn = in;
					break;
				}
			}

		private:
			static Kind kindOf(const QString& kind)
			{
				if (kind == Keys::kTof)
					return Kind::Tof;
				if (kind == Keys::kTp)
					return Kind::Tp;
				return Kind::Ton;
			}

			// PT in s, not below 0 (NaN: 0).
			double preset() const
			{
				return std::isnan(m_preset) ? 0.0 : std::max(m_preset, 0.0);
			}

			bool reached() const { return m_elapsed >= preset() - kEpsilon; }

			bool startsPulse(bool in) const { return in && !m_lastIn && preset() > kEpsilon; }

			// One step of a running TON or TOF: when ET has reached PT, `state` becomes `done` and ET stays at PT; else ET
			// grows by dt and the timer runs again at the next step.
			void count(LogicContext& ctx, bool& state, bool done, double pt)
			{
				if (reached())
				{
					state = done;
					m_elapsed = pt;
				}
				else
				{
					m_elapsed += ctx.dt();
					ctx.wakeNextStep();
				}
			}

			Kind m_kind;
			double m_preset;
			double m_elapsed = 0;	// s: ET as committed
			bool m_done = false;	// ton: Q latched until IN falls
			bool m_active = false;	// tof: Q held after IN was 1 (timing after the fall); tp: a pulse runs
			bool m_lastIn = false;	// tp: IN at the last commit (rising edge)
		};

		// A counter (`kind` ctu or ctd; IEC 61131-3) with the preset PV = `preset` (tunable, 5 by default, rounded). It counts
		// rising edges of its first input, not levels (the input at the last commit is kept); CV (int) shows the new count in
		// the step of the edge.
		//   ctu  CU, R: R = 1 sets CV to 0 (R dominates); else a rising CU adds 1 while CV is below the int maximum.
		//        Q = CV >= PV.
		//   ctd  CD, LD: LD = 1 loads CV = PV (LD dominates); else a rising CD subtracts 1 while CV is above the int
		//        minimum. Q = CV <= 0 (so Q is 1 at the start, CV = 0).
		// An X input reads 0.
		class Counter : public BehaviourOf<Counter>, public LogicPart
		{
		public:
			static constexpr double defaultPreset = 5.0;	// C7

			explicit Counter(const RuntimeModel::Component& component)
				: m_up(text(component, Keys::kKind, Keys::kCtu) != Keys::kCtd)
				, m_preset(number(component, Keys::kPreset, defaultPreset))
			{}

			void update(StepContext&) override {}

			bool setParameter(const QString& key, const LiteralValue& value) override
			{
				const double* number = std::get_if<double>(&value);
				if (key != Keys::kPreset || !number)
					return false;
				m_preset = *number;
				return true;
			}

			void evaluate(LogicContext& ctx) const override
			{
				const BlockPins pins = blockPins(ctx);
				const std::int32_t count = next(ctx, pins);
				const bool q = m_up ? count >= presetCount(m_preset) : count <= 0;
				drive(ctx, pins.outputs[0], LogicValue::bit(q));
				drive(ctx, pins.outputs[1], LogicValue::fromInt(count));
			}

			void commit(LogicContext& ctx) override
			{
				const BlockPins pins = blockPins(ctx);
				m_count = next(ctx, pins);
				m_lastClock = bitAt(ctx, pins.inputs[0]);
			}

		private:
			std::int32_t next(const LogicContext& ctx, const BlockPins& pins) const
			{
				const bool edge = bitAt(ctx, pins.inputs[0]) && !m_lastClock;
				const bool second = bitAt(ctx, pins.inputs[1]);
				if (m_up)
				{
					if (second)
						return 0;
					return edge && m_count < kIntMax ? m_count + 1 : m_count;
				}
				if (second)
					return presetCount(m_preset);
				return edge && m_count > kIntMin ? m_count - 1 : m_count;
			}

			bool m_up;
			double m_preset;
			std::int32_t m_count = 0;	// CV as committed
			bool m_lastClock = false;	// CU or CD at the last commit
		};

		// A bistable (`kind` sr or rs; IEC 61131-3); the first input sets, the second resets, Q1 starts at `initialState`.
		//   sr  set-dominant:   Q1 = S1 OR (NOT R AND Q1)
		//   rs  reset-dominant: Q1 = NOT R1 AND (S OR Q1)
		// An X input reads 0.
		class FlipFlop : public BehaviourOf<FlipFlop>, public LogicPart
		{
		public:
			explicit FlipFlop(const RuntimeModel::Component& component)
				: m_setDominant(text(component, Keys::kKind, Keys::kSr) != Keys::kRs)
				, m_q(flag(component, Keys::kInitialState, false))
			{}

			void update(StepContext&) override {}

			void evaluate(LogicContext& ctx) const override
			{
				const BlockPins pins = blockPins(ctx);
				drive(ctx, pins.outputs[0], LogicValue::bit(next(ctx, pins)));
			}

			void commit(LogicContext& ctx) override
			{
				m_q = next(ctx, blockPins(ctx));
			}

		private:
			bool next(const LogicContext& ctx, const BlockPins& pins) const
			{
				const bool set = bitAt(ctx, pins.inputs[0]);
				const bool reset = bitAt(ctx, pins.inputs[1]);
				return m_setDominant ? set || (!reset && m_q) : !reset && (set || m_q);
			}

			bool m_setDominant;
			bool m_q;	// Q1 as committed
		};

		// An edge detector (`kind` rising: R_TRIG, falling: F_TRIG; IEC 61131-3): Q is 1 for the one step in which CLK rose
		// (fell) against its value at the last commit. Both start with CLK 0 as the last value, so R_TRIG sees a CLK of 1 in
		// the first step as a rising edge and F_TRIG does not fire at the start. An X input reads 0.
		class Edge : public BehaviourOf<Edge>, public LogicPart
		{
		public:
			explicit Edge(const RuntimeModel::Component& component)
				: m_rising(text(component, Keys::kKind, Keys::kRising) != Keys::kFalling)
			{}

			void update(StepContext&) override {}

			void evaluate(LogicContext& ctx) const override
			{
				const BlockPins pins = blockPins(ctx);
				const bool clock = bitAt(ctx, pins.inputs[0]);
				drive(ctx, pins.outputs[0], LogicValue::bit(m_rising ? clock && !m_last : !clock && m_last));
			}

			void commit(LogicContext& ctx) override
			{
				const bool clock = bitAt(ctx, blockPins(ctx).inputs[0]);
				if (clock != m_last)
				{
					m_last = clock;
					ctx.wakeNextStep();	// Q falls back to 0 at the next step
				}
			}

		private:
			bool m_rising;
			bool m_last = false;	// CLK at the last commit
		};

		// A comparison (`kind` gt, ge, eq, ne, le, lt; IEC 61131-3 GT ... LT) of IN1 with IN2 as `dataType` (int or real):
		// OUT is the bit IN1 > IN2, >=, =, <>, <=, <. A real EQ (NE) counts |IN1 - IN2| <= `tolerance` (1e-6 by default) as
		// equal; the other kinds compare exactly. An X input or a real NaN gives X.
		class Compare : public BehaviourOf<Compare>, public LogicPart
		{
		public:
			enum class Kind
			{
				Gt,
				Ge,
				Eq,
				Ne,
				Le,
				Lt
			};

			static constexpr double defaultTolerance = 1e-6;

			explicit Compare(const RuntimeModel::Component& component)
				: m_kind(kindOf(text(component, Keys::kKind, Keys::kGt)))
				, m_real(text(component, Keys::kDataType, Keys::kInt) == Keys::kReal)
				, m_tolerance(number(component, Keys::kTolerance, defaultTolerance))
			{}

			void update(StepContext&) override {}

			void evaluate(LogicContext& ctx) const override
			{
				const BlockPins pins = blockPins(ctx);
				drive(ctx, pins.outputs[0], result(valueAt(ctx, pins.inputs[0]), valueAt(ctx, pins.inputs[1])));
			}

		private:
			static Kind kindOf(const QString& kind)
			{
				if (kind == Keys::kGe)
					return Kind::Ge;
				if (kind == Keys::kEq)
					return Kind::Eq;
				if (kind == Keys::kNe)
					return Kind::Ne;
				if (kind == Keys::kLe)
					return Kind::Le;
				if (kind == Keys::kLt)
					return Kind::Lt;
				return Kind::Gt;
			}

			LogicValue result(const LogicValue& a, const LogicValue& b) const
			{
				if (!a.known() || !b.known())
					return LogicValue::x();
				int order = 0;	// -1, 0, 1: a below, equal to, above b
				if (m_real)
				{
					const double x = realOf(a);
					const double y = realOf(b);
					if (std::isnan(x) || std::isnan(y))
						return LogicValue::x();
					if (m_kind == Kind::Eq || m_kind == Kind::Ne)
					{
						const bool equal = x == y || std::abs(x - y) <= std::max(m_tolerance, 0.0);
						return LogicValue::bit(equal == (m_kind == Kind::Eq));
					}
					order = x < y ? -1 : x > y ? 1 : 0;
				}
				else
				{
					if (a.kind == LogicValue::Kind::Real || b.kind == LogicValue::Kind::Real)
						return LogicValue::x();
					order = a.integer < b.integer ? -1 : a.integer > b.integer ? 1 : 0;
				}
				switch (m_kind)
				{
				case Kind::Gt:
					return LogicValue::bit(order > 0);
				case Kind::Ge:
					return LogicValue::bit(order >= 0);
				case Kind::Eq:
					return LogicValue::bit(order == 0);
				case Kind::Ne:
					return LogicValue::bit(order != 0);
				case Kind::Le:
					return LogicValue::bit(order <= 0);
				case Kind::Lt:
				default:
					return LogicValue::bit(order < 0);
				}
			}

			Kind m_kind;
			bool m_real;
			double m_tolerance;
		};

		// Arithmetic (`kind` add, sub, mul, div; IEC 61131-3 ADD ... DIV) of IN1 and IN2 as `dataType` (int or real): OUT =
		// IN1 + IN2, -, x, /. int wraps on overflow (two's complement, D-065 Q2) and DIV truncates towards zero; real gives
		// X for a result that is not finite. DIV by zero gives X and reports runtime.logicDivisionByZero (warning, the
		// dividend) once each time the divisor becomes 0. An X input gives X.
		class Arithmetic : public BehaviourOf<Arithmetic>, public LogicPart
		{
		public:
			enum class Kind
			{
				Add,
				Sub,
				Mul,
				Div
			};

			explicit Arithmetic(const RuntimeModel::Component& component)
				: m_kind(kindOf(text(component, Keys::kKind, Keys::kAdd)))
				, m_real(text(component, Keys::kDataType, Keys::kInt) == Keys::kReal)
			{}

			void update(StepContext&) override {}

			void evaluate(LogicContext& ctx) const override
			{
				const BlockPins pins = blockPins(ctx);
				bool byZero = false;
				drive(ctx, pins.outputs[0], result(valueAt(ctx, pins.inputs[0]), valueAt(ctx, pins.inputs[1]), byZero));
			}

			void commit(LogicContext& ctx) override
			{
				const BlockPins pins = blockPins(ctx);
				const LogicValue dividend = valueAt(ctx, pins.inputs[0]);
				bool byZero = false;
				result(dividend, valueAt(ctx, pins.inputs[1]), byZero);
				if (byZero && !m_byZero)
				{
					const QString shown = dividend.kind == LogicValue::Kind::Real ? QString::number(dividend.real, 'g', 6) : QString::number(dividend.integer);
					ctx.report(kDivisionByZero, { shown });
				}
				m_byZero = byZero;
			}

		private:
			static Kind kindOf(const QString& kind)
			{
				if (kind == Keys::kSub)
					return Kind::Sub;
				if (kind == Keys::kMul)
					return Kind::Mul;
				if (kind == Keys::kDiv)
					return Kind::Div;
				return Kind::Add;
			}

			LogicValue result(const LogicValue& a, const LogicValue& b, bool& byZero) const
			{
				byZero = false;
				if (!a.known() || !b.known())
					return LogicValue::x();
				if (m_real)
				{
					const double x = realOf(a);
					const double y = realOf(b);
					double value = 0;
					switch (m_kind)
					{
					case Kind::Add:
						value = x + y;
						break;
					case Kind::Sub:
						value = x - y;
						break;
					case Kind::Mul:
						value = x * y;
						break;
					case Kind::Div:
						if (y == 0)
						{
							byZero = true;
							return LogicValue::x();
						}
						value = x / y;
						break;
					}
					return std::isfinite(value) ? LogicValue::fromReal(value) : LogicValue::x();
				}
				if (a.kind == LogicValue::Kind::Real || b.kind == LogicValue::Kind::Real)
					return LogicValue::x();
				const std::int64_t x = a.integer;
				const std::int64_t y = b.integer;
				switch (m_kind)
				{
				case Kind::Add:
					return LogicValue::fromInt(wrapped(x + y));
				case Kind::Sub:
					return LogicValue::fromInt(wrapped(x - y));
				case Kind::Mul:
					return LogicValue::fromInt(wrapped(x * y));
				case Kind::Div:
				default:
					if (y == 0)
					{
						byZero = true;
						return LogicValue::x();
					}
					return LogicValue::fromInt(wrapped(x / y));	// truncates; int minimum / -1 wraps to the minimum
				}
			}

			Kind m_kind;
			bool m_real;
			bool m_byZero = false;	// the divisor was 0 at the last commit (the event is reported once per occurrence)
		};

		// A type conversion (`kind`; IEC 61131-3): boolToInt (BOOL_TO_INT: 0 or 1), intToReal (INT_TO_REAL, exact) and
		// realToInt (REAL_TO_INT: rounded half away from zero; NaN, infinite or outside the int range gives X). An X input
		// gives X.
		class Convert : public BehaviourOf<Convert>, public LogicPart
		{
		public:
			enum class Kind
			{
				BoolToInt,
				IntToReal,
				RealToInt
			};

			explicit Convert(const RuntimeModel::Component& component)
				: m_kind(kindOf(text(component, Keys::kKind, Keys::kBoolToInt)))
			{}

			void update(StepContext&) override {}

			void evaluate(LogicContext& ctx) const override
			{
				const BlockPins pins = blockPins(ctx);
				drive(ctx, pins.outputs[0], result(valueAt(ctx, pins.inputs[0])));
			}

		private:
			static Kind kindOf(const QString& kind)
			{
				if (kind == Keys::kIntToReal)
					return Kind::IntToReal;
				if (kind == Keys::kRealToInt)
					return Kind::RealToInt;
				return Kind::BoolToInt;
			}

			LogicValue result(const LogicValue& in) const
			{
				if (!in.known())
					return LogicValue::x();
				switch (m_kind)
				{
				case Kind::BoolToInt:
					return LogicValue::fromInt(in.high() ? 1 : 0);
				case Kind::IntToReal:
					return LogicValue::fromReal(realOf(in));
				case Kind::RealToInt:
				default:
				{
					const double rounded = std::round(realOf(in));	// half away from zero
					if (!std::isfinite(rounded) || rounded < double(kIntMin) || rounded > double(kIntMax))
						return LogicValue::x();
					return LogicValue::fromInt(std::int32_t(rounded));
				}
				}
			}

			Kind m_kind;
		};
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createTimer(const RuntimeModel::Component& component)
	{
		return std::make_unique<Timer>(component);
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createCounter(const RuntimeModel::Component& component)
	{
		return std::make_unique<Counter>(component);
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createFlipFlop(const RuntimeModel::Component& component)
	{
		return std::make_unique<FlipFlop>(component);
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createEdge(const RuntimeModel::Component& component)
	{
		return std::make_unique<Edge>(component);
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createCompare(const RuntimeModel::Component& component)
	{
		return std::make_unique<Compare>(component);
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createArithmetic(const RuntimeModel::Component& component)
	{
		return std::make_unique<Arithmetic>(component);
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createConvert(const RuntimeModel::Component& component)
	{
		return std::make_unique<Convert>(component);
	}
}
