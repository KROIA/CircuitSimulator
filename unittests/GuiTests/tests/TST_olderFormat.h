// @file TST_olderFormat.h
// @brief Opening and saving files of an older format in the main window (T-101, 04 section 4): dialog.olderFormat on
// open (Migrate and save writes v2 and a .bak; Only load leaves the file byte-identical; Cancel opens nothing),
// dialog.olderFormatSave on saving an only-loaded project over its file (Cancel, Save as..., Save in new format), and
// the same question for library.export into an older library file. The v1 fixture unittests/fixtures/migration/
// v1.csim is copied to a temporary folder; the boxes are answered with onNextWindow by their buttons' object names.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/TST_fileWorkflow.h"
#include "tests/TST_libraryUi.h"
#include "tests/TST_navigation.h"
#include <QAction>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>

namespace OlderFormatTestHelpers
{
	using namespace CircuitSimulator;

	inline QString v1Fixture()
	{
		return QStringLiteral(CS_FIXTURES_DIR "/migration/v1.csim");
	}

	inline QByteArray contentOf(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	inline int versionOf(const QByteArray& json)
	{
		return QJsonDocument::fromJson(json).object().value(QStringLiteral("formatVersion")).toInt();
	}

	// Copies the v1 fixture into `folder` as `name`; returns its path (empty on failure).
	inline QString copyV1(const QTemporaryDir& folder, const QString& name)
	{
		const QString path = QDir(folder.path()).filePath(name);
		return QFile::copy(v1Fixture(), path) ? path : QString();
	}

	// Answers the next box named `box` by clicking its button named `button`; `seen` is set when it came.
	inline void choose(const QString& box, const QString& button, bool& seen)
	{
		seen = false;
		UnitTest::Gui::onNextWindow(box, [button, &seen](QWidget* window) {
			QMessageBox* messageBox = qobject_cast<QMessageBox*>(window);
			if (!messageBox)
				return;
			seen = true;
			QPushButton* chosen = messageBox->findChild<QPushButton*>(button);
			if (chosen && chosen->isEnabled())
				UnitTest::Gui::click(chosen);
			else
				messageBox->reject();
		});
	}

	// For a step that must not ask: a box named `box` showing up is rejected (so nothing hangs) and the returned flag
	// set. A zero timer, so it never outlives the next event loop turn and never answers a later box.
	inline std::shared_ptr<bool> rejectIfAsked(const QString& box)
	{
		auto asked = std::make_shared<bool>(false);
		QTimer::singleShot(0, [box, asked]() {
			if (QMessageBox* shown = UnitTest::Gui::find<QMessageBox>(box))
			{
				*asked = true;
				shown->reject();
			}
		});
		return asked;
	}
}

class TST_olderFormat : public UnitTest::Test
{
	TEST_CLASS(TST_olderFormat)
public:
	TST_olderFormat()
		: Test("TST_olderFormat")
	{
		ADD_TEST(TST_olderFormat::migrateWritesV2AndBackup);
		ADD_TEST(TST_olderFormat::loadOnlyLeavesFileThenSaveAsks);
		ADD_TEST(TST_olderFormat::saveAsFromQuestion);
		ADD_TEST(TST_olderFormat::cancelOpensNothing);
		ADD_TEST(TST_olderFormat::libraryExportAsks);
	}

private:
	// Migrate and save: the file is v2 at once, the .bak holds the v1 bytes, the project is clean and current.
	TEST_FUNCTION(migrateWritesV2AndBackup)
	{
		TEST_START;
		using namespace OlderFormatTestHelpers;

		FileWorkflowTestHelpers::SettingsFolder settings;
		QTemporaryDir folder;
		const QString path = copyV1(folder, QStringLiteral("old.csim"));
		TEST_ASSERT(!path.isEmpty());
		const QByteArray v1 = contentOf(path);
		TEST_COMPARE(versionOf(v1), 1);
		TEST_COMPARE(FileWorkflow::olderFormatOf(path), 1);

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		bool seen = false;
		choose(QStringLiteral("dialog.olderFormat"), QStringLiteral("dialog.olderFormat.migrate"), seen);
		TEST_ASSERT(window.openProject(path));
		TEST_ASSERT(seen);
		const QByteArray written = contentOf(path);
		TEST_COMPARE(versionOf(written), 2);
		TEST_COMPARE(FileWorkflow::olderFormatOf(path), 0);
		TEST_ASSERT_M(contentOf(path + QStringLiteral(".bak")) == v1, "the backup keeps the v1 bytes");
		const CommandContext& context = window.session().context();
		TEST_COMPARE(context.olderFormat, 0);
		TEST_ASSERT(!context.project.root.isNull() && window.session().isClean());
		TEST_ASSERT(!window.windowTitle().contains('*'));

		// Saving again asks nothing: the file is current now.
		const std::shared_ptr<bool> asked = rejectIfAsked(QStringLiteral("dialog.olderFormatSave"));
		TEST_ASSERT(window.files().save());
		TEST_ASSERT(!*asked);
	}

