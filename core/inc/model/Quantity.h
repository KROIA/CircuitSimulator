// @file Quantity.h
// @brief Number entry with SI prefixes, decimal comma or point and an optional unit (02 section 3, I4).
#pragma once

#include "CircuitSimulator_base.h"
#include <QString>
#include <optional>

namespace CircuitSimulator
{
	// Parses a value as typed by the user into the base unit: "4,7k" -> 4700, "24 V" -> 24, "100 ms" -> 0.1,
	// "-1.5e3" -> -1500. Accepted after the number, with optional spaces: an SI prefix p n µ/u m k M G, a unit, or
	// a prefix followed by a unit. With `unit` given, the only unit accepted is `unit`, and a text equal to `unit`
	// is never read as a prefix ("1 m" with unit "m" is one metre); without it any unit of letters, Ω, ° or % passes.
	// A number has one decimal separator at most (comma or point; no thousands separators).
	// Empty, malformed, non-finite or a wrong unit: nullopt.
	CIRCUIT_SIMULATOR_API std::optional<double> parseQuantity(const QString& text, const QString& unit = QString());
}
