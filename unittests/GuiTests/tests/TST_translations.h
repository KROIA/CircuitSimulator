// @file TST_translations.h
// @brief The interface language (T-051): a window made with the German translators installed shows German ribbon
// tabs, command titles and library names (part actions, component browser); with the English ones it shows English again,
// the AppSettings editor's texts included. Every command of the window has a German title and description. Messages
// use the plural form of their count and translate the placeholder of an unknown definition kind (T-061). The
// translators are removed at the end.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QAction>
#include <QDockWidget>
#include <QTabWidget>
#include <QTranslator>
#include <QToolButton>

namespace TranslationsGuiTestHelpers
{
	using namespace CircuitSimulator;

	const QString kCoil = QStringLiteral("1410d0ad-08bc-54da-8118-09f866f5b249");

	// Removes the translators when the test ends, also after a failed assertion.
	struct TranslatorGuard
	{
		~TranslatorGuard() { removeTranslators(); }
	};

	// The tab bar text of the ribbon tab page with object name `tab`.
	inline QString ribbonTabText(const QString& tab)
	{
		QWidget* page = UnitTest::Gui::find<QWidget>(tab);
		QWidget* parent = page ? page->parentWidget() : nullptr;
		while (parent && !qobject_cast<QTabWidget*>(parent))
			parent = parent->parentWidget();
		QTabWidget* tabs = qobject_cast<QTabWidget*>(parent);
		return tabs ? tabs->tabText(tabs->indexOf(page)) : QString();
	}

	// The full name of a part's component browser tile.
	inline QString libraryText(MainWindow& window, const QString& definition)
	{
		QToolButton* tile = window.componentBrowser().tile(definition);
		return tile ? tile->property("name").toString() : QString();
	}

	// A section header of the component browser shows `text`.
	inline bool treeHas(MainWindow& window, const QString& text)
	{
		for (QToolButton* header : window.componentBrowser().findChildren<QToolButton*>())
			if (header->objectName().endsWith(QLatin1String(".header")) && header->text() == mnemonicSafe(text))	// '&' shown as it is (I-026)
				return true;
		return false;
	}

	inline QString actionText(MainWindow& window, const QString& name)
	{
		QAction* action = window.findChild<QAction*>(name);
		return action ? action->text() : QString();
	}
}

class TST_translations : public UnitTest::Test
{
	TEST_CLASS(TST_translations)
public:
	TST_translations()
		: Test("TST_translations")
	{
		ADD_TEST(TST_translations::germanThenEnglish);
		ADD_TEST(TST_translations::windowCommandsTranslated);
		ADD_TEST(TST_translations::messagePluralsAndPlaceholder);
	}

private:
	// "Phase loss: only %n winding(s) are live." picks its form from the count, in English and German.
	TEST_FUNCTION(messagePluralsAndPlaceholder)
	{
		TEST_START;
		using namespace TranslationsGuiTestHelpers;
		const TranslatorGuard guard;

		Diagnostic phase;
		phase.source = Diagnostic::Source::Runtime;
		phase.code = QStringLiteral("runtime.phaseMissing");
		Diagnostic unknown;
		unknown.source = Diagnostic::Source::Compile;
		unknown.code = QStringLiteral("compile.unknownDefinitionKind");
		unknown.arguments = QStringList{ QStringLiteral("script") };
		const auto phaseText = [&phase](int live)
		{
			phase.arguments = QStringList{ QString::number(live) };
			return MessagesPanel::messageText(phase, false);
		};

		TEST_ASSERT(installTranslators(QStringLiteral("en")));
		TEST_COMPARE(phaseText(1), QStringLiteral("Phase loss: only 1 winding is live."));
		TEST_COMPARE(phaseText(2), QStringLiteral("Phase loss: only 2 windings are live."));
		TEST_COMPARE(MessagesPanel::messageText(unknown, false),
					 QStringLiteral("Unknown definition kind \"script\": the part is kept, but this version cannot simulate it."));

		TEST_ASSERT(installTranslators(QStringLiteral("de")));
		TEST_COMPARE(phaseText(1), QStringLiteral("Phasenausfall: nur 1 Wicklung steht unter Spannung."));
		// The English pin rule of edit.badPinCount is shown in the UI language (I-024).
		Diagnostic pins;
		pins.source = Diagnostic::Source::Command;
		pins.code = QStringLiteral("edit.badPinCount");
		pins.arguments = QStringList{ QStringLiteral("Contact"), QStringLiteral("3"), QStringLiteral("even, at least 2") };
		TEST_COMPARE(MessagesPanel::messageText(pins, false),
					 QStringLiteral("Ein Bauteil mit dem Verhalten Contact kann nicht 3 Anschlüsse haben (erlaubt: gerade, mindestens 2)."));
		TEST_COMPARE(phaseText(2), QStringLiteral("Phasenausfall: nur 2 Wicklungen stehen unter Spannung."));
		TEST_COMPARE(MessagesPanel::messageText(unknown, false),
					 QStringLiteral("Unbekannte Definitionsart \"script\": das Bauteil bleibt erhalten, kann in dieser Version aber nicht simuliert werden."));
	}

