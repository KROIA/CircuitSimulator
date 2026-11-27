// @file LogicValue.h
// @brief The value of a logic net or pin (T-197, D-065 Q2/Q3): bit 0/1, int32, real, X (undefined) and Z (high
// impedance); what an input reads, the resolution of several drivers (X on a clash) and the conversion to a signal value.
#pragma once

#include "model/Definition.h"
#include <cmath>
#include <cstdint>
#include <vector>

namespace CircuitSimulator
{
	// One logic value. A net without a driver, or with Z drivers only, is Z; a conflict or an undefined result is X.
	// Pin types (bit, int, real) are checked at compile (compile.logicTypeMismatch), so a value carries its kind and the
	// engine does not convert between kinds.
	struct LogicValue
	{
		enum class Kind : std::uint8_t
		{
			Z,		// high impedance: no driver (the default)
			X,		// undefined: conflict, X propagated, division by zero
			Bit,
			Int,	// 32-bit signed (DINT): two's-complement wrap on overflow
			Real	// double (LREAL)
		};

		Kind kind = Kind::Z;
		std::int32_t integer = 0;	// Bit: 0 or 1; Int: the value
		double real = 0;			// Real: the value

		static LogicValue z() { return {}; }
		static LogicValue x() { return { Kind::X, 0, 0 }; }
		static LogicValue bit(bool on) { return { Kind::Bit, on ? 1 : 0, 0 }; }
		static LogicValue fromInt(std::int32_t value) { return { Kind::Int, value, 0 }; }
		static LogicValue fromReal(double value) { return { Kind::Real, 0, value }; }

		bool isZ() const { return kind == Kind::Z; }
		bool isX() const { return kind == Kind::X; }
		bool known() const { return kind != Kind::Z && kind != Kind::X; }

		// The value of a known bit (an int or real counts as 1 when it is not 0); false for X and Z.
		bool high() const
		{
			switch (kind)
			{
			case Kind::Bit:
			case Kind::Int:
				return integer != 0;
			case Kind::Real:
				return real != 0;
			default:
				return false;
			}
		}

		// Exact: a real compares by value, and NaN equals NaN (so a NaN does not raise an event at every delta cycle).
		bool operator==(const LogicValue& other) const
		{
			if (kind != other.kind)
				return false;
			if (kind == Kind::Real)
				return real == other.real || (std::isnan(real) && std::isnan(other.real));
			return integer == other.integer;
		}
		bool operator!=(const LogicValue& other) const { return !(*this == other); }
	};

	namespace Logic
	{
		// What an input reads (D-065 Q2): Z as 0 of the net's type (a pull-down, like a PLC input); X and known values as
		// they are. `type` is Keys::kBit, kInt or kReal.
		inline LogicValue read(const LogicValue& value, const QString& type)
		{
			if (!value.isZ())
				return value;
			if (type == QLatin1String("int"))
				return LogicValue::fromInt(0);
			if (type == QLatin1String("real"))
				return LogicValue::fromReal(0);
			return LogicValue::bit(false);
		}

		// The value of a net from its drivers (D-065 Q3): Z drivers do not count; none left gives Z; one known value or
		// several equal ones give that value; an X driver gives X; two different known values give X and set `conflict`.
		inline LogicValue resolve(const LogicValue* drivers, std::size_t count, bool* conflict = nullptr)
		{
			LogicValue result;
			bool undefined = false;
			bool clash = false;
			for (std::size_t k = 0; k < count; ++k)
			{
				const LogicValue& driver = drivers[k];
				if (driver.isZ())
					continue;
				if (driver.isX())
					undefined = true;
				else if (result.isZ())
					result = driver;
				else if (result != driver)
					clash = true;
			}
			if (conflict)
				*conflict = clash;
			return undefined || clash ? LogicValue::x() : result;
		}

		inline LogicValue resolve(const std::vector<LogicValue>& drivers, bool* conflict = nullptr)
		{
			return resolve(drivers.data(), drivers.size(), conflict);
		}

		// The frame value (D-065 Q2): bool for a bit, double for int and real, the texts "X" and "Z".
		inline LiteralValue toSignal(const LogicValue& value)
		{
			switch (value.kind)
			{
			case LogicValue::Kind::Bit:
				return value.integer != 0;
			case LogicValue::Kind::Int:
				return double(value.integer);
			case LogicValue::Kind::Real:
				return value.real;
			case LogicValue::Kind::X:
				return QStringLiteral("X");
			case LogicValue::Kind::Z:
			default:
				return QStringLiteral("Z");
			}
		}
	}
}
