// @file TST_recovery.h
// @brief Autosave and recovery (T-054): the autosave is written while the project is not clean and removed on save
// and on Discard; a seeded autosave (a crash's leftover) opens the recovery dialog, Restore loads it with its original
// file and not clean, Discard deletes the files, Later keeps them. The autosave runs through autosaveNow() instead of
// the timer; files and folders are temporary; the dialog is answered with onNextWindow.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/TST_fileWorkflow.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeWidget>

namespace RecoveryTestHelpers
{
	using namespace CircuitSimulator;

	// Points the autosave folder at a temporary one for one test; back to the previous one afterwards.
	struct AutosaveFolder
	{
		QTemporaryDir dir;
		QString previous = Autosave::directory();
		AutosaveFolder() { Autosave::setDirectory(dir.path()); }
		~AutosaveFolder() { Autosave::setDirectory(previous); }
	};

	// An autosave as a crashed process leaves it: the latch with one more lamp, written by a dead pid.
	// `original`: the project's file (empty: untitled). Returns the project id; null on failure.
	inline QUuid seedAutosave(const QString& original, Project* written = nullptr)
	{
		ProjectSession session;
		if (!session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok
			|| !session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 40 }, { "y", 10 } }).ok)
			return QUuid();
		// A different id each time, so several seeds are several autosaves.
		Project project = session.context().project;
		project.id = QUuid::createUuid();
		Diagnostic problem;
		if (!Autosave::write(project, original, QStringLiteral("latch"), problem))
			return QUuid();
		QFile file(Autosave::metadataFile(project.id));
		if (!file.open(QIODevice::ReadOnly))
			return QUuid();
		QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
		file.close();
		json["pid"] = FileWorkflowTestHelpers::kDeadPid;
		if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
			return QUuid();
		file.write(QJsonDocument(json).toJson());
		if (written)
			*written = project;
		return project.id;
	}

	// Answers the next recovery dialog by clicking its buttons in order; `rows` is set to the rows it listed.
	inline void answerRecovery(const QStringList& buttons, int& rows)
	{
		rows = -1;
		UnitTest::Gui::onNextWindow("recoveryDialog", [buttons, &rows](QWidget* dialog) {
			QTreeWidget* list = dialog->findChild<QTreeWidget*>("recoveryDialog.list");
			rows = list ? list->topLevelItemCount() : -1;
			for (const QString& name : buttons)
				if (QPushButton* button = dialog->findChild<QPushButton*>(name))
					UnitTest::Gui::click(button);
			if (dialog->isVisible())	// a sequence that left it open: close it, so the test goes on
				qobject_cast<QDialog*>(dialog)->reject();
		});
	}
}

