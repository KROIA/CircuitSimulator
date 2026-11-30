// @file TST_openExample.h
// @brief File > Open Example (T-146) and the user data folder in the GUI (T-147): the File tab has the Open Example
// menu button instead of the four example buttons; its menu lists the *.csim files of `<data>/Examples` (a temporary
// data folder through AppFolders::setUserDataOverride), else the built-in examples; an entry opens an untitled
// copy and Save starts in the data folder; the Open dialog starts in the data folder (through the path prompt hook,
// no real file dialog); Settings shows and changes the data folder. The menu is never shown (aboutToShow fills it).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/ExampleHelpers.h"
#include "tests/TST_fileWorkflow.h"
#include "tests/TST_settings.h"
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QTemporaryDir>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>

namespace OpenExampleTestHelpers
{
	using namespace CircuitSimulator;

	// Points the user data folder at a temporary folder for one test; back to the previous one (GuiTests/main.cpp's)
	// afterwards.
	struct DataFolder
	{
		QTemporaryDir dir;
		QString previous = AppFolders::userDataDirectory();
		DataFolder() { AppFolders::setUserDataOverride(dir.path()); }
		~DataFolder() { AppFolders::setUserDataOverride(previous); }
		QString path() const { return QDir::cleanPath(dir.path()); }
		QString examples() const { return QDir(path()).filePath(QStringLiteral("Examples")); }
	};

	inline bool writeFile(const QString& path, const QByteArray& content)
	{
		QFile file(path);
		return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
	}

	inline QByteArray readFile(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}
}

class TST_openExample : public UnitTest::Test
{
	TEST_CLASS(TST_openExample)
public:
	TST_openExample()
		: Test("TST_openExample")
	{
		ADD_TEST(TST_openExample::fileTabHasOpenExample);
		ADD_TEST(TST_openExample::menuListsBuiltInWhenFolderEmpty);
		ADD_TEST(TST_openExample::menuListsDataFolderExamples);
		ADD_TEST(TST_openExample::entryOpensUntitledCopy);
		ADD_TEST(TST_openExample::openDialogStartsInDataFolder);
		ADD_TEST(TST_openExample::settingsShowsAndChangesDataFolder);
	}

private:
	// The File tab: no Examples group and no example buttons; one Open Example menu button (instant popup).
	TEST_FUNCTION(fileTabHasOpenExample)
	{
		TEST_START;
		using namespace OpenExampleTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.file")));
		QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.file.openExample"));
		TEST_ASSERT(button && button->isVisible() && button->isEnabled());
		if (!button)
			return;
		TEST_COMPARE(button->popupMode(), QToolButton::InstantPopup);
		TEST_ASSERT(button->defaultAction() == window.files().exampleAction());
		TEST_ASSERT(window.files().exampleAction()->menu() == window.files().exampleMenu());
		TEST_COMPARE(window.files().exampleMenu()->objectName(), QStringLiteral("menu.file.openExample"));
		TEST_COMPARE(window.files().exampleAction()->text(), QStringLiteral("Open Example"));

		QToolBar* ribbon = window.findChild<QToolBar*>(QStringLiteral("ribbon"));
		TEST_ASSERT(ribbon);
		for (QToolButton* other : ribbon->findChildren<QToolButton*>())
			TEST_ASSERT_M(!other->objectName().startsWith(QStringLiteral("ribbon.file.example")), "old example button " + other->objectName().toStdString());
		for (QLabel* label : ribbon->findChildren<QLabel*>())
			TEST_ASSERT_M(label->text() != QStringLiteral("Examples"), "no Examples group");
	}

