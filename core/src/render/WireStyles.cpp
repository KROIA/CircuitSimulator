// @file WireStyles.cpp
// @brief The wire styles per signal type: defaults, the process-wide current styles, colours and dash patterns.
#include "render/WireStyles.h"
#include "model/Keys.h"
#include <mutex>

namespace CircuitSimulator
{
	namespace
	{
		std::mutex& stylesMutex()
		{
			static std::mutex mutex;
			return mutex;
		}

		WireStyles& stored()
		{
			static WireStyles styles = defaultWireStyles();
			return styles;
		}
	}

	const WireStyle& WireStyles::of(const QString& type) const
	{
		if (type == Keys::kInt)
			return integer;
		if (type == Keys::kReal)
			return real;
		return bit;
	}

	WireStyle& WireStyles::of(const QString& type)
	{
		return const_cast<WireStyle&>(static_cast<const WireStyles&>(*this).of(type));
	}

	WireStyles defaultWireStyles()
	{
		WireStyles styles;
		styles.bit = { QColor(), 1.4, WirePattern::Solid };
		styles.integer = { QColor(), 1.8, WirePattern::Dash };
		styles.real = { QColor(), 1.8, WirePattern::DashDot };
		return styles;
	}

	WireStyles currentWireStyles()
	{
		const std::lock_guard<std::mutex> lock(stylesMutex());
		return stored();
	}

	void setWireStyles(const WireStyles& styles)
	{
		const std::lock_guard<std::mutex> lock(stylesMutex());
		stored() = styles;
	}

	QColor themeWireColour(const Theme& theme, const QString& type)
	{
		if (type == Keys::kInt)
			return theme.intWire;
		if (type == Keys::kReal)
			return theme.realWire;
		return theme.bitWire;
	}

	QColor wireColour(const WireStyles& styles, const Theme& theme, const QString& type)
	{
		const QColor& chosen = styles.of(type).colour;
		return chosen.isValid() ? chosen : themeWireColour(theme, type);
	}

	QList<qreal> wireDashes(WirePattern pattern)
	{
		switch (pattern)
		{
		case WirePattern::Dash:
			return { 4, 2 };
		case WirePattern::Dot:
			return { 1, 2 };
		case WirePattern::DashDot:
			return { 4, 2, 1, 2 };
		case WirePattern::Solid:
			break;
		}
		return {};
	}

	QString wirePatternName(WirePattern pattern)
	{
		switch (pattern)
		{
		case WirePattern::Dash:
			return QStringLiteral("dash");
		case WirePattern::Dot:
			return QStringLiteral("dot");
		case WirePattern::DashDot:
			return QStringLiteral("dashDot");
		case WirePattern::Solid:
			break;
		}
		return QStringLiteral("solid");
	}

	std::optional<WirePattern> wirePatternFromName(const QString& name)
	{
		for (const WirePattern pattern : { WirePattern::Solid, WirePattern::Dash, WirePattern::Dot, WirePattern::DashDot })
			if (name.compare(wirePatternName(pattern), Qt::CaseInsensitive) == 0)
				return pattern;
		return std::nullopt;
	}
}
