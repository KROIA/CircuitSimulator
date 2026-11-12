// @file Translations.cpp
// @brief installTranslators, removeTranslators, uiLanguage: the translators of the interface language (the app's, Qt's
// and the AppSettings library's).
#include "ui/Translations.h"
#include "AppSettings.h"
#include <QCoreApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>
#include <memory>
#include <vector>

namespace CircuitSimulator
{
	namespace
	{
		struct State
		{
			std::vector<std::unique_ptr<QTranslator>> translators;
			QString language;	// empty: none installed
		};

		State& state()
		{
			static State instance;
			return instance;
		}

		// Qt's own texts (standard buttons, context menus of line edits): the combined catalog windeployqt writes
		// (qt_<language>.qm), else the qtbase module; from the Qt installation or the deployed folder.
		std::unique_ptr<QTranslator> qtTranslator(const QString& language)
		{
			QStringList folders{ QLibraryInfo::path(QLibraryInfo::TranslationsPath) };
			if (QCoreApplication::instance())
				folders << QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
			for (const QString& folder : folders)
				for (const QString& catalog : { QStringLiteral("qt_"), QStringLiteral("qtbase_") })
				{
					auto translator = std::make_unique<QTranslator>();
					if (translator->load(catalog + language, folder))
						return translator;
				}
			return nullptr;
		}
	}

	bool installTranslators(const QString& language)
	{
		removeTranslators();
		State& current = state();
		current.language = language == QLatin1String("de") ? QStringLiteral("de") : QStringLiteral("en");

		bool found = false;
		auto app = std::make_unique<QTranslator>();
		if (app->load(QStringLiteral("CircuitSimulator_") + current.language, QString::fromLatin1(kTranslationsPrefix)))
		{
			QCoreApplication::installTranslator(app.get());
			current.translators.push_back(std::move(app));
			found = true;
		}
		if (auto qt = qtTranslator(current.language))
		{
			QCoreApplication::installTranslator(qt.get());
			current.translators.push_back(std::move(qt));
		}
		// The settings editor of AppSettings: German source texts, the library's own English translation.
		AppSettings::installTranslator(QLocale(current.language));
		return found;
	}

	void removeTranslators()
	{
		State& current = state();
		for (const std::unique_ptr<QTranslator>& translator : current.translators)
			QCoreApplication::removeTranslator(translator.get());
		current.translators.clear();
		current.language.clear();
		AppSettings::installTranslator(QLocale(QLocale::German));	// removes the library's translator
	}

	QString uiLanguage()
	{
		const QString& language = state().language;
		if (!language.isEmpty())
			return language;
		return QLocale().language() == QLocale::German ? QStringLiteral("de") : QStringLiteral("en");
	}
}
