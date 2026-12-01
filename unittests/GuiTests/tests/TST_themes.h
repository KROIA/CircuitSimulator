// @file TST_themes.h
// @brief Tests of the app theme (T-050): view.theme and the View > Theme buttons switch the sheet view's paper and
// the panels' palette, the choice is the application setting appearance/theme (AppSettingsStore, T-052); the
// settings dialog and AppSettingsStore::setTheme switch the theme and the ribbon buttons follow. The settings folder
// is the temporary one of GuiTests/main.cpp; the theme is set back at the end. The style is Fusion and draws the
// widgets from the theme's palette (T-214). No sleeps; synthetic input only.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "RibbonWidget.h"
#include "TST_settings.h"
#include "ForeignInputGuard.h"
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
#include <QStyleHints>
#include <QTabBar>

namespace ThemesTestHelpers
{
	using namespace CircuitSimulator;

	// The theme as written to settings.json.
	inline QString storedMode()
	{
		return SettingsTestHelpers::settingsFile().value("appearance").toObject().value("theme").toObject().value("selected").toString();
	}

	// Puts the theme setting back when the test ends, also on a failed assertion.
	struct StoredModeGuard
	{
		QString original = AppSettingsStore::instance().theme();
		~StoredModeGuard() { AppSettingsStore::instance().setTheme(original); }
	};

	// The combo box of the settings dialog's row labelled `label`.
	inline QComboBox* comboOf(QWidget* dialog, const QString& label)
	{
		for (QLabel* text : dialog->findChildren<QLabel*>())
			if (text->text() == label && text->isVisible() && text->parentWidget())
				return text->parentWidget()->findChild<QComboBox*>();
		return nullptr;
	}

	// A pixel of the view as drawn now; with no project open the view is all paper. The view takes no focus, so no
	// keyboard cursor is drawn (I-025).
	inline QColor viewPixel(SheetView& view)
	{
		view.setFocusPolicy(Qt::NoFocus);
		view.clearFocus();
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
		ADD_TEST(TST_themes::settingsDialogSwitchesTheme);
		ADD_TEST(TST_themes::fusionStyleFollowsPalette);
	}

private:
	TEST_FUNCTION(switchRepaintsViewAndPanels)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ThemesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard inputGuard;

		const StoredModeGuard guard;
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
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
		TEST_COMPARE(AppSettingsStore::instance().theme(), QStringLiteral("light"));
		TEST_COMPARE(storedMode(), QStringLiteral("light"));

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
		// The ribbon tabs' style sheet (RibbonWidget, from the palette) follows.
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

