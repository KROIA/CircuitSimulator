// @file TST_fileWorkflow.h
// @brief The file workflows (T-053): save prompt on New, the read-only offer for a live lock, a stale lock taken
// over, recent files, Save of an example asks for a file, "*" in the title, the close prompt and the error box.
// Files and the settings file in temporary folders; modal boxes answered with onNextWindow / onNextMessageBox.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/ExampleHelpers.h"
#include <QAction>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSysInfo>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>

namespace FileWorkflowTestHelpers
{
	using namespace CircuitSimulator;

	// No process has this id (Windows process ids are far smaller).
	constexpr qint64 kDeadPid = 2147483644;

	// Points the recent files at a temporary folder for one test; back to the previous one afterwards.
	struct SettingsFolder
	{
		QTemporaryDir dir;
		QString previous = FileWorkflow::settingsDirectory();
		SettingsFolder() { FileWorkflow::setSettingsDirectory(dir.path()); }
		~SettingsFolder() { FileWorkflow::setSettingsDirectory(previous); }
	};

	inline bool edit(MainWindow& window)
	{
		return window.session().run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 40 }, { "y", 10 } }).ok;
	}

	inline bool writeLock(const QString& lockFile, const QString& host, qint64 pid, const QString& user)
	{
		QFile file(lockFile);
		if (!file.open(QIODevice::WriteOnly))
			return false;
		file.write(QJsonDocument(QJsonObject{ { "host", host }, { "pid", pid }, { "user", user } }).toJson());
		return true;
	}

	// Saves the latch example as `path` through the session (no lock).
	inline bool saveLatchAs(const QString& path)
	{
		ProjectSession session;
		return session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/latch.csim") } }).ok
			   && session.run(QStringLiteral("file.saveAs"), { { "path", path } }).ok;
	}

	// Answers the next message box named `name` with its standard button `button`; `seen` is set when it came.
	inline void answer(const QString& name, QMessageBox::StandardButton button, bool& seen)
	{
		seen = false;
		UnitTest::Gui::onNextWindow(name, [button, &seen](QWidget* window) {
			QMessageBox* box = qobject_cast<QMessageBox*>(window);
			if (!box)
				return;
			seen = true;
			if (QAbstractButton* chosen = box->button(button))
				UnitTest::Gui::click(chosen);
			else
				box->reject();
		});
	}

	inline bool selectFileTab()
	{
		QWidget* page = UnitTest::Gui::find<QWidget>("ribbon.tab.file");
		QWidget* parent = page ? page->parentWidget() : nullptr;
		while (parent && !qobject_cast<QTabWidget*>(parent))
			parent = parent->parentWidget();
		QTabWidget* tabs = qobject_cast<QTabWidget*>(parent);
		if (!tabs)
			return false;
		tabs->setCurrentWidget(page);
		return true;
	}
}