	TEST_FUNCTION(germanThenEnglish)
	{
		TEST_START;
		using namespace TranslationsGuiTestHelpers;
		const TranslatorGuard guard;

		TEST_ASSERT(installTranslators(QStringLiteral("de")));
		TEST_COMPARE(uiLanguage(), QStringLiteral("de"));
		{
			MainWindow window;
			TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
			TEST_COMPARE(ribbonTabText(QStringLiteral("ribbon.tab.file")), QStringLiteral("Datei"));
			TEST_COMPARE(ribbonTabText(QStringLiteral("ribbon.tab.home")), QStringLiteral("Start"));
			TEST_COMPARE(ribbonTabText(QStringLiteral("ribbon.tab.insert")), QStringLiteral("Einfügen"));
			TEST_COMPARE(ribbonTabText(QStringLiteral("ribbon.tab.view")), QStringLiteral("Ansicht"));
			TEST_COMPARE(window.actionHub().action(QStringLiteral("file.open"))->text(), QStringLiteral("Öffnen"));
			TEST_COMPARE(window.actionHub().action(QStringLiteral("sim.start"))->text(), QStringLiteral("Simulation starten"));
			TEST_COMPARE(window.actionHub().action(QStringLiteral("edit.copyImage"))->text(), QStringLiteral("Als Bild kopieren"));
			// Library texts follow the language: the part action, the component browser's tile, category (T-161: one
			// level) and group, the dock title.
			TEST_COMPARE(actionText(window, QStringLiteral("tool.place.") + kCoil), QStringLiteral("Schütz- / Relaisspule"));
			TEST_COMPARE(libraryText(window, kCoil), QStringLiteral("Schütz- / Relaisspule"));
			TEST_ASSERT(treeHas(window, QStringLiteral("Schütze und Relais")));
			TEST_ASSERT(treeHas(window, QStringLiteral("Schalter und Taster")));
			TEST_ASSERT(!treeHas(window, QStringLiteral("Zeitrelais")));
			TEST_ASSERT(treeHas(window, QStringLiteral("Elektrik")));
			TEST_COMPARE(window.findChild<QDockWidget*>(QStringLiteral("dock.library"))->windowTitle(), QStringLiteral("Bauteilbrowser"));
			// Ids and object names stay untranslated.
			TEST_COMPARE(window.actionHub().action(QStringLiteral("file.open"))->objectName(), QStringLiteral("file.open"));
		}

		TEST_ASSERT(installTranslators(QStringLiteral("en")));
		TEST_COMPARE(uiLanguage(), QStringLiteral("en"));
		{
			MainWindow window;
			TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
			TEST_COMPARE(ribbonTabText(QStringLiteral("ribbon.tab.file")), QStringLiteral("File"));
			TEST_COMPARE(ribbonTabText(QStringLiteral("ribbon.tab.insert")), QStringLiteral("Insert"));
			TEST_COMPARE(window.actionHub().action(QStringLiteral("file.open"))->text(), QStringLiteral("Open"));
			TEST_COMPARE(window.actionHub().action(QStringLiteral("sim.start"))->text(), QStringLiteral("Start Simulation"));
			TEST_COMPARE(actionText(window, QStringLiteral("tool.place.") + kCoil), QStringLiteral("Contactor / relay coil"));
			TEST_COMPARE(libraryText(window, kCoil), QStringLiteral("Contactor / relay coil"));
			TEST_ASSERT(treeHas(window, QStringLiteral("Contactors and relays")));
			TEST_ASSERT(treeHas(window, QStringLiteral("Switches and pushbuttons")));
			TEST_ASSERT(treeHas(window, QStringLiteral("Electrical")));
		}
		// The AppSettings editor (German source texts) follows with the library's own translation.
		TEST_COMPARE(QCoreApplication::translate("UI_AppSettingsEditor", "Speichern"), QStringLiteral("Save"));
		TEST_ASSERT(installTranslators(QStringLiteral("de")));
		TEST_COMPARE(QCoreApplication::translate("UI_AppSettingsEditor", "Speichern"), QStringLiteral("Speichern"));
	}

	// The titles and descriptions of every command the window registers have a German text (context "Commands").
	TEST_FUNCTION(windowCommandsTranslated)
	{
		TEST_START;
		using namespace CircuitSimulator;

		QTranslator german;
		TEST_ASSERT(german.load(QStringLiteral("CircuitSimulator_de"), QString::fromLatin1(kTranslationsPrefix)));
		MainWindow window;
		QStringList missing;
		for (const CommandInfo& info : window.session().registry().all())
			for (const QString& text : { info.title, info.description })
				if (!text.isEmpty() && german.translate("Commands", text.toUtf8().constData()).isEmpty())
					missing << info.id + QStringLiteral(": ") + text;
		TEST_ASSERT_M(missing.isEmpty(), (missing.join(QStringLiteral(" | "))).toStdString());
	}
};

TEST_INSTANTIATE(TST_translations);