	// No .csim in `<data>/Examples` (missing, or only other files): the twelve built-in examples with today's names.
	TEST_FUNCTION(menuListsBuiltInWhenFolderEmpty)
	{
		TEST_START;
		using namespace OpenExampleTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		DataFolder data;
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		const QStringList paths = { ":/examples/latch.csim",	  ":/examples/stardelta.csim",	 ":/examples/stardelta-doc.csim", ":/examples/nested.csim",
									":/examples/protection.csim", ":/examples/measurement.csim", ":/examples/timing.csim",		  ":/examples/logic-contactor.csim",
									":/examples/logic-gates.csim", ":/examples/logic-counter.csim", ":/examples/logic-stardelta.csim", ":/examples/logic-traffic.csim" };
		const QStringList texts = { "Latch", "Star-delta", "Star-delta (documentation)", "Nested blocks", "Protective devices", "AC measurement", "Timer relays",
									"Logic-controlled contactor", "Logic gates", "Counter", "Star-delta with logic timers", "Traffic light" };
		for (int round = 0; round < 2; ++round)
		{
			if (round == 1)	// a folder with no project in it
			{
				TEST_ASSERT(QDir().mkpath(data.examples()));
				TEST_ASSERT(writeFile(QDir(data.examples()).filePath(QStringLiteral("readme.txt")), "not a project"));
			}
			QMenu* menu = ExampleTestHelpers::filledExampleMenu(window);
			TEST_ASSERT(menu);
			if (!menu)
				return;
			TEST_COMPARE(menu->actions().size(), paths.size());
			for (int i = 0; i < menu->actions().size() && i < paths.size(); ++i)
			{
				QAction* entry = menu->actions().at(i);
				TEST_COMPARE(entry->data().toString(), paths.at(i));
				TEST_COMPARE(entry->text(), texts.at(i));
				TEST_ASSERT(entry->toolTip().startsWith(QStringLiteral("Open the example:")));
				TEST_COMPARE(entry->objectName(), QStringLiteral("file.openExample.%1").arg(i));
			}
		}
		TEST_ASSERT(!window.files().exampleMenu()->isVisible());
	}

	// The data folder's examples, sorted by file name: the root block's name, else the project title, else the base
	// name; the tool tip is the path. A file added later shows the next time the menu is about to show.
	TEST_FUNCTION(menuListsDataFolderExamples)
	{
		TEST_START;
		using namespace OpenExampleTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		DataFolder data;
		TEST_ASSERT(QDir().mkpath(data.examples()));
		const QDir examples(data.examples());
		TEST_ASSERT(QFile::copy(QStringLiteral(":/examples/nested.csim"), examples.filePath(QStringLiteral("B-nested.csim"))));
		TEST_ASSERT(writeFile(examples.filePath(QStringLiteral("a.csim")), "not JSON"));
		TEST_ASSERT(writeFile(examples.filePath(QStringLiteral("c-title.csim")), R"({"root": "{x}", "definitions": [], "properties": {"title": "Titled project"}})"));
		TEST_ASSERT(writeFile(examples.filePath(QStringLiteral("notes.stim.json")), "{}"));

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		QMenu* menu = ExampleTestHelpers::filledExampleMenu(window);
		TEST_ASSERT(menu);
		if (!menu)
			return;
		const QString nestedName = uiLanguage() == QLatin1String("de") ? QStringLiteral("Zwei verzögerte Lichter (verschachtelte Blöcke)")
																		: QStringLiteral("Two delayed lights (nested blocks)");
		const QStringList files = { "a.csim", "B-nested.csim", "c-title.csim" };
		const QStringList texts = { "a", nestedName, "Titled project" };
		TEST_COMPARE(menu->actions().size(), qsizetype(3));
		for (int i = 0; i < menu->actions().size() && i < 3; ++i)
		{
			QAction* entry = menu->actions().at(i);
			const QString path = examples.filePath(files.at(i));
			TEST_COMPARE(entry->data().toString(), path);
			TEST_COMPARE(entry->text(), texts.at(i));
			TEST_COMPARE(entry->toolTip(), QDir::toNativeSeparators(path));
		}

		TEST_ASSERT(writeFile(examples.filePath(QStringLiteral("d & e.csim")), "{}"));
		menu = ExampleTestHelpers::filledExampleMenu(window);
		TEST_COMPARE(menu->actions().size(), qsizetype(4));
		if (menu->actions().size() == 4)
			TEST_COMPARE(menu->actions().at(3)->text(), QStringLiteral("d && e"));	// & shown, not an accelerator
	}