	// Only load: the file stays byte-identical (no .bak); the project is converted in memory. A later save asks:
	// Cancel saves nothing; Save in new format writes v2 with the v1 bytes in the .bak; the next save asks no more.
	TEST_FUNCTION(loadOnlyLeavesFileThenSaveAsks)
	{
		TEST_START;
		using namespace OlderFormatTestHelpers;

		FileWorkflowTestHelpers::SettingsFolder settings;
		QTemporaryDir folder;
		const QString path = copyV1(folder, QStringLiteral("old.csim"));
		TEST_ASSERT(!path.isEmpty());
		const QByteArray v1 = contentOf(path);

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		bool seen = false;
		choose(QStringLiteral("dialog.olderFormat"), QStringLiteral("dialog.olderFormat.loadOnly"), seen);
		TEST_ASSERT(window.openProject(path));
		TEST_ASSERT(seen);
		TEST_ASSERT_M(contentOf(path) == v1, "only load leaves the file byte-identical");
		TEST_ASSERT(!QFile::exists(path + QStringLiteral(".bak")));
		const CommandContext& context = window.session().context();
		TEST_COMPARE(context.olderFormat, 1);
		TEST_ASSERT(!context.project.root.isNull());
		TEST_ASSERT(window.files().lockedFile().compare(QDir::cleanPath(path), Qt::CaseInsensitive) == 0);

		window.session().markModified();
		bool asked = false;
		choose(QStringLiteral("dialog.olderFormatSave"), QStringLiteral("dialog.olderFormatSave.cancel"), asked);
		TEST_ASSERT(!window.files().save());
		TEST_ASSERT(asked);
		TEST_ASSERT(contentOf(path) == v1);
		TEST_COMPARE(context.olderFormat, 1);
		TEST_ASSERT(!window.session().isClean());

		choose(QStringLiteral("dialog.olderFormatSave"), QStringLiteral("dialog.olderFormatSave.saveNew"), asked);
		TEST_ASSERT(window.files().save());
		TEST_ASSERT(asked);
		TEST_COMPARE(versionOf(contentOf(path)), 2);
		TEST_ASSERT_M(contentOf(path + QStringLiteral(".bak")) == v1, "the backup keeps the v1 bytes");
		TEST_COMPARE(context.olderFormat, 0);
		TEST_ASSERT(window.session().isClean());

		const std::shared_ptr<bool> again = rejectIfAsked(QStringLiteral("dialog.olderFormatSave"));
		TEST_ASSERT(window.files().save());
		TEST_ASSERT(!*again);
	}

	// Save as... in the question asks for another file: the project moves there in v2, the old file stays.
	TEST_FUNCTION(saveAsFromQuestion)
	{
		TEST_START;
		using namespace OlderFormatTestHelpers;

		FileWorkflowTestHelpers::SettingsFolder settings;
		QTemporaryDir folder;
		const QString path = copyV1(folder, QStringLiteral("old.csim"));
		TEST_ASSERT(!path.isEmpty());
		const QByteArray v1 = contentOf(path);
		const QString other = QDir(folder.path()).filePath(QStringLiteral("new.csim"));

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		bool seen = false;
		choose(QStringLiteral("dialog.olderFormat"), QStringLiteral("dialog.olderFormat.loadOnly"), seen);
		TEST_ASSERT(window.openProject(path));
		int prompts = 0;
		window.files().setPathPrompt([&prompts, other](bool save, const QString&) {
			++prompts;
			return save ? other : QString();
		});
		window.session().markModified();
		choose(QStringLiteral("dialog.olderFormatSave"), QStringLiteral("dialog.olderFormatSave.saveAs"), seen);
		TEST_ASSERT(window.files().save());
		TEST_ASSERT(seen);
		TEST_COMPARE(prompts, 1);
		TEST_ASSERT(contentOf(path) == v1);
		TEST_COMPARE(versionOf(contentOf(other)), 2);
		const CommandContext& context = window.session().context();
		TEST_ASSERT(QDir::cleanPath(context.path).compare(QDir::cleanPath(other), Qt::CaseInsensitive) == 0);
		TEST_COMPARE(context.olderFormat, 0);

		// Save As onto an only-loaded file itself asks too (here: Cancel).
		choose(QStringLiteral("dialog.olderFormat"), QStringLiteral("dialog.olderFormat.loadOnly"), seen);
		TEST_ASSERT(window.openProject(path));
		choose(QStringLiteral("dialog.olderFormatSave"), QStringLiteral("dialog.olderFormatSave.cancel"), seen);
		TEST_ASSERT(!window.files().saveAs(path));
		TEST_ASSERT(seen);
		TEST_ASSERT(contentOf(path) == v1);
	}

