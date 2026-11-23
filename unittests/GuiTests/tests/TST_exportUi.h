// @file TST_exportUi.h
// @brief The File tab's Export group (T-110): the three buttons exist; each export asks for a file through the
// (injected) prompt with the project's name and the right extension suggested, and writes it (PDF: every page, SVG
// and PNG: the shown sheet); Cancel writes nothing. No dialogs, no sleeps, no synthetic input.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QDir>
#include <QFile>
#include <QImage>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QToolButton>

class TST_exportUi : public UnitTest::Test
{
	TEST_CLASS(TST_exportUi)
public:
	TST_exportUi()
		: Test("TST_exportUi")
	{
		ADD_TEST(TST_exportUi::exportGroup);
	}

private:
	TEST_FUNCTION(exportGroup)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", ":/examples/nested.csim" } }).ok);
		window.actionHub().refresh();
		for (const char* id : { "file.exportPdf", "file.exportSvg", "file.exportPng" })
		{
			QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + id);
			TEST_ASSERT_M(button && button->isEnabled(), std::string("button ") + id);
		}

		ExportTools* tools = window.findChild<ExportTools*>(QStringLiteral("exportTools"));
		TEST_ASSERT(tools != nullptr);
		if (!tools)
			return;
		QStringList extensions;
		QString suggestion;
		QString answer;
		tools->setFilePrompt([&extensions, &suggestion, &answer](const QString& extension, const QString& suggested) {
			extensions.append(extension);
			suggestion = suggested;
			return answer;
		});

		// Cancel: nothing is written.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("file.exportPdf"))));
		TEST_COMPARE(extensions, QStringList({ "pdf" }));
		TEST_ASSERT(suggestion.endsWith(".pdf"));
		TEST_COMPARE(QDir(dir.path()).entryList(QDir::Files).size(), qsizetype(0));

		// PDF: the whole document (3 sheets, then the BOM and wire list pages, T-112); SVG and PNG: the shown sheet only.
		answer = dir.filePath("nested.pdf");
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("file.exportPdf"))));
		QFile pdf(answer);
		TEST_ASSERT(pdf.open(QIODevice::ReadOnly));
		const qsizetype reportPageCount = qsizetype(reportPages(window.session().context().project).size());
		TEST_ASSERT(reportPageCount >= 2);
		TEST_COMPARE(QString::fromLatin1(pdf.readAll()).count(QRegularExpression(QStringLiteral("/Type\\s*/Page(?![a-zA-Z])"))), 3 + reportPageCount);
		answer = dir.filePath("main.svg");
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("file.exportSvg"))));
		TEST_ASSERT(QFile::exists(answer) && !QFile::exists(dir.filePath("main-1.svg")));
		answer = dir.filePath("main.png");
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("file.exportPng"))));
		TEST_COMPARE(QImage(answer).size(), QSize(2480, 1754));	// A3 landscape at 150 dpi
		TEST_COMPARE(extensions, QStringList({ "pdf", "pdf", "svg", "png" }));
		TEST_ASSERT(suggestion.endsWith(".png"));
	}
};

TEST_INSTANTIATE(TST_exportUi);
