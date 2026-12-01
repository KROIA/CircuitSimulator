// @file TST_translations.h
// @brief The DE/EN translations (T-051): every text of the DE file is translated and finished; the EN file has the
// plural forms; the embedded .qm files match the .ts files; every command title and description of the core
// registry has a German text. The .ts files are read from the source tree (CS_CORE_DIR); refresh them with the
// update_translations target first.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QCoreApplication>
#include <QFile>
#include <QTranslator>
#include <QXmlStreamReader>
#include <string>
#include <vector>

namespace TranslationsTestHelpers
{
	struct Message
	{
		QString context;
		QString source;
		QString type;				// translation type attribute: "" (finished), "unfinished", "vanished", "obsolete"
		QStringList translations;	// one, or the numerus forms
		bool numerus = false;
	};

	inline std::vector<Message> readTs(const QString& path, bool* ok)
	{
		std::vector<Message> messages;
		QFile file(path);
		*ok = file.open(QIODevice::ReadOnly);
		if (!*ok)
			return messages;
		QXmlStreamReader xml(&file);
		QString context;
		Message current;
		while (!xml.atEnd())
		{
			xml.readNext();
			if (xml.isStartElement())
			{
				if (xml.name() == QLatin1String("context"))
					context.clear();
				else if (xml.name() == QLatin1String("name") && context.isEmpty())
					context = xml.readElementText();
				else if (xml.name() == QLatin1String("message"))
				{
					current = Message();
					current.context = context;
					current.numerus = xml.attributes().value(QLatin1String("numerus")) == QLatin1String("yes");
				}
				else if (xml.name() == QLatin1String("source"))
					current.source = xml.readElementText();
				else if (xml.name() == QLatin1String("translation"))
				{
					current.type = xml.attributes().value(QLatin1String("type")).toString();
					if (!current.numerus)
						current.translations << xml.readElementText();
				}
				else if (xml.name() == QLatin1String("numerusform"))
					current.translations << xml.readElementText();
			}
			else if (xml.isEndElement() && xml.name() == QLatin1String("message"))
				messages.push_back(current);
		}
		*ok = !xml.hasError() && !messages.empty();
		return messages;
	}

	inline QString tsPath(const char* language)
	{
		return QString::fromUtf8(CS_CORE_DIR) + QStringLiteral("/translations/CircuitSimulator_") + QString::fromLatin1(language)
			   + QStringLiteral(".ts");
	}

	inline bool finished(const Message& message)
	{
		if (!message.type.isEmpty() || message.translations.isEmpty())
			return false;
		for (const QString& text : message.translations)
			if (text.isEmpty())
				return false;
		return true;
	}

	inline std::string describe(const QStringList& problems)
	{
		return (QString::number(problems.size()) + QStringLiteral(" problem(s): ") + problems.mid(0, 20).join(QStringLiteral(" | ")))
			.toStdString();
	}
}

class TST_translations : public UnitTest::Test
{
	TEST_CLASS(TST_translations)
public:
	TST_translations()
		: Test("TST_translations")
	{
		ADD_TEST(TST_translations::germanComplete);
		ADD_TEST(TST_translations::englishPlurals);
		ADD_TEST(TST_translations::embeddedFilesMatch);
		ADD_TEST(TST_translations::commandTextsTranslated);
		ADD_TEST(TST_translations::pinRuleTextTranslated);
		ADD_TEST(TST_translations::behavioursQueryStaysEnglish);
		ADD_TEST(TST_translations::badPinCountArgumentEnglish);
	}

private:
	TEST_FUNCTION(germanComplete)
	{
		TEST_START;
		using namespace TranslationsTestHelpers;

		bool ok = false;
		const std::vector<Message> messages = readTs(tsPath("de"), &ok);
		TEST_ASSERT(ok);
		QStringList problems;
		for (const Message& message : messages)
			if (!finished(message))
				problems << message.context + QStringLiteral(": ") + message.source;
		TEST_ASSERT_M(problems.isEmpty(), describe(problems));
		// The app's own contexts are there (lupdate ran over core).
		const auto has = [&messages](const char* context, const char* source) {
			for (const Message& message : messages)
				if (message.context == QLatin1String(context) && message.source == QLatin1String(source))
					return true;
			return false;
		};
		TEST_ASSERT(has("CircuitSimulator::MainWindow", "Open a project, or an example through File > Open Example."));
		TEST_ASSERT(has("CircuitSimulator::WindowFeedback", "%1 failed"));	// T-226: failures and Check
		TEST_ASSERT(has("CircuitSimulator::WindowCommands", "New Block"));	// T-226: the window's own commands and actions
		TEST_ASSERT(has("CircuitSimulator::MainRibbon", "File"));	// T-226: the ribbon's texts
		TEST_ASSERT(has("Commands", "Start Simulation"));
		TEST_ASSERT(has("Commands", "Copy as Image"));
	}