	// Cancel opens nothing: the shown project stays, the file is not locked or written.
	TEST_FUNCTION(cancelOpensNothing)
	{
		TEST_START;
		using namespace OlderFormatTestHelpers;

		FileWorkflowTestHelpers::SettingsFolder settings;
		QTemporaryDir folder;
		const QString path = copyV1(folder, QStringLiteral("old.csim"));
		TEST_ASSERT(!path.isEmpty());
		const QByteArray v1 = contentOf(path);

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		const QUuid latchRoot = window.session().context().project.root;
		bool seen = false;
		choose(QStringLiteral("dialog.olderFormat"), QStringLiteral("dialog.olderFormat.cancel"), seen);
		TEST_ASSERT(!window.openProject(path));
		TEST_ASSERT(seen);
		TEST_COMPARE(window.session().context().project.root, latchRoot);
		TEST_ASSERT(window.session().context().path.isEmpty());
		TEST_ASSERT(window.files().lockedFile().isEmpty());
		TEST_ASSERT(!QFile::exists(path + QStringLiteral(".lock")));
		TEST_ASSERT(contentOf(path) == v1);
		TEST_ASSERT(window.files().recentFiles().isEmpty());
	}

	// library.export into an existing v1 library file asks: Cancel exports nothing; Save in new format exports and the
	// file becomes v2 with a .bak of the v1 bytes. A v2 file asks nothing.
	TEST_FUNCTION(libraryExportAsks)
	{
		TEST_START;
		using namespace OlderFormatTestHelpers;

		QTemporaryDir folder;
		const QString library = copyV1(folder, QStringLiteral("Old library.csim"));
		TEST_ASSERT(!library.isEmpty());
		const QByteArray v1 = contentOf(library);
		LibraryUiTestHelpers::LibraryFolders folders(QStringList{});
		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		LibraryTools* tools = window.findChild<LibraryTools*>(QStringLiteral("libraryTools"));
		QAction* exportAction = window.actionHub().action(QStringLiteral("library.export"));
		TEST_ASSERT(tools != nullptr && exportAction != nullptr);
		if (!tools || !exportAction)
			return;
		TEST_ASSERT(window.sheetView().openInstance(ids.a1));
		window.session().setSelection({});
		window.actionHub().refresh();
		TEST_ASSERT(exportAction->isEnabled());
		tools->setFilePrompt([library](bool) { return library; });

		bool asked = false;
		choose(QStringLiteral("dialog.olderFormatSave"), QStringLiteral("dialog.olderFormatSave.cancel"), asked);
		TEST_ASSERT(UnitTest::Gui::triggerAction(exportAction));
		TEST_ASSERT(asked);
		TEST_ASSERT(contentOf(library) == v1);

		choose(QStringLiteral("dialog.olderFormatSave"), QStringLiteral("dialog.olderFormatSave.saveNew"), asked);
		TEST_ASSERT(UnitTest::Gui::triggerAction(exportAction));
		TEST_ASSERT(asked);
		TEST_COMPARE(versionOf(contentOf(library)), 2);
		TEST_ASSERT(contentOf(library + QStringLiteral(".bak")) == v1);
		Project loaded;
		Diagnostic problem;
		TEST_ASSERT(loadLibrary(library, loaded, problem));
		TEST_ASSERT(loaded.definition(ids.light) != nullptr);

		const std::shared_ptr<bool> again = rejectIfAsked(QStringLiteral("dialog.olderFormatSave"));
		TEST_ASSERT(UnitTest::Gui::triggerAction(exportAction));
		TEST_ASSERT(!*again);
	}
};

TEST_INSTANTIATE(TST_olderFormat);
