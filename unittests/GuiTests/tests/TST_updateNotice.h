// @file TST_updateNotice.h
// @brief The update check in the window (T-223, T-237): with a fake fetcher (no network) the update button
// "updateButton" in the ribbon's top right corner is hidden at the start and shows, with the tooltip "Version 0.6.0
// available (installed 0.5.1). Click for the options.", once a check finds a newer version; it stays hidden
// for the same or an older version and for a failed check. A click only opens the button's menu (T-241) and downloads
// nothing; its "Download and install" (clickInstall) opens the release page when portable and downloads nothing, and
// when installed downloads through the fake fetcher (the tooltip and icon follow the progress), verifies
// the checksum and calls the injected launcher with the installer and /SILENT /CLOSEAPPLICATIONS /RELAUNCH (no process
// starts; the window's close is refused, so the test app does not quit). The window starts no check by itself.
// Settings, group Updates: the checkbox turns the check at start off (saved), Check now looks at once and shows the
// result. Reopen (T-238): when the launcher is called, updateState/reopenProject holds the open project's file (on disk;
// also after Save or Discard in the save prompt), nothing for an untitled project, nothing after a cancelled or failed
// download or a failed launch; reopenAtStart opens the recorded file once and clears the key, a missing file only
// clears it, a project on the command line wins. A temporary settings folder each (FileWorkflowTestHelpers::SettingsFolder); downloads go to a temporary TEMP
// folder. Review aid: when the environment variable CS_UPDATE_SCREENSHOTS names a folder, the window with the button
// (light and dark theme), the button while downloading and the Settings page are written there.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_fileWorkflow.h"
#include "tests/TST_settings.h"
#include <QCheckBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <map>
#include <memory>

namespace UpdateNoticeTestHelpers
{
	using namespace CircuitSimulator;

	// Answers JSON from a table at once. Downloads wait in `pending` until the test finishes them (finishDownload).
	class FakeFetcher : public UpdateFetcher
	{
	public:
		struct Download
		{
			QString url;
			QString path;
			Progress progress;
			DownloadDone done;
		};

		std::map<QString, QByteArray> answers;
		QStringList jsonRequests;
		QStringList downloads;
		std::vector<Download> pending;

		void fetchJson(const QUrl& url, JsonDone done) override
		{
			jsonRequests << url.toString();
			const auto found = answers.find(url.toString());
			if (found == answers.end())
				done(false, QByteArray(), QStringLiteral("Host not found"));
			else
				done(true, found->second, QString());
		}
		void download(const QUrl& url, const QString& path, Progress progress, DownloadDone done) override
		{
			downloads << url.toString();
			pending.push_back({ url.toString(), path, std::move(progress), std::move(done) });
		}
		void cancel() override
		{
			std::vector<Download> running;
			running.swap(pending);
			for (Download& download : running)
				download.done(false, QStringLiteral("cancelled"));
		}

		// Writes `content` into the first pending download's file and reports it done.
		bool finishDownload(const QByteArray& content)
		{
			if (pending.empty())
				return false;
			Download download = std::move(pending.front());
			pending.erase(pending.begin());
			QFile file(download.path);
			const bool written = file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size();
			file.close();
			download.done(written, written ? QString() : file.errorString());
			return written;
		}
	};

	// Refuses the window's close (counts it), so the update's "close the window and quit" does not end the test app.
	class CloseRefuser : public QObject
	{
	public:
		int closes = 0;
		bool eventFilter(QObject* watched, QEvent* event) override
		{
			if (event->type() == QEvent::Close)
			{
				++closes;
				event->ignore();
				return true;
			}
			return QObject::eventFilter(watched, event);
		}
	};

	// Points TMP/TEMP (QDir::tempPath, so UpdateNotice::downloadFolder) at `folder` while it lives.
	struct TempRedirect
	{
		QByteArray tmp = qgetenv("TMP");
		QByteArray temp = qgetenv("TEMP");
		explicit TempRedirect(const QString& folder)
		{
			QDir().mkpath(folder);
			qputenv("TMP", QDir::toNativeSeparators(folder).toLocal8Bit());
			qputenv("TEMP", QDir::toNativeSeparators(folder).toLocal8Bit());
		}
		~TempRedirect()
		{
			qputenv("TMP", tmp);
			qputenv("TEMP", temp);
		}
	};

