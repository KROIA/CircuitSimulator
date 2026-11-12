// @file AppTheme.h
// @brief The app theme (T-050; 06-ui-layout section 4, A15): dark or light, following the system's colour scheme by
// default or fixed by the user; the application palette, the view.theme command and the View > Theme actions.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/CommandRegistry.h"
#include "render/Theme.h"
#include <QList>
#include <QObject>
#include <QPalette>

class QAction;

namespace CircuitSimulator
{
	class ActionHub;

	// Holds the chosen ThemeMode and applies it to the application: the platform's colour scheme
	// (QStyleHints::setColorScheme, so the native style and the title bars follow) and an application palette built
	// from the sheet's token table, so the panels match the sheet. In System mode a change of the system's scheme
	// switches along. Emits changed() when the resolved kind changes; the window passes it on to its sheet views and
	// its own style sheets.
	// The mode is stored in QSettings (user scope, organisation and application "CircuitSimulator"), key
	// "appearance/theme" = "system" | "light" | "dark". T-052 moves it into the app settings dialog.
	class CIRCUIT_SIMULATOR_API AppTheme : public QObject
	{
		Q_OBJECT
	public:
		static constexpr const char* kSettingsKey = "appearance/theme";

		// Reads the stored mode (System when there is none) and applies it.
		explicit AppTheme(QObject* parent = nullptr);
		~AppTheme() override;

		ThemeMode mode() const { return m_mode; }
		// Stores the mode and applies it.
		void setMode(ThemeMode mode);
		// The resolved sheet theme: Light or Dark.
		Theme::Kind kind() const { return m_kind; }

		// The application palette of a sheet theme (Light or Dark; Print gives Light's).
		static QPalette palette(Theme::Kind kind);

	signals:
		void changed(Theme::Kind kind);
		void modeChanged(ThemeMode mode);

	private:
		void apply(bool force);

		ThemeMode m_mode = ThemeMode::System;
		Theme::Kind m_kind = Theme::Kind::Light;
		bool m_applying = false;
	};

	// Adds view.theme to `registry` (edit and simulation mode; absent in the CLI):
	//   view.theme {mode?: system|light|dark} -> the mode's name; without `mode` it steps system -> light -> dark.
	// A bad mode fails with command.badArgument.
	CIRCUIT_SIMULATOR_API void addThemeCommands(CommandRegistry& registry, AppTheme& theme);

	// The View > Theme actions "System", "Light", "Dark" (object names "view.theme.<mode>", own icons), checkable and
	// exclusive, following the theme's mode; a trigger runs view.theme through `hub`. Owned by `parent`.
	CIRCUIT_SIMULATOR_API QList<QAction*> createThemeActions(ActionHub& hub, AppTheme& theme, QObject* parent);
}
