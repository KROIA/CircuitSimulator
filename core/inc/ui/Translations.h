// @file Translations.h
// @brief The interface language (T-051; 06-ui-layout section 4): DE / EN translators of the app and of Qt, and the
// language the library texts (definition names, categories) are shown in.
#pragma once

#include "CircuitSimulator_base.h"
#include <QString>

namespace CircuitSimulator
{
	// The app's translations are embedded under kTranslationsPrefix as CircuitSimulator_<language>.qm (built from
	// core/translations/*.ts by qt_add_translations; refreshed with the update_translations target). The source
	// language of the app's texts is English. The settings editor of the AppSettings library has German source texts
	// and its own embedded English translation (AppSettings::installTranslator).
	inline const char* const kTranslationsPrefix = ":/i18n";

	// Installs the translators of `language` ("de" | "en"; anything else is "en") on the application: the app's own,
	// Qt's (qt_ or qtbase_<language>.qm from the Qt installation or the `translations` folder next to the executable)
	// and the AppSettings library's. Replaces the translators installed before. Call it before the first window and
	// AppSettingsStore::instance() are created: texts are translated when they are made, so a change takes effect at
	// the next start. False when the app's translation is missing (the interface stays English then; uiLanguage()
	// is set anyway).
	CIRCUIT_SIMULATOR_API bool installTranslators(const QString& language);
	// Removes the translators installed by installTranslators() (the AppSettings editor shows its German source
	// texts then); uiLanguage() falls back to the default.
	CIRCUIT_SIMULATOR_API void removeTranslators();
	// "de" or "en": the language passed to installTranslators(); before that (and after removeTranslators()) the
	// language of the default locale (QLocale()) when it is German, else "en". Library texts are shown in it, with
	// "en" as the fallback (localized()).
	CIRCUIT_SIMULATOR_API QString uiLanguage();

	// `text` with every '&' doubled (I-026): for a user's or a library's text (a name, a category) in a widget that
	// takes '&' as a mnemonic (buttons, tool buttons, menu and action texts, tab titles, group boxes, a QLabel with a
	// buddy, as QFormLayout::addRow(text, field) makes), so "Contactors & timers" shows its '&'. plainText() undoes it.
	inline QString mnemonicSafe(QString text)
	{
		return text.replace(QLatin1Char('&'), QStringLiteral("&&"));
	}
	inline QString plainText(QString mnemonicText)
	{
		return mnemonicText.replace(QStringLiteral("&&"), QStringLiteral("&"));
	}
}
