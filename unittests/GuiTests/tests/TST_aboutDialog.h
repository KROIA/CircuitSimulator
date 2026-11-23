// @file TST_aboutDialog.h
// @brief The About dialog names the licence of Circuit Simulator (T-169): the licence list has the MIT entry with the
// copyright line; a button shows the full MIT text built in from the repository's LICENSE (":/LICENSE") and hides it
// again; in English and German. The dialog is shown non-modal and closed through its button; the translators are
// removed at the end. Unthreaded; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "ForeignInputGuard.h"
#include "TST_translations.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>

class TST_aboutDialog : public UnitTest::Test
{
	TEST_CLASS(TST_aboutDialog)
public:
	TST_aboutDialog()
		: Test("TST_aboutDialog")
	{
		ADD_TEST(TST_aboutDialog::licenceTextBuiltIn);
		ADD_TEST(TST_aboutDialog::mitEntryAndFullText);
	}

private:
	// The built-in licence text is the MIT licence with the project's copyright line.
	TEST_FUNCTION(licenceTextBuiltIn)
	{
		TEST_START;
		using namespace CircuitSimulator;
		const QString text = AboutDialog::licenceText();
		TEST_ASSERT(text.startsWith(QStringLiteral("MIT License")));
		TEST_ASSERT(text.contains(QStringLiteral("Copyright (c) 2026 Alex Krieg")));
		TEST_ASSERT(text.contains(QStringLiteral("Permission is hereby granted, free of charge")));
		TEST_ASSERT(text.contains(QStringLiteral("THE SOFTWARE IS PROVIDED \"AS IS\"")));
	}

	// English and German: the licence list names the MIT licence and the copyright; the button shows the full text
	// and hides it again; Close closes the dialog.
	TEST_FUNCTION(mitEntryAndFullText)
	{
		TEST_START;
		using namespace CircuitSimulator;
		const TranslationsGuiTestHelpers::TranslatorGuard translators;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		struct Language
		{
			QString code;
			QString mitEntry;
		};
		const Language languages[] = {
			{ QStringLiteral("en"), QStringLiteral("Circuit Simulator: free software under the MIT licence, Copyright (c) 2026 Alex Krieg.") },
			{ QStringLiteral("de"), QStringLiteral("Circuit Simulator: freie Software unter der MIT-Lizenz, Copyright (c) 2026 Alex Krieg.") },
		};
		for (const Language& language : languages)
		{
			TEST_ASSERT_M(installTranslators(language.code), language.code.toStdString());
			AboutDialog dialog;
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(dialog));
			QLabel* licences = UnitTest::Gui::find<QLabel>("dialog.about.licences", &dialog);
			QPushButton* show = UnitTest::Gui::find<QPushButton>("dialog.about.showLicence", &dialog);
			QPlainTextEdit* text = UnitTest::Gui::find<QPlainTextEdit>("dialog.about.licenceText", &dialog);
			QPushButton* close = UnitTest::Gui::find<QPushButton>("dialog.about.ok", &dialog);
			TEST_ASSERT(licences && show && text && close);
			if (!licences || !show || !text || !close)
			{
				dialog.close();
				return;
			}
			TEST_ASSERT_M(licences->text().contains(language.mitEntry), language.code.toStdString());
			TEST_ASSERT(!text->isVisible());

			const QString showText = show->text();
			TEST_ASSERT(UnitTest::Gui::click(show));
			TEST_ASSERT(text->isVisible());
			TEST_ASSERT(text->isReadOnly());
			TEST_COMPARE(text->toPlainText(), AboutDialog::licenceText());
			TEST_ASSERT(show->text() != showText);
			TEST_ASSERT(UnitTest::Gui::click(show));
			TEST_ASSERT(!text->isVisible());
			TEST_COMPARE(show->text(), showText);

			TEST_ASSERT(UnitTest::Gui::click(close));
			TEST_ASSERT(!dialog.isVisible());
			if (dialog.isVisible())
				dialog.close();
		}
	}
};

TEST_INSTANTIATE(TST_aboutDialog);
