// @file Theme.h
// @brief Colour and width tokens of the sheet (05-editor-architecture section 7): dark, light and print.
#pragma once

#include "CircuitSimulator_base.h"
#include <QColor>
#include <QString>
#include <optional>

namespace CircuitSimulator
{
	// Token -> colour. Dark and light are the web app's THEMES 1:1 (panel and border: its --panel and --border); print is
	// light on white without the grid.
	struct CIRCUIT_SIMULATOR_API Theme
	{
		enum class Kind
		{
			Dark,
			Light,
			Print
		};

		QColor bg;		// paper
		QColor desk;	// around the paper of a sheet with a format (T-104); print: white
		QColor grid;	// grid dots
		QColor ink;		// wires and symbols in edit mode
		QColor dead;	// wires and leads without a potential while simulating
		QColor fill;	// symbol body
		QColor label;	// tags and terminal designations
		QColor sel;		// selection
		QColor hl;		// highlight (linked parts)
		QColor plus;	// DC + ("plus")
		QColor m;		// DC 0 V ("M")
		QColor l1;		// phase L1 ("L1")
		QColor l2;		// phase L2 ("L2")
		QColor l3;		// phase L3 ("L3")
		QColor n;		// neutral ("N")
		QColor peG;		// protective earth, green stroke
		QColor peY;		// protective earth, yellow dashes
		QColor on;		// energised symbol
		QColor lamp;	// lit lamp
		QColor warn;	// warnings
		QColor flow;	// current-flow dots
		QColor panel;	// overlay panels on the sheet (legend)
		QColor border;	// their outline
		// Logic nets while simulating (T-201, D-065 Q6): a bit at 1, a bit at 0, an int or real net. X is drawn in
		// `warn`, Z dashed in `dead`. Each at least 3:1 against `bg` (TST_logicVisuals::themeContrast).
		QColor logicHigh;
		QColor logicLow;
		QColor logicData;
		// Logic wires in edit mode and on paper by signal type (T-233, D-072; render/WireStyles.h: the user's colour
		// comes first): bit, int, real. Distinct from each other and from ink, at least 3:1 against `bg`.
		QColor bitWire;
		QColor intWire;
		QColor realWire;
		double busWidth = 0.3;	// line width of a bus wire and a fan-out's bus bar, grid units (T-081)
		bool showGrid = true;

		static const Theme& get(Kind kind);

		// Colour of a potential label (L1, L2, L3, N, PE, M, DC+); invalid when the label has none.
		// PE gives peG; the yellow dashes are drawn on top by the renderer.
		QColor potential(const QString& label) const;
		// Colour of a symbol token, named as the fields above ("ink", "fill", "on", "lamp", "warn", ...); invalid
		// for "" and unknown tokens.
		QColor token(const QString& name) const;

		// Family of the bundled schematic font (Noto Sans regular and bold, OFL 1.1; D-039 Q4), loaded from the
		// resources on first use; the default sans-serif family when that fails. Needs a QGuiApplication.
		static QString fontFamily();
	};

	// The app theme the user chose (T-050): follow the system's colour scheme, or one fixed.
	enum class ThemeMode
	{
		System,
		Light,
		Dark
	};

	// The sheet theme of `mode`: Light or Dark. System takes `system` (QStyleHints::colorScheme), Light when the
	// system states no preference. Never Print: copy, print and export use that one directly (A15).
	CIRCUIT_SIMULATOR_API Theme::Kind resolveTheme(ThemeMode mode, Qt::ColorScheme system);
	// "system", "light", "dark": the view.theme argument and the stored setting.
	CIRCUIT_SIMULATOR_API QString themeModeName(ThemeMode mode);
	// The mode named by themeModeName() (case-insensitive); nullopt for any other text.
	CIRCUIT_SIMULATOR_API std::optional<ThemeMode> themeModeFromName(const QString& name);
}