		TEST_COMPARE(AppSettingsStore::instance().theme(), QStringLiteral("system"));
	}

	// Appearance > Theme = Dark in the settings dialog: the view turns dark and the ribbon's Dark button is checked.
	// AppSettingsStore::setTheme("light") does the same for light.
	TEST_FUNCTION(settingsDialogSwitchesTheme)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ThemesTestHelpers;
		using namespace SettingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard inputGuard;

		const StoredModeGuard guard;
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		SheetView& view = window.sheetView();
		QAction* darkAction = window.findChild<QAction*>(QStringLiteral("view.theme.dark"));
		QAction* lightAction = window.findChild<QAction*>(QStringLiteral("view.theme.light"));
		TEST_ASSERT(darkAction && lightAction);
		if (!darkAction || !lightAction)
			return;
		TEST_ASSERT(window.session().run(QStringLiteral("view.theme"), { { "mode", QStringLiteral("light") } }).ok);
		QCoreApplication::processEvents();
		TEST_ASSERT(lightAction->isChecked() && !darkAction->isChecked());
		TEST_COMPARE(viewPixel(view), Theme::get(Theme::Kind::Light).bg);

		bool saved = false;
		UnitTest::Gui::onNextWindow("settingsDialog", [&saved](QWidget* dialog) {
			QComboBox* theme = showGroup(dialog, QStringLiteral("Appearance")) ? comboOf(dialog, QStringLiteral("Theme")) : nullptr;
			if (theme && UnitTest::Gui::selectComboText(theme, QStringLiteral("Dark")))
				saved = UnitTest::Gui::click(button(dialog, "save_pushButton"));
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.settings"))));
		TEST_ASSERT_M(saved, "the dialog shows the Theme row and saves");
		QCoreApplication::processEvents();
		TEST_COMPARE(AppSettingsStore::instance().theme(), QStringLiteral("dark"));
		TEST_ASSERT(window.appTheme().mode() == ThemeMode::Dark);
		TEST_ASSERT(darkAction->isChecked() && !lightAction->isChecked());
		TEST_ASSERT(view.theme() == Theme::Kind::Dark);
		TEST_COMPARE(viewPixel(view), Theme::get(Theme::Kind::Dark).bg);
		TEST_COMPARE(storedMode(), QStringLiteral("dark"));

		// The store directly (what the dialog's Save does too).
		AppSettingsStore::instance().setTheme(QStringLiteral("light"));
		QCoreApplication::processEvents();
		TEST_ASSERT(window.appTheme().mode() == ThemeMode::Light);
		TEST_ASSERT(lightAction->isChecked() && !darkAction->isChecked());
		TEST_COMPARE(viewPixel(view), Theme::get(Theme::Kind::Light).bg);
	}

	// T-214: the application style is Fusion (it draws from the palette on every Windows version), and line edits,
	// tab bars, push buttons and scroll bars get the dark palette's colours, then the light ones'. Message labels
	// (setMessageStyle) and the ribbon's tab widget follow the switch. Palette colours, not pixels.
	TEST_FUNCTION(fusionStyleFollowsPalette)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ThemesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard inputGuard;

		const StoredModeGuard guard;
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(QApplication::style() != nullptr);
		if (!QApplication::style())
			return;
		TEST_ASSERT_M(QApplication::style()->name().compare(QLatin1String("fusion"), Qt::CaseInsensitive) == 0,
					  QApplication::style()->name().toStdString());

		QWidget* panel = new QWidget(window.centralWidget());
		panel->setObjectName(QStringLiteral("t214.panel"));
		QLineEdit* edit = new QLineEdit(panel);
		QTabBar* tabs = new QTabBar(panel);
		tabs->addTab(QStringLiteral("A"));
		QPushButton* button = new QPushButton(QStringLiteral("B"), panel);
		QScrollBar* scroll = new QScrollBar(Qt::Vertical, panel);
		QLabel* error = new QLabel(QStringLiteral("E"), panel);
		setMessageStyle(error, MessageTone::Error);
		QWidget* ribbonTabs = window.ribbon().getTabWidget();

		for (const Theme::Kind kind : { Theme::Kind::Dark, Theme::Kind::Light })
		{
			const bool dark = kind == Theme::Kind::Dark;
			TEST_ASSERT(window.session().run(QStringLiteral("view.theme"), { { "mode", dark ? QStringLiteral("dark") : QStringLiteral("light") } }).ok);
			QCoreApplication::processEvents();
			const QPalette expected = AppTheme::palette(kind);
			const char* name = dark ? "dark" : "light";
			TEST_COMPARE(QApplication::palette().color(QPalette::Window), expected.color(QPalette::Window));
			TEST_ASSERT_M(edit->palette().color(QPalette::Base) == expected.color(QPalette::Base), name);
			TEST_ASSERT_M(edit->palette().color(QPalette::Text) == expected.color(QPalette::Text), name);
			TEST_ASSERT_M(tabs->palette().color(QPalette::Window) == expected.color(QPalette::Window), name);
			TEST_ASSERT_M(tabs->palette().color(QPalette::WindowText) == expected.color(QPalette::WindowText), name);
			TEST_ASSERT_M(button->palette().color(QPalette::Button) == expected.color(QPalette::Button), name);
			TEST_ASSERT_M(button->palette().color(QPalette::ButtonText) == expected.color(QPalette::ButtonText), name);
			TEST_ASSERT_M(scroll->palette().color(QPalette::Button) == expected.color(QPalette::Button), name);
			TEST_ASSERT_M(scroll->palette().color(QPalette::Window) == expected.color(QPalette::Window), name);
			// Dark text on light, light text on dark.
			TEST_ASSERT_M((expected.color(QPalette::Base).lightness() < 128) == dark, name);
			TEST_ASSERT_M((expected.color(QPalette::Text).lightness() >= 128) == dark, name);
			// The error label's colour and the ribbon's pane follow.
			TEST_ASSERT_M(error->styleSheet().contains(messageColour(MessageTone::Error, kind).name()), name);
			TEST_ASSERT_M(ribbonTabs->palette().color(QPalette::Window).rgb() == expected.color(QPalette::Window).rgb(),
						  std::string(name) + " ribbon " + ribbonTabs->palette().color(QPalette::Window).name().toStdString());
			TEST_ASSERT_M(ribbonTabs->styleSheet().contains(expected.color(QPalette::Window).name()), name);
			TEST_ASSERT_M(ribbonTabs->styleSheet().contains(expected.color(QPalette::Mid).name()), name);
			// The hovered tab: the app's full highlight on the tab bar.
			TEST_ASSERT_M(window.ribbon().getTabBar()->styleSheet().contains(expected.color(QPalette::Highlight).name()), name);
			TEST_ASSERT_M(window.ribbon().getTabBar()->styleSheet().contains(expected.color(QPalette::HighlightedText).name()), name);
		}
		TEST_ASSERT(messageColour(MessageTone::Error, Theme::Kind::Dark) != messageColour(MessageTone::Error, Theme::Kind::Light));
		TEST_ASSERT(messageColour(MessageTone::Warning, Theme::Kind::Dark) != messageColour(MessageTone::Warning, Theme::Kind::Light));
		delete panel;
	}
};

TEST_INSTANTIATE(TST_themes);
