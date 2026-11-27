// @file LogicBehaviours.cpp
// @brief Behaviours of the logic domain (T-197, D-065): the gate (and, or, xor, not, nand, nor with any number of
// inputs) and the clock. Pure logic parts: no electrical pins and no signals; their outputs are the logic nets.
#include "BehaviourSupport.h"
#include <algorithm>
#include <cstdint>

namespace CircuitSimulator
{
	namespace
	{
		using namespace BehaviourSupport;

		// A logic gate (`kind` parameter, default and). Its inputs are every logic pin that is not an output, in declared
		// order; every output pin gets the result as a bit. and: 0 when an input is 0, else X when one is X, else 1;
		// or: 1 when an input is 1, else X when one is X, else 0; xor: X when an input is X, else the parity; not: the
		// first input negated (X stays X); nand and nor negate and and or. An input reads Z as 0; a gate without
		// inputs drives the result of zero inputs (and 1, or 0, xor 0, not X).
		class Gate : public BehaviourOf<Gate>, public LogicPart
		{
		public:
			enum class Kind
			{
				And,
				Or,
				Xor,
				Not,
				Nand,
				Nor
			};

			explicit Gate(const RuntimeModel::Component& component)
				: m_kind(kindOf(text(component, Keys::kKind, Keys::kAnd)))
			{}

			void update(StepContext&) override {}

			void evaluate(LogicContext& ctx) const override
			{
				bool anyZero = false;
				bool anyOne = false;
				bool anyX = false;
				bool parity = false;
				bool first = true;
				LogicValue firstInput = LogicValue::x();
				const int pins = ctx.pinCount();
				for (int pin = 0; pin < pins; ++pin)
				{
					if (!ctx.isLogic(pin) || ctx.isOutput(pin))
						continue;
					const LogicValue in = ctx.input(pin);
					if (first)
					{
						firstInput = in;
						first = false;
					}
					if (in.isX())
						anyX = true;
					else if (in.high())
					{
						anyOne = true;
						parity = !parity;
					}
					else
						anyZero = true;
				}

				LogicValue result;
				switch (m_kind)
				{
				case Kind::And:
				case Kind::Nand:
					result = anyZero ? LogicValue::bit(false) : anyX ? LogicValue::x() : LogicValue::bit(true);
					break;
				case Kind::Or:
				case Kind::Nor:
					result = anyOne ? LogicValue::bit(true) : anyX ? LogicValue::x() : LogicValue::bit(false);
					break;
				case Kind::Xor:
					result = anyX ? LogicValue::x() : LogicValue::bit(parity);
					break;
				case Kind::Not:
					result = firstInput.known() ? LogicValue::bit(!firstInput.high()) : LogicValue::x();
					break;
				}
				if ((m_kind == Kind::Nand || m_kind == Kind::Nor) && result.known())
					result = LogicValue::bit(!result.high());

				for (int pin = 0; pin < pins; ++pin)
					if (ctx.isOutput(pin))
						ctx.output(pin, result);
			}

		private:
			static Kind kindOf(const QString& kind)
			{
				if (kind == Keys::kOr)
					return Kind::Or;
				if (kind == Keys::kXor)
					return Kind::Xor;
				if (kind == Keys::kNot)
					return Kind::Not;
				if (kind == Keys::kNand)
					return Kind::Nand;
				if (kind == Keys::kNor)
					return Kind::Nor;
				return Kind::And;
			}

			Kind m_kind;
		};

		// A clock: its output is 1 for `duty` x `period` of every `period` (s, in whole steps: at least one step per
		// period), starting high at the first step. An optional logic input (EN) enables it; disabled, the output is 0
		// and the next enable starts a new period. Without an input it always runs. `period` and `duty` are tunable.
		class Clock : public BehaviourOf<Clock>, public LogicPart
		{
		public:
			static constexpr double defaultPeriod = 1.0;	// s
			static constexpr double defaultDuty = 0.5;

			explicit Clock(const RuntimeModel::Component& component)
				: m_period(number(component, Keys::kPeriod, defaultPeriod))
				, m_duty(number(component, Keys::kDuty, defaultDuty))
			{}

			void update(StepContext&) override {}

			bool setParameter(const QString& key, const LiteralValue& value) override
			{
				const double* number = std::get_if<double>(&value);
				if (!number)
					return false;
				if (key == Keys::kPeriod)
					m_period = *number;
				else if (key == Keys::kDuty)
					m_duty = *number;
				else
					return false;
				return true;
			}

			void evaluate(LogicContext& ctx) const override
			{
				const bool on = enabled(ctx);
				const std::int64_t period = periodSteps(ctx.dt());
				const bool high = on && m_ticks % period < highSteps(ctx.dt(), period);
				for (int pin = 0; pin < ctx.pinCount(); ++pin)
					if (ctx.isOutput(pin))
						ctx.output(pin, LogicValue::bit(high));
			}

			void commit(LogicContext& ctx) override
			{
				if (enabled(ctx))
				{
					m_ticks = (m_ticks + 1) % periodSteps(ctx.dt());
					ctx.wakeNextStep();
				}
				else
					m_ticks = 0;
			}

		private:
			static bool enabled(const LogicContext& ctx)
			{
				for (int pin = 0; pin < ctx.pinCount(); ++pin)
					if (ctx.isLogic(pin) && !ctx.isOutput(pin))
						return ctx.input(pin).high();
				return true;
			}

			std::int64_t periodSteps(double dt) const
			{
				const double steps = dt > 0 ? m_period / dt : 1;
				return steps >= 9e15 ? std::int64_t(9e15) : std::max<std::int64_t>(1, std::llround(steps));
			}

			std::int64_t highSteps(double dt, std::int64_t period) const
			{
				const double steps = dt > 0 ? std::clamp(m_duty, 0.0, 1.0) * m_period / dt : 0;
				return std::clamp<std::int64_t>(steps >= 9e15 ? period : std::llround(steps), 0, period);
			}

			double m_period;
			double m_duty;
			std::int64_t m_ticks = 0;	// steps into the current period
		};
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createGate(const RuntimeModel::Component& component)
	{
		return std::make_unique<Gate>(component);
	}

	std::unique_ptr<Behaviour> BehaviourSupport::createClock(const RuntimeModel::Component& component)
	{
		return std::make_unique<Clock>(component);
	}
}