	// English is the source language: only the plural forms (%n) need English texts.
	TEST_FUNCTION(englishPlurals)
	{
		TEST_START;
		using namespace TranslationsTestHelpers;

		bool ok = false;
		const std::vector<Message> messages = readTs(tsPath("en"), &ok);
		TEST_ASSERT(ok);
		QStringList problems;
		int plurals = 0;
		for (const Message& message : messages)
			if (message.numerus)
			{
				++plurals;
				if (!finished(message))
					problems << message.context + QStringLiteral(": ") + message.source;
			}
		TEST_ASSERT(plurals > 0);
		TEST_ASSERT_M(problems.isEmpty(), describe(problems));
	}

	TEST_FUNCTION(embeddedFilesMatch)
	{
		TEST_START;
		using namespace TranslationsTestHelpers;

		for (const char* language : { "de", "en" })
		{
			QTranslator translator;
			TEST_ASSERT(translator.load(QStringLiteral("CircuitSimulator_") + QString::fromLatin1(language),
										QString::fromLatin1(CircuitSimulator::kTranslationsPrefix)));
			bool ok = false;
			const std::vector<Message> messages = readTs(tsPath(language), &ok);
			TEST_ASSERT(ok);
			QStringList problems;
			for (const Message& message : messages)
				if (!message.numerus && finished(message)
					&& translator.translate(message.context.toUtf8().constData(), message.source.toUtf8().constData()) != message.translations.front())
					problems << message.context + QStringLiteral(": ") + message.source;
			TEST_ASSERT_M(problems.isEmpty(), describe(problems));
		}
	}

	// The core registry's titles and descriptions are marked with QT_TRANSLATE_NOOP("Commands", ...): each has a
	// German text (the window's own commands are checked by GuiTests).
	TEST_FUNCTION(commandTextsTranslated)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace TranslationsTestHelpers;

