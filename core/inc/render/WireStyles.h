// @file WireStyles.h
// @brief The styles of typed logic wires (T-233, D-072): colour, width and pattern per signal type (bit, int, real),
// the application's choice (AppSettingsStore, group wireStyles) held for the renderer.
#pragma once

#include "render/Theme.h"
#include <QList>
#include <QString>
#include <optional>

namespace CircuitSimulator
{
	// The dash pattern of a logic wire.
	enum class WirePattern
	{
		Solid,
		Dash,
		Dot,
		DashDot
	};

	// How the wires of a logic net of one signal type are drawn. In edit mode (and on paper) in `colour`; while
	// simulating in the net's live colour (logicHigh, logicLow, logicData, ...). Width and pattern hold in both.
	struct WireStyle
	{
		static constexpr double kMinWidth = 0.5;	// pixels at 100 % (20 px per grid)
		static constexpr double kMaxWidth = 6.0;

		QColor colour;			// invalid: the theme's colour of the type (Theme::bitWire, intWire, realWire)
		double width = 1.4;		// pixels at 100 % zoom (20 px per grid), kMinWidth to kMaxWidth
		WirePattern pattern = WirePattern::Solid;

		bool operator==(const WireStyle& other) const
		{
			return colour == other.colour && width == other.width && pattern == other.pattern;
		}
	};

	struct WireStyles
	{
		WireStyle bit;
		WireStyle integer;
		WireStyle real;

		// The style of a signal type: "int" integer, "real" real, anything else bit.
		const WireStyle& of(const QString& type) const;
		WireStyle& of(const QString& type);
		bool operator==(const WireStyles& other) const
		{
			return bit == other.bit && integer == other.integer && real == other.real;
		}
	};

	// The defaults: bit solid at 1.4 px (the logic wire width of T-201), int dashed at 1.8 px, real dash-dotted at
	// 1.8 px; every colour the theme's (dark: cyan, orange, violet; light and print: darker shades of them).
	CIRCUIT_SIMULATOR_API WireStyles defaultWireStyles();
	// The styles the renderer draws with (process-wide; the defaults until setWireStyles). The app sets them from its
	// settings; CircuitSimCli and tests without settings draw the defaults.
	CIRCUIT_SIMULATOR_API WireStyles currentWireStyles();
	CIRCUIT_SIMULATOR_API void setWireStyles(const WireStyles& styles);

	// The colour of a logic wire of `type` in edit mode: the current style's colour, else the theme's for the type.
	CIRCUIT_SIMULATOR_API QColor wireColour(const WireStyles& styles, const Theme& theme, const QString& type);
	// The theme's colour of a type (bitWire, intWire, realWire; bit for an unknown type).
	CIRCUIT_SIMULATOR_API QColor themeWireColour(const Theme& theme, const QString& type);
	// The dash pattern of `pattern` in pen widths, for a flat-capped pen; empty for Solid.
	CIRCUIT_SIMULATOR_API QList<qreal> wireDashes(WirePattern pattern);
	// "solid", "dash", "dot", "dashDot": the stored setting value.
	CIRCUIT_SIMULATOR_API QString wirePatternName(WirePattern pattern);
	CIRCUIT_SIMULATOR_API std::optional<WirePattern> wirePatternFromName(const QString& name);
}