	// An entry opens its file as an untitled copy: no lock, no recent entry; Save asks for a file in the data folder,
	// and the example file stays unchanged.
	TEST_FUNCTION(entryOpensUntitledCopy)
	{
		TEST_START;
		using namespace OpenExampleTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		FileWorkflowTestHelpers::SettingsFolder settings;	// no recent files
		DataFolder data;
		TEST_ASSERT(QDir().mkpath(data.examples()));
		const QString example = QDir(data.examples()).filePath(QStringLiteral("nested copy.csim"));
		TEST_ASSERT(QFile::copy(QStringLiteral(":/examples/nested.csim"), example));
		const QByteArray before = readFile(example);
		TEST_ASSERT(!before.isEmpty());

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(ExampleTestHelpers::openExamplePath(window, example));
		const CommandContext& context = window.session().context();
		TEST_ASSERT(!context.project.root.isNull());
		TEST_ASSERT(context.path.isEmpty());
		TEST_ASSERT(window.files().lockedFile().isEmpty());
		TEST_ASSERT(!QFile::exists(example + QStringLiteral(".lock")));
		TEST_ASSERT(window.files().recentFiles().isEmpty());
		TEST_ASSERT(window.session().isClean());

		QString asked;
		bool askedSave = false;
		window.files().setPathPrompt([&asked, &askedSave](bool save, const QString& directory) {
			askedSave = save;
			asked = directory;
			return QString();	// cancel
		});
		TEST_ASSERT(!window.files().save());
		TEST_ASSERT(askedSave);
		TEST_COMPARE(QDir::cleanPath(asked), data.path());
		TEST_COMPARE(readFile(example), before);

		// The menu lists only the data folder's example now; a built-in one opens untitled too.
		TEST_ASSERT(ExampleTestHelpers::exampleEntry(window, QStringLiteral(":/examples/latch.csim")) == nullptr);
		TEST_ASSERT(window.files().openExample(QStringLiteral(":/examples/latch.csim")));
		TEST_ASSERT(window.session().context().path.isEmpty());
		window.files().setPathPrompt({});
	}

	// No project file open and no recent file: the Open dialog starts in the data folder (path prompt hook).
	TEST_FUNCTION(openDialogStartsInDataFolder)
	{
		TEST_START;
		using namespace OpenExampleTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		FileWorkflowTestHelpers::SettingsFolder settings;
		DataFolder data;
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_COMPARE(QDir::cleanPath(window.files().startDirectory()), data.path());
		QString asked;
		int calls = 0;
		window.files().setPathPrompt([&asked, &calls](bool save, const QString& directory) {
			calls += save ? 100 : 1;
			asked = directory;
			return QString();
		});
		TEST_ASSERT(!window.files().openWithDialog());
		TEST_COMPARE(calls, 1);
		TEST_COMPARE(QDir::cleanPath(asked), data.path());

		// A recent file wins (the last-used folder): its folder.
		QTemporaryDir other;
		TEST_ASSERT(other.isValid());
		AppSettingsStore::instance().setRecentFiles({ QDir(other.path()).filePath(QStringLiteral("x.csim")) });
		TEST_COMPARE(QDir::cleanPath(window.files().startDirectory()), QDir::cleanPath(other.path()));
		window.files().setPathPrompt({});
	}

	// Settings, group General: the data folder field shows the default as its placeholder and has a Browse button;
	// a folder entered there is saved and becomes the user's choice (AppFolders).
	TEST_FUNCTION(settingsShowsAndChangesDataFolder)
	{
		TEST_START;
		using namespace OpenExampleTestHelpers;
		using namespace SettingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		FileWorkflowTestHelpers::SettingsFolder settings;
		QTemporaryDir chosen;
		TEST_ASSERT(chosen.isValid());
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(AppSettingsStore::instance().dataFolder().isEmpty());

		bool found = false;
		bool saved = false;
		QString placeholder;
		const QString folder = QDir::toNativeSeparators(chosen.path());
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			// The first group, General (its name follows the language the store was made in; another suite may have
			// changed it).
			QTreeWidget* tree = dialog->findChild<QTreeWidget*>("group_treeWidget");
			const QString general = tree && tree->topLevelItemCount() > 0 ? tree->topLevelItem(0)->text(0) : QString();
			QLineEdit* field = !general.isEmpty() && showGroup(dialog, general) ? dialog->findChild<QLineEdit*>(QStringLiteral("settings.dataFolder")) : nullptr;
			QToolButton* browse = dialog->findChild<QToolButton*>(QStringLiteral("settings.dataFolder.browse"));
			found = field && browse && field->isVisible() && browse->isVisible();
			if (field)
			{
				placeholder = field->placeholderText();
				field->setText(folder);
				saved = UnitTest::Gui::click(button(dialog, "save_pushButton"));
			}
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.settings"))));
		TEST_ASSERT_M(found, "the General group shows the data folder field and its Browse button");
		TEST_COMPARE(placeholder, QDir::toNativeSeparators(AppFolders::defaultUserDataDirectory()));
		TEST_ASSERT(saved);
		TEST_COMPARE(AppSettingsStore::instance().dataFolder(), folder);
		TEST_COMPARE(AppFolders::userDataChoice(), QDir::cleanPath(chosen.path()));
		TEST_COMPARE(settingsFile().value("general").toObject().value("dataFolder").toString(), folder);

		AppSettingsStore::instance().setDataFolder(QString());
		TEST_ASSERT(AppFolders::userDataChoice().isEmpty());
	}
};

TEST_INSTANTIATE(TST_openExample);