class TST_recovery : public UnitTest::Test
{
	TEST_CLASS(TST_recovery)
public:
	TST_recovery()
		: Test("TST_recovery")
	{
		ADD_TEST(TST_recovery::autosaveFollowsCleanState);
		ADD_TEST(TST_recovery::restoreKeepsOriginalFile);
		ADD_TEST(TST_recovery::restoreUntitled);
		ADD_TEST(TST_recovery::discardDeletesFiles);
		ADD_TEST(TST_recovery::laterKeepsFiles);
	}

private:
	// The interval follows the setting; nothing is written while clean; an edit is written with its metadata; Save
	// removes it; another edit's autosave goes when the close prompt is answered with Discard.
	TEST_FUNCTION(autosaveFollowsCleanState)
	{
		TEST_START;
		using namespace RecoveryTestHelpers;
		using namespace FileWorkflowTestHelpers;

		SettingsFolder settings;
		AutosaveFolder autosave;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = QDir(dir.path()).filePath("latch.csim");
		TEST_ASSERT(saveLatchAs(path));
		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_COMPARE(window.files().autosaveInterval(), AppSettingsStore::kDefaultAutosaveMinutes * 60 * 1000);
		{
			// Settings with autosave off: the timer stops; back to the defaults: it runs again.
			QTemporaryDir off;
			QFile file(QDir(off.path()).filePath("settings.json"));
			TEST_ASSERT(file.open(QIODevice::WriteOnly));
			file.write(QJsonDocument(QJsonObject{ { "general", QJsonObject{ { "autosaveMinutes", 0 } } } }).toJson());
			file.close();
			FileWorkflow::setSettingsDirectory(off.path());
			TEST_COMPARE(AppSettingsStore::instance().autosaveMinutes(), 0);
			TEST_COMPARE(window.files().autosaveInterval(), 0);
			FileWorkflow::setSettingsDirectory(settings.dir.path());
			TEST_COMPARE(window.files().autosaveInterval(), AppSettingsStore::kDefaultAutosaveMinutes * 60 * 1000);
		}
		TEST_ASSERT(window.openProject(path));
		TEST_ASSERT(!window.files().autosaveNow());	// clean
		TEST_ASSERT(window.files().autosaveFile().isEmpty());

		TEST_ASSERT(edit(window));
		TEST_ASSERT(window.files().autosaveNow());
		const QUuid id = window.session().context().project.id;
		const QString file = Autosave::projectFile(id);
		TEST_COMPARE(window.files().autosaveFile(), file);
		TEST_ASSERT(QFile::exists(file));
		AutosaveEntry entry;
		TEST_ASSERT(Autosave::readEntry(Autosave::metadataFile(id), entry));
		TEST_ASSERT(QFileInfo(entry.originalPath) == QFileInfo(path));
		TEST_COMPARE(entry.title, QStringLiteral("latch"));
		TEST_ASSERT(Autosave::leftovers().empty());	// this process writes it: not a leftover

		TEST_ASSERT(window.files().save());
		TEST_ASSERT(!QFile::exists(file));
		TEST_ASSERT(!QFile::exists(Autosave::metadataFile(id)));
		TEST_ASSERT(window.files().autosaveFile().isEmpty());

		TEST_ASSERT(edit(window));
		TEST_ASSERT(window.files().autosaveNow());
		TEST_ASSERT(QFile::exists(file));
		bool seen = false;
		answer("fileWorkflow.savePrompt", QMessageBox::Discard, seen);
		TEST_ASSERT(window.files().close());
		TEST_ASSERT(seen);
		TEST_ASSERT(!QFile::exists(file));
		TEST_ASSERT(!QFile::exists(Autosave::metadataFile(id)));
	}

	// A seeded autosave of a saved file: the dialog lists it; Restore opens its content with the original file (locked)
	// and not clean; Save writes the original and removes the autosave.
	TEST_FUNCTION(restoreKeepsOriginalFile)
	{
		TEST_START;
		using namespace RecoveryTestHelpers;
		using namespace FileWorkflowTestHelpers;

		SettingsFolder settings;
		AutosaveFolder autosave;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = QDir::cleanPath(QDir(dir.path()).filePath("latch.csim"));
		TEST_ASSERT(saveLatchAs(path));
		Project seeded;
		const QUuid id = seedAutosave(path, &seeded);
		TEST_ASSERT(!id.isNull());
		TEST_COMPARE(Autosave::leftovers().size(), size_t(1));

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		int rows = 0;
		answerRecovery({ "recoveryDialog.restore" }, rows);
		TEST_ASSERT(window.offerRecovery());
		TEST_COMPARE(rows, 1);
		const CommandContext& context = window.session().context();
		TEST_ASSERT(QFileInfo(context.path) == QFileInfo(path));
		TEST_ASSERT(!window.session().isClean());
		TEST_ASSERT(window.windowTitle().startsWith(QStringLiteral("latch*")));
		TEST_ASSERT(QFileInfo(window.files().lockedFile()) == QFileInfo(path));
		TEST_ASSERT(writeProject(context.project) == writeProject(seeded));
		TEST_COMPARE(window.files().autosaveFile(), Autosave::projectFile(id));	// this window's now
		TEST_ASSERT(Autosave::leftovers().empty());

		TEST_ASSERT(window.files().save());
		TEST_ASSERT(window.session().isClean());
		TEST_ASSERT(!QFile::exists(Autosave::projectFile(id)));
		Project saved;
		Diagnostic problem;
		TEST_ASSERT(loadProject(path, saved, problem));
		TEST_ASSERT(saved.definition(saved.root) && seeded.definition(seeded.root));
		TEST_COMPARE(saved.definition(saved.root)->sheets().front().instances().size(), seeded.definition(seeded.root)->sheets().front().instances().size());
	}