	inline QByteArray fixture()
	{
		QFile file(QStringLiteral(CS_FIXTURES_DIR "/update/release-latest.json"));
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	inline QString apiUrl()
	{
		return UpdateCheck::latestReleaseUrl(UpdateCheck::defaultRepository()).toString();
	}

	// Puts a fake fetcher (answering the default repository with the v0.6.0 fixture) into the window; the app is 0.5.1.
	inline FakeFetcher* useFake(MainWindow& window)
	{
		auto fetcher = std::make_unique<FakeFetcher>();
		FakeFetcher* fake = fetcher.get();
		fake->answers[apiUrl()] = fixture();
		window.updates().checker().setFetcher(std::move(fetcher));
		window.updates().checker().setCurrentVersion(QStringLiteral("0.5.1"));
		window.updates().checker().setPortable(false);
		return fake;
	}

	// The download's checksum and installer content.
	inline QByteArray fakeInstaller()
	{
		return QByteArray("fake installer of 0.6.0 ").repeated(64);
	}
	inline QByteArray fakeChecksum()
	{
		return QCryptographicHash::hash(fakeInstaller(), QCryptographicHash::Sha256).toHex() + "  CircuitSim-Setup-0.6.0.exe\n";
	}

	// The update button in the corner of the ribbon's tab widget.
	inline QToolButton* updateButton(MainWindow& window)
	{
		return window.findChild<QToolButton*>(QStringLiteral("updateButton"));
	}

	// T-241: a click on the button opens its menu (nothing more); its entry "update.install" takes the update. False
	// when the menu does not open or the entry is disabled.
	// The progress dialog of a round before closes with WA_DeleteOnClose; its deferred delete, processed by the click's
	// event processing right after the menu shows, closes the open popup (the menu). So it must be gone first.
	inline bool clickInstall(UpdateNotice& updates, QToolButton* button)
	{
		if (!UnitTest::Gui::waitFor([]() { return UnitTest::Gui::findWidget(QStringLiteral("dialog.updateDownload")) == nullptr; }, 5000))
			return false;
		if (!button || !UnitTest::Gui::click(button))
			return false;
		QMenu* menu = updates.menu();
		if (!menu || !menu->isVisible())
			return false;
		QAction* install = nullptr;
		for (QAction* entry : menu->actions())
			if (entry->objectName() == QLatin1String("update.install"))
				install = entry;
		menu->hide();
		if (!install || !install->isEnabled())
			return false;
		install->trigger();
		return true;
	}

	inline void saveShot(QWidget* widget, const QString& name)
	{
		const QString folder = qEnvironmentVariable("CS_UPDATE_SCREENSHOTS");
		if (folder.isEmpty() || !widget)
			return;
		QDir().mkpath(folder);
		widget->grab().save(QDir(folder).filePath(name));
	}
}

class TST_updateNotice : public UnitTest::Test
{
	TEST_CLASS(TST_updateNotice)
public:
	TST_updateNotice()
		: Test("TST_updateNotice")
	{
		ADD_TEST(TST_updateNotice::buttonShowsNewerVersion);
		ADD_TEST(TST_updateNotice::buttonHiddenWithoutNewerVersion);
		ADD_TEST(TST_updateNotice::clickDownloadsAndRelaunches);
		ADD_TEST(TST_updateNotice::settingsCheckboxAndCheckNow);
		ADD_TEST(TST_updateNotice::launchRecordsOpenProject);
		ADD_TEST(TST_updateNotice::noRecordWithoutLaunch);
		ADD_TEST(TST_updateNotice::reopenAtStartOnce);
	}

private:
	TEST_FUNCTION(buttonShowsNewerVersion)
	{
		TEST_START;
		using namespace UpdateNoticeTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		FakeFetcher* fake = useFake(window);
		QToolButton* button = updateButton(window);
		TEST_ASSERT(button != nullptr);
		if (!button)
			return;
		// In the ribbon's top right corner, not in the status bar (T-237).
		QTabWidget* tabs = window.ribbon().getTabWidget();
		TEST_ASSERT(tabs && tabs->cornerWidget(Qt::TopRightCorner) == button);
		TEST_ASSERT(window.statusBar()->findChild<QToolButton*>(QStringLiteral("statusBar.update")) == nullptr);
		TEST_ASSERT(!button->isVisible());	// the window starts no check by itself
		TEST_ASSERT(fake->jsonRequests.isEmpty());

		window.updates().checkAtStart();
		TEST_COMPARE(fake->jsonRequests.size(), qsizetype(1));
		TEST_ASSERT(button->isVisible());
		TEST_COMPARE(button->toolTip(), QStringLiteral("Version 0.6.0 available (installed 0.5.1). Click for the options."));
		TEST_COMPARE(button->toolButtonStyle(), Qt::ToolButtonIconOnly);
		TEST_ASSERT(!button->icon().isNull());
		// Right of the tabs, inside the window (the tab widget lays its corner out on the next event loop pass).
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, button]() { return button->mapTo(&window, QPoint(0, 0)).x() > window.width() / 2; }, 2000));
		TEST_ASSERT(button->mapTo(&window, QPoint(button->width(), 0)).x() <= window.width());
		TEST_ASSERT(button->width() > 0 && button->height() > 0);
		TEST_ASSERT(AppSettingsStore::instance().updateLastCheck().isValid());	// information only
		// Every start checks (no daily limit, T-237).
		window.updates().checkAtStart();
		TEST_COMPARE(fake->jsonRequests.size(), qsizetype(2));
		TEST_ASSERT(button->isVisible());
		if (!qEnvironmentVariable("CS_UPDATE_SCREENSHOTS").isEmpty())
		{
			const QString theme = AppSettingsStore::instance().theme();
			AppSettingsStore::instance().setTheme(QStringLiteral("light"));
			QCoreApplication::processEvents();
			saveShot(&window, QStringLiteral("update-button-light.png"));
			saveShot(window.ribbon().getTabWidget(), QStringLiteral("update-ribbon-light.png"));
			AppSettingsStore::instance().setTheme(QStringLiteral("dark"));
			QCoreApplication::processEvents();
			saveShot(&window, QStringLiteral("update-button-dark.png"));
			saveShot(window.ribbon().getTabWidget(), QStringLiteral("update-ribbon-dark.png"));
			AppSettingsStore::instance().setTheme(theme);
			QCoreApplication::processEvents();
		}

		// T-241: the click only opens the menu, below the button; nothing is downloaded.
		TEST_ASSERT(UnitTest::Gui::click(button));
		QMenu* menu = window.updates().menu();
		TEST_ASSERT(menu && menu->isVisible());
		if (menu)
		{
			TEST_ASSERT(menu->pos().y() >= button->mapToGlobal(QPoint(0, button->height())).y() - 1);
			menu->hide();
		}
		TEST_ASSERT(fake->downloads.isEmpty());
		TEST_ASSERT(QApplication::activeModalWidget() == nullptr);

		// Portable: the same tooltip; Download and install opens the release page, nothing is downloaded, no dialog.
		window.updates().checker().setPortable(true);
		window.updates().checkNow();
		TEST_COMPARE(button->toolTip(), QStringLiteral("Version 0.6.0 available (installed 0.5.1). Click for the options."));
		QStringList opened;
		window.updates().setUrlOpener([&opened](const QUrl& url) {
			opened << url.toString();
			return true;
		});
		TEST_ASSERT(clickInstall(window.updates(), button));
		TEST_COMPARE(opened, QStringList{ QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/tag/v0.6.0") });
		TEST_ASSERT(fake->downloads.isEmpty());
		TEST_ASSERT(QApplication::activeModalWidget() == nullptr);

		// Up to date again: the button goes.
		fake->answers.begin()->second = QByteArray(fixture()).replace("v0.6.0", "v0.5.1");
		window.updates().checkNow();
		TEST_ASSERT(!button->isVisible());
		window.updates().setUrlOpener({});
	}

	// The same or an older version, or a failed check (no network): the button stays hidden, no dialog.
	TEST_FUNCTION(buttonHiddenWithoutNewerVersion)
	{
		TEST_START;
		using namespace UpdateNoticeTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		FakeFetcher* fake = useFake(window);
		QToolButton* button = updateButton(window);
		TEST_ASSERT(button != nullptr);
		if (!button)
			return;
		UpdateChecker& checker = window.updates().checker();

		fake->answers[apiUrl()] = QByteArray(fixture()).replace("v0.6.0", "v0.5.1");	// the same
		TEST_ASSERT(checker.checkAtStart() == UpdateChecker::Result::UpToDate);
		TEST_ASSERT(!button->isVisible());

		fake->answers[apiUrl()] = QByteArray(fixture()).replace("v0.6.0", "v0.4.2");	// older
		TEST_ASSERT(checker.checkAtStart() == UpdateChecker::Result::UpToDate);
		TEST_ASSERT(!button->isVisible());

		fake->answers.clear();	// no network
		TEST_ASSERT(checker.checkAtStart() == UpdateChecker::Result::Failed);
		TEST_ASSERT(!button->isVisible());
		TEST_COMPARE(fake->jsonRequests.size(), qsizetype(3));
		TEST_ASSERT(fake->downloads.isEmpty());
		TEST_ASSERT(QApplication::activeModalWidget() == nullptr);

		// A failed check later does not take back a found update.
		fake->answers[apiUrl()] = fixture();
		TEST_ASSERT(checker.checkAtStart() == UpdateChecker::Result::Available);
		TEST_ASSERT(button->isVisible());
		fake->answers.clear();
		TEST_ASSERT(checker.checkNow() == UpdateChecker::Result::Failed);
		TEST_ASSERT(button->isVisible());
	}

	// Installed: the click downloads through the fake fetcher (progress on the button), verifies the checksum and starts
	// the installer through the launcher with the relaunch switch.
	TEST_FUNCTION(clickDownloadsAndRelaunches)
	{
		TEST_START;
		using namespace UpdateNoticeTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		TempRedirect redirect(temp.path());

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		FakeFetcher* fake = useFake(window);
		QToolButton* button = updateButton(window);
		TEST_ASSERT(button != nullptr);
		if (!button)
			return;
		UpdateNotice& updates = window.updates();
		QString program;
		QStringList arguments;
		int launches = 0;
		updates.setLauncher([&](const QString& p, const QStringList& a) {
			program = p;	// starts no process
			arguments = a;
			++launches;
			return true;
		});
		CloseRefuser refuser;
		window.installEventFilter(&refuser);

		updates.checkAtStart();
		TEST_ASSERT(button->isVisible());
		TEST_ASSERT(clickInstall(updates, button));	// a clean window: no save prompt

		// The checksum first, then the installer.
		const QByteArray installer = QByteArray("fake installer of 0.6.0 ").repeated(64);
		const QString setupName = QStringLiteral("CircuitSim-Setup-0.6.0.exe");
		const QByteArray checksum = QCryptographicHash::hash(installer, QCryptographicHash::Sha256).toHex() + "  " + setupName.toUtf8() + "\n";
		TEST_COMPARE(fake->downloads.size(), qsizetype(1));
		TEST_ASSERT(fake->downloads.value(0).endsWith(QStringLiteral("CircuitSim-Setup-0.6.0.exe.sha256")));
		TEST_COMPARE(button->toolTip(), QStringLiteral("Downloading version 0.6.0..."));
		// While it downloads the menu still opens, its Download and install disabled.
		{
			QMenu* menu = updates.showMenu(button->mapToGlobal(button->rect().bottomLeft()));
			TEST_ASSERT(menu && menu->isVisible());
			if (menu)
			{
				for (QAction* entry : menu->actions())
					if (entry->objectName() == QLatin1String("update.install"))
						TEST_ASSERT(!entry->isEnabled());
				menu->hide();
			}
		}
		TEST_ASSERT(fake->finishDownload(checksum));
		TEST_COMPARE(fake->downloads.size(), qsizetype(2));
		TEST_ASSERT(fake->downloads.value(1).endsWith(setupName));
		TEST_ASSERT(!fake->pending.empty());
		if (fake->pending.empty())
			return;
		fake->pending.front().progress(installer.size() / 2, installer.size());
		TEST_COMPARE(button->toolTip(), QStringLiteral("Downloading version 0.6.0: 50 %"));
		QWidget* progress = UnitTest::Gui::find<QWidget>(QStringLiteral("dialog.updateDownload"));
		TEST_ASSERT(progress && progress->isVisible());
		saveShot(window.ribbon().getTabWidget(), QStringLiteral("update-ribbon-downloading.png"));
		TEST_COMPARE(launches, 0);
		TEST_ASSERT(fake->finishDownload(installer));

		TEST_COMPARE(launches, 1);
		TEST_COMPARE(program, QDir::toNativeSeparators(QDir(UpdateNotice::downloadFolder()).filePath(setupName)));
		TEST_ASSERT(QDir::cleanPath(UpdateNotice::downloadFolder()).startsWith(QDir::cleanPath(temp.path()), Qt::CaseInsensitive));
		TEST_COMPARE(arguments, (QStringList{ QStringLiteral("/SILENT"), QStringLiteral("/CLOSEAPPLICATIONS"), QStringLiteral("/RELAUNCH") }));
		TEST_COMPARE(arguments, UpdateNotice::installerArguments());
		TEST_ASSERT_M(refuser.closes >= 1, "the window tried to close for the installer");
		TEST_ASSERT(UnitTest::Gui::waitFor([]() { return QApplication::activeModalWidget() == nullptr; }, 5000));
		TEST_COMPARE(button->toolTip(), QStringLiteral("Version 0.6.0 available (installed 0.5.1). Click for the options."));
		window.removeEventFilter(&refuser);
		updates.setLauncher({});
		QFile::remove(QDir::fromNativeSeparators(program));
	}

	TEST_FUNCTION(settingsCheckboxAndCheckNow)
	{
		TEST_START;
		using namespace UpdateNoticeTestHelpers;
		using namespace SettingsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		FakeFetcher* fake = useFake(window);
		TEST_ASSERT(AppSettingsStore::instance().updateCheckEnabled());	// default on
		TEST_COMPARE(AppSettingsStore::instance().updateRepository(), QStringLiteral("KROIA/CircuitSimulator"));

		bool found = false;
		bool saved = false;
		bool checkedBefore = false;
		QString status;
		QString placeholder;
		UnitTest::Gui::onNextWindow("settingsDialog", [&](QWidget* dialog) {
			const QString group = QCoreApplication::translate("CircuitSimulator::AppSettingsStore", "Updates");
			const bool shown = showGroup(dialog, group);
			QCheckBox* enabled = dialog->findChild<QCheckBox*>(QStringLiteral("settings.updates.enabled"));
			QLineEdit* repository = dialog->findChild<QLineEdit*>(QStringLiteral("settings.updates.repository"));
			QToolButton* checkNow = dialog->findChild<QToolButton*>(QStringLiteral("settings.updates.checkNow"));
			QLabel* label = dialog->findChild<QLabel*>(QStringLiteral("settings.updates.status"));
			found = shown && enabled && repository && checkNow && label && enabled->isVisible() && checkNow->isVisible();
			if (found)
			{
				placeholder = repository->placeholderText();
				checkedBefore = enabled->isChecked();
				UnitTest::Gui::click(checkNow);	// whatever the checkbox says
				status = label->text();
				saveShot(dialog, QStringLiteral("update-settings.png"));
				enabled->setChecked(false);
				saved = UnitTest::Gui::click(button(dialog, "save_pushButton"));
			}
			closeIfOpen(dialog);
		});
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.settings"))));
		TEST_ASSERT(QApplication::activeModalWidget() == nullptr);
		TEST_ASSERT_M(found, "the Updates group shows the checkbox, the repository, Check now and its result");
		TEST_ASSERT(checkedBefore);
		TEST_COMPARE(placeholder, QStringLiteral("KROIA/CircuitSimulator"));
		TEST_COMPARE(status, QStringLiteral("Version 0.6.0 is available."));
		TEST_COMPARE(fake->jsonRequests.size(), qsizetype(1));
		QToolButton* notice = updateButton(window);
		TEST_ASSERT(notice && notice->isVisible());

		// Saved off: the check at start does not fetch any more.
		TEST_ASSERT(saved);
		TEST_ASSERT(!AppSettingsStore::instance().updateCheckEnabled());
		TEST_ASSERT(settingsFile().value("updates").toObject().value("checkForUpdates").toBool(true) == false);
		TEST_ASSERT(!window.updates().checker().isEnabled());
		TEST_ASSERT(window.updates().checker().checkAtStart() == UpdateChecker::Result::Disabled);
		TEST_COMPARE(fake->jsonRequests.size(), qsizetype(1));
	}

	// T-238: the launcher sees updateState/reopenProject written (in the store and in settings.json): the saved file
	// after Save in the prompt and after Discard, nothing for an untitled project (a stale value goes).
	TEST_FUNCTION(launchRecordsOpenProject)
	{
		TEST_START;
		using namespace UpdateNoticeTestHelpers;
		using namespace FileWorkflowTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		SettingsFolder settings;
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		TempRedirect redirect(QDir(temp.path()).filePath(QStringLiteral("tmp")));
		const QString file = QDir(temp.path()).filePath(QStringLiteral("project.csim"));
		TEST_ASSERT(saveLatchAs(file));

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		FakeFetcher* fake = useFake(window);
		UpdateNotice& updates = window.updates();
		QStringList recorded;	// the key at each launch
		QStringList onDisk;
		updates.setLauncher([&](const QString&, const QStringList&) {
			recorded << AppSettingsStore::instance().updateReopenProject();
			onDisk << SettingsTestHelpers::settingsFile().value("updateState").toObject().value("reopenProject").toString();
			return true;
		});
		CloseRefuser refuser;
		window.installEventFilter(&refuser);
		updates.checkAtStart();
		QToolButton* button = updateButton(window);
		TEST_ASSERT(button && button->isVisible());
		if (!button)
			return;
		const auto update = [&]() {
			if (!clickInstall(window.updates(), button))
				return false;
			return fake->finishDownload(fakeChecksum()) && fake->finishDownload(fakeInstaller());
		};

		// Changed, Save in the prompt: the file.
		TEST_ASSERT(window.openProject(file));
		TEST_ASSERT(edit(window));
		bool seen = false;
		answer("fileWorkflow.savePrompt", QMessageBox::Save, seen);
		TEST_ASSERT(update());
		TEST_ASSERT(seen);
		TEST_ASSERT(window.session().isClean());
		// Changed, Discard: the saved file.
		TEST_ASSERT(edit(window));
		answer("fileWorkflow.savePrompt", QMessageBox::Discard, seen);
		TEST_ASSERT(update());
		TEST_ASSERT(seen);
		// Untitled (a new project): nothing; the value of the round before goes.
		answer("fileWorkflow.savePrompt", QMessageBox::Discard, seen);
		TEST_ASSERT(window.files().newProject());
		TEST_ASSERT(seen);
		TEST_ASSERT(update());
		TEST_COMPARE(recorded, (QStringList{ file, file, QString() }));
		TEST_COMPARE(onDisk, recorded);
		TEST_ASSERT(UnitTest::Gui::waitFor([]() { return QApplication::activeModalWidget() == nullptr; }, 5000));
		window.removeEventFilter(&refuser);
		updates.setLauncher({});
	}

	// T-238: Cancel in the save prompt, a cancelled download, a failed download and a failed launch leave the key empty.
	TEST_FUNCTION(noRecordWithoutLaunch)
	{
		TEST_START;
		using namespace UpdateNoticeTestHelpers;
		using namespace FileWorkflowTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		SettingsFolder settings;
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		TempRedirect redirect(QDir(temp.path()).filePath(QStringLiteral("tmp")));
		const QString file = QDir(temp.path()).filePath(QStringLiteral("project.csim"));
		TEST_ASSERT(saveLatchAs(file));

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		FakeFetcher* fake = useFake(window);
		UpdateNotice& updates = window.updates();
		int launches = 0;
		bool launchResult = true;
		updates.setLauncher([&](const QString&, const QStringList&) {
			++launches;
			return launchResult;
		});
		CloseRefuser refuser;
		window.installEventFilter(&refuser);
		updates.checkAtStart();
		QToolButton* button = updateButton(window);
		TEST_ASSERT(button && button->isVisible());
		if (!button)
			return;
		TEST_ASSERT(window.openProject(file));
		AppSettingsStore& store = AppSettingsStore::instance();

		// Cancel in the save prompt: no download.
		TEST_ASSERT(edit(window));
		bool seen = false;
		answer("fileWorkflow.savePrompt", QMessageBox::Cancel, seen);
		TEST_ASSERT(clickInstall(updates, button));
		TEST_ASSERT(seen);
		TEST_ASSERT(fake->downloads.isEmpty());
		TEST_ASSERT(store.updateReopenProject().isEmpty());
		TEST_ASSERT(window.files().save());	// clean again

		// The download cancelled with the Cancel button of its progress dialog.
		TEST_ASSERT(clickInstall(updates, button));
		QWidget* progress = UnitTest::Gui::find<QWidget>(QStringLiteral("dialog.updateDownload"));
		QPushButton* cancel = progress ? progress->findChild<QPushButton*>() : nullptr;
		TEST_ASSERT(cancel != nullptr);
		if (cancel)
			TEST_ASSERT(UnitTest::Gui::click(cancel));
		TEST_ASSERT(fake->pending.empty());
		TEST_ASSERT(store.updateReopenProject().isEmpty());

		// A failed download (the message box is answered).
		TEST_ASSERT(clickInstall(updates, button));
		TEST_ASSERT(!fake->pending.empty());
		answer("dialog.updateFailed", QMessageBox::Ok, seen);
		if (!fake->pending.empty())
		{
			FakeFetcher::Download download = std::move(fake->pending.front());
			fake->pending.erase(fake->pending.begin());
			download.done(false, QStringLiteral("Host not found"));
		}
		TEST_ASSERT(seen);
		TEST_ASSERT(store.updateReopenProject().isEmpty());

		// A refused checksum.
		answer("dialog.updateFailed", QMessageBox::Ok, seen);
		TEST_ASSERT(clickInstall(updates, button));
		TEST_ASSERT(fake->finishDownload(fakeChecksum()));
		TEST_ASSERT(fake->finishDownload(QByteArray("another installer")));
		TEST_ASSERT(seen);
		TEST_ASSERT(store.updateReopenProject().isEmpty());
		TEST_COMPARE(launches, 0);

		// A launch that fails clears the key it wrote.
		launchResult = false;
		answer("dialog.updateFailed", QMessageBox::Ok, seen);
		TEST_ASSERT(clickInstall(updates, button));
		TEST_ASSERT(fake->finishDownload(fakeChecksum()));
		TEST_ASSERT(fake->finishDownload(fakeInstaller()));
		TEST_COMPARE(launches, 1);
		TEST_ASSERT(seen);
		TEST_ASSERT(store.updateReopenProject().isEmpty());
		TEST_ASSERT(SettingsTestHelpers::settingsFile().value("updateState").toObject().value("reopenProject").toString().isEmpty());
		TEST_COMPARE(refuser.closes, 0);
		TEST_ASSERT(QApplication::activeModalWidget() == nullptr);
		window.removeEventFilter(&refuser);
		updates.setLauncher({});
	}

	// T-238: the start after an update opens the recorded file once; a missing file only clears the key (no dialog);
	// a project of the command line wins and the key still goes.
	TEST_FUNCTION(reopenAtStartOnce)
	{
		TEST_START;
		using namespace FileWorkflowTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		SettingsFolder settings;
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		const QString file = QDir(temp.path()).filePath(QStringLiteral("project.csim"));
		TEST_ASSERT(saveLatchAs(file));
		AppSettingsStore& store = AppSettingsStore::instance();

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		UpdateNotice& updates = window.updates();

		// Nothing recorded: nothing happens.
		TEST_ASSERT(!updates.reopenAtStart(false));
		TEST_ASSERT(window.files().projectFile().isEmpty());

		// Recorded: opened as Open does (locked, in the recent files), the key cleared, once only.
		TEST_ASSERT(store.setUpdateReopenProject(file));
		TEST_ASSERT(updates.reopenAtStart(false));
		TEST_COMPARE(window.files().projectFile(), file);
		TEST_ASSERT(!window.files().lockedFile().isEmpty());
		TEST_ASSERT(store.updateReopenProject().isEmpty());
		TEST_ASSERT(SettingsTestHelpers::settingsFile().value("updateState").toObject().value("reopenProject").toString().isEmpty());
		TEST_ASSERT(!updates.reopenAtStart(false));
		TEST_ASSERT(window.files().close());

		// A project on the command line wins: nothing opened, the key cleared.
		TEST_ASSERT(store.setUpdateReopenProject(file));
		TEST_ASSERT(!updates.reopenAtStart(true));
		TEST_ASSERT(window.files().projectFile().isEmpty());
		TEST_ASSERT(store.updateReopenProject().isEmpty());

		// A missing file: one log line, no dialog, the key cleared.
		TEST_ASSERT(store.setUpdateReopenProject(QDir(temp.path()).filePath(QStringLiteral("gone.csim"))));
		TEST_ASSERT(!updates.reopenAtStart(false));
		TEST_ASSERT(QApplication::activeModalWidget() == nullptr);
		TEST_ASSERT(window.files().projectFile().isEmpty());
		TEST_ASSERT(store.updateReopenProject().isEmpty());
	}
};

TEST_INSTANTIATE(TST_updateNotice);
