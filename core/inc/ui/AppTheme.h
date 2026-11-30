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
#include <optional>

class QAction;
class QWidget;

namespace CircuitSimulator
{
	class ActionHub;

	// Holds the chosen ThemeMode and applies it to the application: the platform's colour scheme
	// (QStyleHints::setColorScheme, so the native style and the title bars follow) and an application palette built
	// from the sheet's token table, so the panels match the sheet. In System mode a change of the system's scheme
	// switches along. Emits changed() when the resolved kind changes; the window passes it on to its sheet views and
	// its own style sheets.
	// The mode is the application setting AppSettingsStore::theme() ("system" | "light" | "dark"; the settings
	// dialog's Appearance > Theme): read at construction, written by setMode(), and a change of the setting
	// (AppSettingsStore::themeChanged, also from the dialog) is applied at once.
	class CIRCUIT_SIMULATOR_API AppTheme : public QObject
	{
		Q_OBJECT
	public:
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

		// Makes Fusion the application style (T-214), in light and dark: unlike the platform styles (the
		// modern Windows style on Windows 10) it draws every widget from the palette. Nothing when Fusion is the
		// style already; an explicitly set application palette is set again afterwards (setStyle resets it). Called
		// by the constructor, so GuiTests get the style too, and by CircuitSim's main() right after the application.
		static void useFusionStyle();

		// Makes the app icon (T-217, tools/icon) the application's window icon, so the windows, the dialogs and the
		// taskbar show it: the PNGs of 16 to 256 px built in from icons.qrc (":/icons/app"). Called by CircuitSim's
		// main() and by the GuiTests' main().
		static void useAppIcon();

	signals:
		void changed(Theme::Kind kind);
		void modeChanged(ThemeMode mode);

	private:
		// Takes `mode` as the current one and applies it; nothing when it is the current one already.
		void applyMode(ThemeMode mode);
		void apply(bool force);

		ThemeMode m_mode = ThemeMode::System;
		Theme::Kind m_kind = Theme::Kind::Light;
		bool m_applying = false;
	};

	// Text colours of messages in dialogs and panels (T-214): an error red and a warning orange, each readable (at
	// least 4.5:1) on the Window and Base colours of the theme's palette.
	enum class MessageTone
	{
		Error,
		Warning
	};
	CIRCUIT_SIMULATOR_API QColor messageColour(MessageTone tone, Theme::Kind kind);
	// The colour for the current application palette: Dark's when its Window colour is dark.
	CIRCUIT_SIMULATOR_API QColor messageColour(MessageTone tone);
	// Gives `widget` the style sheet "color: <tone>; <extraStyle>" (only `extraStyle` without a tone) and sets it
	// again whenever AppTheme sets a new application palette, so the colour follows a theme switch.
	CIRCUIT_SIMULATOR_API void setMessageStyle(QWidget* widget, std::optional<MessageTone> tone, const QString& extraStyle = QString());

	// Adds view.theme to `registry` (edit and simulation mode; absent in the CLI):
	//   view.theme {mode?: system|light|dark} -> the mode's name; without `mode` it steps system -> light -> dark.
	// A bad mode fails with command.badArgument.
	CIRCUIT_SIMULATOR_API void addThemeCommands(CommandRegistry& registry, AppTheme& theme);

	// The View > Theme actions "System", "Light", "Dark" (object names "view.theme.<mode>", own icons), checkable and
	// exclusive, following the theme's mode; a trigger runs view.theme through `hub`. Owned by `parent`.
	CIRCUIT_SIMULATOR_API QList<QAction*> createThemeActions(ActionHub& hub, AppTheme& theme, QObject* parent);
}