		QTranslator german;
		TEST_ASSERT(german.load(QStringLiteral("CircuitSimulator_de"), QString::fromLatin1(kTranslationsPrefix)));
		ProjectSession session;	// the standard commands and undo / redo
		QStringList problems;
		for (const CommandInfo& info : session.registry().all())
			for (const QString& text : { info.title, info.description })
				if (!text.isEmpty() && german.translate("Commands", text.toUtf8().constData()).isEmpty())
					problems << info.id + QStringLiteral(": ") + text;
		TEST_ASSERT(session.registry().all().size() > 30);
		TEST_ASSERT_M(problems.isEmpty(), describe(problems));
	}

	// PinRule::text() (the allowed pin counts in edit.badPinCount and the New Part dialog) follows the installed
	// translator (I-021).
	TEST_FUNCTION(pinRuleTextTranslated)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const PinRule list{ { 3, 4, 7 }, 0 };
		const PinRule two{ { 2 }, 0 };
		const PinRule even{ {}, 2 };
		const PinRule none{};
		TEST_COMPARE(list.text(), QStringLiteral("3, 4 or 7"));
		TEST_COMPARE(even.text(), QStringLiteral("even, at least 2"));
		TEST_COMPARE(none.text(), QStringLiteral("none"));
		QTranslator german;
		TEST_ASSERT(german.load(QStringLiteral("CircuitSimulator_de"), QString::fromLatin1(kTranslationsPrefix)));
		TEST_ASSERT(QCoreApplication::installTranslator(&german));
		TEST_COMPARE(list.text(), QStringLiteral("3, 4 oder 7"));
		TEST_COMPARE(two.text(), QStringLiteral("2"));
		TEST_COMPARE(even.text(), QStringLiteral("gerade, mindestens 2"));
		TEST_COMPARE(none.text(), QStringLiteral("keine"));
		QCoreApplication::removeTranslator(&german);
		TEST_COMPARE(list.text(), QStringLiteral("3, 4 or 7"));
	}

	// Query and script output stays English while the German translator is installed (I-023): query.behaviours reads
	// PinRule::text(false), not the UI text.
	TEST_FUNCTION(behavioursQueryStaysEnglish)
	{
		TEST_START;
		using namespace CircuitSimulator;

		QTranslator german;
		TEST_ASSERT(german.load(QStringLiteral("CircuitSimulator_de"), QString::fromLatin1(kTranslationsPrefix)));
		TEST_ASSERT(QCoreApplication::installTranslator(&german));
		const PinRule list{ { 3, 4, 7 }, 0 };
		TEST_COMPARE(list.text(), QStringLiteral("3, 4 oder 7"));	// the translator is active
		TEST_COMPARE(list.text(false), QStringLiteral("3, 4 or 7"));
		ProjectSession session;
		const CommandResult listed = session.run(QStringLiteral("query.behaviours"));
		QVariantMap pins;
		for (const QVariant& entry : listed.data.toList())
			pins.insert(entry.toMap().value(QStringLiteral("key")).toString(), entry.toMap().value(QStringLiteral("pins")));
		QCoreApplication::removeTranslator(&german);
		TEST_ASSERT(listed.ok);
		TEST_COMPARE(pins.value("Motor3").toString(), QString("3, 4 or 7"));
		TEST_COMPARE(pins.value("Contact").toString(), QString("even, at least 2"));
		TEST_COMPARE(pins.value("Load").toString(), QString("2"));
	}

	// Diagnostic arguments are language-neutral (I-024): with the German translator installed, edit.badPinCount names
	// the allowed pin counts in English; PinRule::fromText reads them back for the translated display.
	TEST_FUNCTION(badPinCountArgumentEnglish)
	{
		TEST_START;
		using namespace CircuitSimulator;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QString contact = session.run(QStringLiteral("part.new"), { { "name", "Contact" }, { "behaviour", "Contact" } }).data.toString();
		TEST_ASSERT(!contact.isEmpty());
		QTranslator german;
		TEST_ASSERT(german.load(QStringLiteral("CircuitSimulator_de"), QString::fromLatin1(kTranslationsPrefix)));
		TEST_ASSERT(QCoreApplication::installTranslator(&german));
		const PinRule even{ {}, 2 };
		TEST_COMPARE(even.text(), QStringLiteral("gerade, mindestens 2"));	// the translator is active
		const QVariantList three{ QVariantMap{ { "id", 1 } }, QVariantMap{ { "id", 2 } }, QVariantMap{ { "x", 2 }, { "y", 0 } } };
		const CommandResult refused = session.run(QStringLiteral("part.setPins"), { { "definition", contact }, { "pins", three } });
		QCoreApplication::removeTranslator(&german);
		TEST_ASSERT(!refused.ok && !refused.diagnostics.empty());
		if (refused.diagnostics.empty())
			return;
		TEST_COMPARE(refused.diagnostics.front().code, QString("edit.badPinCount"));
		const QStringList expected{ "Contact", "3", "even, at least 2" };
		TEST_COMPARE(refused.diagnostics.front().arguments, expected);

		const std::vector<PinRule> rules{ PinRule{ { 2 }, 0 }, PinRule{ { 3, 4, 7 }, 0 }, PinRule{ { 1, 2 }, 0 }, even, PinRule{} };
		for (const PinRule& rule : rules)
		{
			const std::optional<PinRule> read = PinRule::fromText(rule.text(false));
			const bool same = read && read->counts == rule.counts && read->evenFrom == rule.evenFrom;
			TEST_ASSERT_M(same, rule.text(false).toStdString());
		}
		TEST_ASSERT(!PinRule::fromText(QStringLiteral("gerade, mindestens 2")));
		TEST_ASSERT(!PinRule::fromText(QStringLiteral("3 oder 4")));
	}
};

TEST_INSTANTIATE(TST_translations);
