// @file Quantity.cpp
// @brief parseQuantity: number, SI prefix and unit of a typed value.
#include "model/Quantity.h"
#include <QRegularExpression>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		// Factor of an SI prefix; nullopt when `c` is none. Micro: 'u', micro sign U+00B5 and Greek mu U+03BC.
		std::optional<double> prefixFactor(QChar c)
		{
			switch (c.unicode())
			{
			case 'p': return 1e-12;
			case 'n': return 1e-9;
			case 'u':
			case 0x00B5:
			case 0x03BC: return 1e-6;
			case 'm': return 1e-3;
			case 'k': return 1e3;
			case 'M': return 1e6;
			case 'G': return 1e9;
			default: return std::nullopt;
			}
		}

		bool isUnitText(const QString& text)
		{
			for (const QChar c : text)
				if (!c.isLetter() && c != QChar(0x03A9) && c != QChar(0x2126) && c != QChar(0x00B0) && c != QChar('%'))
					return false;
			return !text.isEmpty();
		}
	}

	std::optional<double> parseQuantity(const QString& text, const QString& unit)
	{
		static const QRegularExpression pattern(QStringLiteral("^\\s*([+-]?(?:\\d+(?:[.,]\\d*)?|[.,]\\d+)(?:[eE][+-]?\\d+)?)\\s*(\\S*)\\s*$"));
		const QRegularExpressionMatch match = pattern.match(text);
		if (!match.hasMatch())
			return std::nullopt;
		bool ok = false;
		const double number = match.captured(1).replace(QChar(','), QChar('.')).toDouble(&ok);
		if (!ok || !std::isfinite(number))
			return std::nullopt;

		const QString suffix = match.captured(2);
		double factor = 1.0;
		if (!suffix.isEmpty() && suffix != unit)
		{
			const std::optional<double> prefix = prefixFactor(suffix.front());
			const QString rest = suffix.mid(1);
			if (prefix && (rest.isEmpty() || (unit.isEmpty() ? isUnitText(rest) : rest == unit)))
				factor = *prefix;
			else if (!unit.isEmpty() || !isUnitText(suffix))
				return std::nullopt;
		}
		const double value = number * factor;
		return std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
	}
}