class TST_fileWorkflow : public UnitTest::Test
{
	TEST_CLASS(TST_fileWorkflow)
public:
	TST_fileWorkflow()
		: Test("TST_fileWorkflow")
	{
		ADD_TEST(TST_fileWorkflow::newWhileDirtyPrompts);
		ADD_TEST(TST_fileWorkflow::liveLockOffersReadOnly);
		ADD_TEST(TST_fileWorkflow::staleLockTakenOver);
		ADD_TEST(TST_fileWorkflow::recentFilesUpdated);
		ADD_TEST(TST_fileWorkflow::exampleSaveAsksForPath);
		ADD_TEST(TST_fileWorkflow::closeWindowPrompts);
		ADD_TEST(TST_fileWorkflow::openFailureShowsBox);
	}

private:
	// "*" after an edit; New while dirty: Cancel keeps the project, Discard replaces it with an empty one (and a new
	// history).
	TEST_FUNCTION(newWhileDirtyPrompts)
	{
		TEST_START;
		using namespace FileWorkflowTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		SettingsFolder settings;
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		const QUuid latchRoot = window.session().context().project.root;
		TEST_ASSERT(!window.windowTitle().contains('*'));
		TEST_ASSERT(edit(window));
		TEST_ASSERT_M(window.windowTitle().contains('*'), "the title marks the edit: " + window.windowTitle().toStdString());

		bool seen = false;
		answer("fileWorkflow.savePrompt", QMessageBox::Cancel, seen);
		TEST_ASSERT(!window.files().newProject());
		TEST_ASSERT(seen);
		TEST_COMPARE(window.session().context().project.root, latchRoot);
		TEST_ASSERT(!window.session().isClean());

		// Discard, through the ribbon button.
		TEST_ASSERT(selectFileTab());
		QToolButton* newButton = UnitTest::Gui::find<QToolButton>("ribbon.file.new");
		TEST_ASSERT(newButton && newButton->isEnabled());
		UnitTest::Gui::onNextMessageBox(QStringLiteral("Discard"));
		TEST_ASSERT(UnitTest::Gui::click(newButton));
		const CommandContext& context = window.session().context();
		TEST_ASSERT(!context.project.root.isNull() && context.project.root != latchRoot);
		TEST_COMPARE(context.project.definitions().size(), size_t(1));
		TEST_ASSERT(window.session().isClean());
		TEST_COMPARE(window.session().undoStack().count(), 0);
		TEST_ASSERT(!window.windowTitle().contains('*'));
		TEST_ASSERT_M(window.windowTitle().contains(QObject::tr("Untitled")), window.windowTitle().toStdString());

		// A clean project is replaced without a prompt.
		TEST_ASSERT(window.files().newProject());
	}

	// A lock of a live owner (another host) offers the file read-only: Cancel opens nothing; read-only opens it
	// without a lock, and Save then asks for another file, which is locked.
	TEST_FUNCTION(liveLockOffersReadOnly)
	{
		TEST_START;
		using namespace FileWorkflowTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		SettingsFolder settings;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("shared.csim");
		TEST_ASSERT(saveLatchAs(path));
		const QString lockFile = ProjectLock::lockPath(path);
		TEST_ASSERT(writeLock(lockFile, "OTHER-PC", 4242, "colleague"));

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		UnitTest::Gui::onNextMessageBox(QStringLiteral("Cancel"));
		TEST_ASSERT(!window.files().open(path));
		TEST_ASSERT(window.session().context().project.root.isNull());

		bool seen = false;
		UnitTest::Gui::onNextWindow("fileWorkflow.readOnlyPrompt", [&seen](QWidget* box) {
			seen = box->findChild<QPushButton*>("fileWorkflow.readOnlyPrompt.open") != nullptr;
			UnitTest::Gui::click(box->findChild<QPushButton*>("fileWorkflow.readOnlyPrompt.open"));
		});
		TEST_ASSERT(window.files().open(path));
		TEST_ASSERT(seen);
		TEST_ASSERT(window.files().isReadOnly());
		TEST_ASSERT(window.files().lockedFile().isEmpty());
		TEST_ASSERT_M(window.windowTitle().contains(QObject::tr("read-only")), window.windowTitle().toStdString());
		LockOwner owner;
		TEST_ASSERT(ProjectLock::readOwner(lockFile, owner) && owner.host == "OTHER-PC");

		// Save of a read-only project asks for a file.
		const QString copy = dir.filePath("mine.csim");
		int asked = 0;
		window.files().setPathPrompt([&asked, copy](bool save, const QString&) {
			asked += save ? 1 : 100;
			return copy;
		});
		TEST_ASSERT(edit(window));
		TEST_ASSERT(window.files().save());
		TEST_COMPARE(asked, 1);
		TEST_ASSERT(!window.files().isReadOnly());
		TEST_ASSERT(window.files().lockedFile().compare(copy, Qt::CaseInsensitive) == 0);
		TEST_ASSERT(QFile::exists(ProjectLock::lockPath(copy)));
		TEST_ASSERT(ProjectLock::readOwner(lockFile, owner) && owner.host == "OTHER-PC");	// untouched
	}