	// An untitled project's autosave restores untitled and not clean; Save asks for a file.
	TEST_FUNCTION(restoreUntitled)
	{
		TEST_START;
		using namespace RecoveryTestHelpers;
		using namespace FileWorkflowTestHelpers;

		SettingsFolder settings;
		AutosaveFolder autosave;
		const QUuid id = seedAutosave(QString());
		TEST_ASSERT(!id.isNull());

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		int rows = 0;
		answerRecovery({ "recoveryDialog.restore" }, rows);
		TEST_ASSERT(window.offerRecovery());
		TEST_ASSERT(window.session().context().path.isEmpty());
		TEST_ASSERT(!window.session().isClean());
		TEST_ASSERT(window.files().lockedFile().isEmpty());

		bool asked = false;
		window.files().setPathPrompt([&asked](bool save, const QString&) {
			asked = save;
			return QString();	// cancelled
		});
		TEST_ASSERT(!window.files().save());
		TEST_ASSERT(asked);
		TEST_ASSERT(QFile::exists(Autosave::projectFile(id)));
	}

	// Discard deletes the selected autosave and keeps the dialog for the rest; the last Discard closes it. Nothing
	// is restored.
	TEST_FUNCTION(discardDeletesFiles)
	{
		TEST_START;
		using namespace RecoveryTestHelpers;
		using namespace FileWorkflowTestHelpers;

		SettingsFolder settings;
		AutosaveFolder autosave;
		const QUuid first = seedAutosave(QString());
		const QUuid second = seedAutosave(QString());
		TEST_ASSERT(!first.isNull() && !second.isNull());

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		int rows = 0;
		answerRecovery({ "recoveryDialog.discard", "recoveryDialog.discard" }, rows);
		TEST_ASSERT(!window.offerRecovery());
		TEST_COMPARE(rows, 2);
		TEST_ASSERT(window.session().context().project.root.isNull());
		for (const QUuid& id : { first, second })
		{
			TEST_ASSERT(!QFile::exists(Autosave::projectFile(id)));
			TEST_ASSERT(!QFile::exists(Autosave::metadataFile(id)));
		}
		TEST_ASSERT(Autosave::leftovers().empty());
		TEST_ASSERT(!window.offerRecovery());	// nothing left: no dialog
	}

	// Later closes the dialog and keeps the files for the next start.
	TEST_FUNCTION(laterKeepsFiles)
	{
		TEST_START;
		using namespace RecoveryTestHelpers;
		using namespace FileWorkflowTestHelpers;

		SettingsFolder settings;
		AutosaveFolder autosave;
		const QUuid id = seedAutosave(QString());
		TEST_ASSERT(!id.isNull());

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		int rows = 0;
		answerRecovery({ "recoveryDialog.later" }, rows);
		TEST_ASSERT(!window.offerRecovery());
		TEST_COMPARE(rows, 1);
		TEST_ASSERT(window.session().context().project.root.isNull());
		TEST_ASSERT(QFile::exists(Autosave::projectFile(id)));
		TEST_ASSERT(QFile::exists(Autosave::metadataFile(id)));
		TEST_COMPARE(Autosave::leftovers().size(), size_t(1));
	}
};

TEST_INSTANTIATE(TST_recovery);
