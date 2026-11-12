// @file TST_themes.h
// @brief Tests of the app theme (T-050): view.theme and the View > Theme buttons switch the sheet view's paper and
// the panels' palette, the choice is stored under appearance/theme. The stored choice of the user is restored at
// the end. No sleeps; synthetic input only.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "RibbonWidget.h"
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QSettings>
#include <QStyleHints>

namespace ThemesTestHelpers
{
	using namespace CircuitSimulator;

	// The stored theme setting (AppTheme's QSettings).
	inline QVariant storedMode()
	{
		const QSettings settings(QSettings::UserScope, QStringLiteral("CircuitSimulator"), QStringLiteral("CircuitSimulator"));
		return settings.value(QLatin1String(AppTheme::kSettingsKey));
	}

	// Puts the user's stored theme back when the test ends, also on a failed assertion.
	struct StoredModeGuard
	{
		QVariant original = storedMode();
		~StoredModeGuard()
		{
			QSettings settings(QSettings::UserScope, QStringLiteral("CircuitSimulator"), QStringLiteral("CircuitSimulator"));
			if (original.isValid())
				settings.setValue(QLatin1String(AppTheme::kSettingsKey), original);
			else
				settings.remove(QLatin1String(AppTheme::kSettingsKey));
		}
	};

	// A pixel of the view as drawn now; with no project open the view is all paper.
	inline QColor viewPixel(SheetView& view)
	{
		return view.grab().toImage().pixelColor(5, 5);
	}
}

class TST_themes : public UnitTest::Test
{
	TEST_CLASS(TST_themes)
public:
	TST_themes()
		: Test("TST_themes")
	{
		ADD_TEST(TST_themes::switchRepaintsViewAndPanels);
	}

private:
	TEST_FUNCTION(switchRepaintsViewAndPanels)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ThemesTestHelpers;

		const StoredModeGuard guard;
		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		SheetView& view = window.sheetView();
		QDockWidget* panel = window.findChild<QDockWidget*>(QStringLiteral("dock.messages"));
		TEST_ASSERT(panel != nullptr);
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.messages"), { { "visible", true } }).ok);
		const QColor lightWindow = AppTheme::palette(Theme::Kind::Light).color(QPalette::Window);
		const QColor darkWindow = AppTheme::palette(Theme::Kind::Dark).color(QPalette::Window);
		TEST_ASSERT(lightWindow != darkWindow);

		// Light through the command.
		CommandResult result = window.session().run(QStringLiteral("view.theme"), { { "mode", QStringLiteral("light") } });
		TEST_ASSERT(result.ok && result.data.toString() == QLatin1String("light"));
		QCoreApplication::processEvents();
		TEST_ASSERT(window.appTheme().mode() == ThemeMode::Light && window.appTheme().kind() == Theme::Kind::Light);
		TEST_ASSERT(view.theme() == Theme::Kind::Light);
		TEST_COMPARE(viewPixel(view), Theme::get(Theme::Kind::Light).bg);
		TEST_COMPARE(panel->palette().color(QPalette::Window), lightWindow);
		TEST_COMPARE(storedMode().toString(), QStringLiteral("light"));

		// Dark through the ribbon button; the checked button follows.
		QAbstractButton* darkButton = window.findChild<QAbstractButton*>(QStringLiteral("ribbon.view.theme.dark"));
		QAction* darkAction = window.findChild<QAction*>(QStringLiteral("view.theme.dark"));
		QAction* lightAction = window.findChild<QAction*>(QStringLiteral("view.theme.light"));
		TEST_ASSERT(darkButton && darkAction && lightAction);
		TEST_ASSERT(window.findChild<QAbstractButton*>(QStringLiteral("ribbon.view.theme.system")) != nullptr);
		TEST_ASSERT(lightAction->isChecked() && !darkAction->isChecked());
		TEST_ASSERT(UnitTest::Gui::triggerAction(darkAction));
		QCoreApplication::processEvents();
		TEST_ASSERT(window.appTheme().mode() == ThemeMode::Dark && darkAction->isChecked() && !lightAction->isChecked());
		TEST_ASSERT(view.theme() == Theme::Kind::Dark);
		TEST_COMPARE(viewPixel(view), Theme::get(Theme::Kind::Dark).bg);
		TEST_COMPARE(panel->palette().color(QPalette::Window), darkWindow);
		// The ribbon tabs' workaround style sheet (BUG-4) follows.
		TEST_ASSERT(window.ribbon().getTabWidget()->styleSheet().contains(darkWindow.name()));

		// A new window starts with the stored mode.
		{
			AppTheme again;
			TEST_ASSERT(again.mode() == ThemeMode::Dark);
		}

		// Without a mode it steps on (dark -> system); a bad mode is refused.
		result = window.session().run(QStringLiteral("view.theme"));
		TEST_ASSERT(result.ok && result.data.toString() == QLatin1String("system"));
		TEST_ASSERT(window.appTheme().mode() == ThemeMode::System);
		TEST_ASSERT(window.appTheme().kind() == resolveTheme(ThemeMode::System, QGuiApplication::styleHints()->colorScheme()));
		TEST_ASSERT(!window.session().run(QStringLiteral("view.theme"), { { "mode", QStringLiteral("print") } }).ok);

		// The user's choice back for the rest of the run (the guard restores the stored value).
		window.appTheme().setMode(themeModeFromName(guard.original.toString()).value_or(ThemeMode::System));
	}
};

TEST_INSTANTIATE(TST_themes);