	// A lock whose process is gone on this host is taken over without a question; closing removes it.
	TEST_FUNCTION(staleLockTakenOver)
	{
		TEST_START;
		using namespace FileWorkflowTestHelpers;

		SettingsFolder settings;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("crashed.csim");
		TEST_ASSERT(saveLatchAs(path));
		const QString lockFile = ProjectLock::lockPath(path);
		TEST_ASSERT(writeLock(lockFile, QSysInfo::machineHostName(), kDeadPid, "me"));

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.files().open(path));
		TEST_ASSERT(!window.files().isReadOnly());
		LockOwner owner;
		TEST_ASSERT(ProjectLock::readOwner(lockFile, owner));
		TEST_COMPARE(owner.pid, QCoreApplication::applicationPid());

		// A second window of this process finds the lock alive.
		{
			MainWindow second;
			UnitTest::Gui::onNextMessageBox(QStringLiteral("Cancel"));
			TEST_ASSERT(!second.files().open(path));
		}
		TEST_ASSERT(QFile::exists(lockFile));

		TEST_ASSERT(window.files().close());
		TEST_ASSERT(window.session().context().project.root.isNull());
		TEST_ASSERT(!QFile::exists(lockFile));
		TEST_COMPARE(window.windowTitle(), QObject::tr("Circuit Simulator"));
	}

	// Opened and saved-as files go to the front of the recent files, without duplicates; the list is kept in the
	// settings file and the menu opens an entry.
	TEST_FUNCTION(recentFilesUpdated)
	{
		TEST_START;
		using namespace FileWorkflowTestHelpers;

		SettingsFolder settings;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString a = QDir::toNativeSeparators(dir.filePath("a.csim"));
		const QString b = QDir::toNativeSeparators(dir.filePath("b.csim"));
		const QString c = QDir::toNativeSeparators(dir.filePath("c.csim"));
		TEST_ASSERT(saveLatchAs(a) && saveLatchAs(b));
		{
			MainWindow window;
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			TEST_ASSERT(window.files().recentFiles().isEmpty());
			TEST_ASSERT(window.files().open(a));
			TEST_ASSERT(window.files().open(b));
			TEST_ASSERT(window.files().saveAs(c));
			TEST_COMPARE(window.files().recentFiles(), QStringList({ c, b, a }));
			TEST_ASSERT(window.files().open(a));
			TEST_COMPARE(window.files().recentFiles(), QStringList({ a, c, b }));
			TEST_ASSERT(UnitTest::Gui::find<QToolButton>("ribbon.file.openRecent") != nullptr);
		}
		TEST_ASSERT(QFile::exists(settings.dir.filePath("recentFiles.json")));

		// A new window reads the list; its menu entry 2 (b) opens b.
		MainWindow window;
		TEST_COMPARE(window.files().recentFiles(), QStringList({ a, c, b }));
		QMenu* menu = window.files().recentMenu();
		TEST_ASSERT(menu && menu->objectName() == "menu.file.openRecent");
		QAction* entry = menu->findChild<QAction*>("file.recent.2");
		TEST_ASSERT(entry != nullptr);
		if (!entry)
			return;
		entry->trigger();
		TEST_COMPARE(QDir::toNativeSeparators(window.session().context().path), b);
		TEST_COMPARE(window.files().recentFiles(), QStringList({ b, a, c }));

		// At most ten entries.
		for (int i = 0; i < FileWorkflow::kRecentCount + 2; ++i)
			TEST_ASSERT(window.files().saveAs(dir.filePath(QStringLiteral("n%1.csim").arg(i))));
		TEST_COMPARE(window.files().recentFiles().size(), qsizetype(FileWorkflow::kRecentCount));
	}

	// An example opens as an untitled copy: Save asks for a file (once), then saves there.
	TEST_FUNCTION(exampleSaveAsksForPath)
	{
		TEST_START;
		using namespace FileWorkflowTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		SettingsFolder settings;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(ExampleTestHelpers::openExample(window, QStringLiteral("latch")));	// File > Open Example (T-146)
		TEST_ASSERT(!window.session().context().project.root.isNull());
		TEST_ASSERT(window.session().context().path.isEmpty());
		TEST_ASSERT(window.files().lockedFile().isEmpty());

		const QString path = dir.filePath("my latch.csim");
		int asked = 0;
		window.files().setPathPrompt([&asked, path](bool save, const QString&) {
			asked += save ? 1 : 100;
			return path;
		});
		QToolButton* save = UnitTest::Gui::find<QToolButton>("ribbon.file.save");
		TEST_ASSERT(save && save->isEnabled());
		TEST_ASSERT(UnitTest::Gui::click(save));
		TEST_COMPARE(asked, 1);
		TEST_ASSERT(QFile::exists(path));
		TEST_COMPARE(window.session().context().path, QDir::cleanPath(path));
		TEST_ASSERT_M(window.windowTitle().startsWith("my latch"), window.windowTitle().toStdString());
		TEST_ASSERT(QFile::exists(ProjectLock::lockPath(path)));

		TEST_ASSERT(edit(window));
		TEST_ASSERT(UnitTest::Gui::click(save));
		TEST_COMPARE(asked, 1);	// it has a file now
		TEST_ASSERT(window.session().isClean());
	}

	// Closing the window while dirty asks: Cancel keeps it open, Discard closes it and removes the lock.
	TEST_FUNCTION(closeWindowPrompts)
	{
		TEST_START;
		using namespace FileWorkflowTestHelpers;

		SettingsFolder settings;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("close.csim");
		TEST_ASSERT(saveLatchAs(path));
		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.files().open(path));
		TEST_ASSERT(QFile::exists(ProjectLock::lockPath(path)));
		TEST_ASSERT(edit(window));

		bool seen = false;
		answer("fileWorkflow.savePrompt", QMessageBox::Cancel, seen);
		TEST_ASSERT(!window.close());
		TEST_ASSERT(seen && window.isVisible());
		answer("fileWorkflow.savePrompt", QMessageBox::Discard, seen);
		TEST_ASSERT(window.close());
		TEST_ASSERT(seen);
		TEST_ASSERT(!QFile::exists(ProjectLock::lockPath(path)));
	}

	// A file that cannot be read shows its diagnostics in a message box; the project stays.
	TEST_FUNCTION(openFailureShowsBox)
	{
		TEST_START;
		using namespace FileWorkflowTestHelpers;

		SettingsFolder settings;
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString broken = dir.filePath("broken.csim");
		QFile file(broken);
		TEST_ASSERT(file.open(QIODevice::WriteOnly));
		file.write("{ not json");
		file.close();

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/latch.csim")));
		const QUuid root = window.session().context().project.root;
		QString details;
		UnitTest::Gui::onNextWindow("fileWorkflow.error", [&details](QWidget* window) {
			QMessageBox* box = qobject_cast<QMessageBox*>(window);
			if (!box)
				return;
			details = box->informativeText();
			box->accept();
		});
		TEST_ASSERT(!window.files().open(broken));
		TEST_ASSERT_M(details.contains("file.notJson"), details.toStdString());
		TEST_COMPARE(window.session().context().project.root, root);
		TEST_ASSERT_M(!QFile::exists(ProjectLock::lockPath(broken)), "a failed open leaves no lock");
		TEST_ASSERT(window.files().recentFiles().isEmpty());

		// The failure is also a row of the Messages panel (FileWorkflow::failed); file.new clears the panel.
		QTableWidget* rows = UnitTest::Gui::find<QTableWidget>("messages.table");
		TEST_ASSERT(rows != nullptr);
		if (!rows)
			return;
		bool listed = false;
		for (int row = 0; row < rows->rowCount(); ++row)
			listed = listed || rows->item(row, 0)->data(Qt::UserRole).toString() == QStringLiteral("file.notJson");
		TEST_ASSERT(listed);
		TEST_ASSERT(window.messages().count(Diagnostic::Severity::Error) >= 1);
		TEST_ASSERT(window.files().newProject());	// the example is clean: no prompt
		TEST_COMPARE(rows->rowCount(), 0);
	}
};

TEST_INSTANTIATE(TST_fileWorkflow);
