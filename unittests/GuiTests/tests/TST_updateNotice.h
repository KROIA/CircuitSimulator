// @file TST_updateNotice.h
// @brief The update check in the window (T-223): with a fake fetcher (no network) a newer release shows the status-bar
// notice "Version 0.6.0 available"; the portable click opens the release page and downloads nothing; the window starts
// no check by itself; Settings, group Updates: the checkbox turns the daily check off (saved), Check now looks at once
// and shows the result. A temporary settings folder each (FileWorkflowTestHelpers::SettingsFolder). Review aid: when
// the environment variable CS_UPDATE_SCREENSHOTS names a folder, the notice and the Settings page are written there as
// update-notice.png and update-settings.png.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_fileWorkflow.h"
#include "tests/TST_settings.h"
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QStatusBar>
#include <QToolButton>
#include <map>
#include <memory>

namespace UpdateNoticeTestHelpers
{
	using namespace CircuitSimulator;

	// Answers JSON from a table at once; never downloads.
	class FakeFetcher : public UpdateFetcher
	{
	public:
		std::map<QString, QByteArray> answers;
		QStringList jsonRequests;
		QStringList downloads;

		void fetchJson(const QUrl& url, JsonDone done) override
		{
			jsonRequests << url.toString();
			const auto found = answers.find(url.toString());
			if (found == answers.end())
				done(false, QByteArray(), QStringLiteral("Host not found"));
			else
				done(true, found->second, QString());
		}
		void download(const QUrl& url, const QString&, Progress, DownloadDone done) override
		{
			downloads << url.toString();
			done(false, QStringLiteral("no downloads in tests"));
		}
		void cancel() override {}
	};

	inline QByteArray fixture()
	{
		QFile file(QStringLiteral(CS_FIXTURES_DIR "/update/release-latest.json"));
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	// Puts a fake fetcher (answering the default repository with the v0.6.0 fixture) into the window; the app is 0.5.1.
	inline FakeFetcher* useFake(MainWindow& window)
	{
		auto fetcher = std::make_unique<FakeFetcher>();
		FakeFetcher* fake = fetcher.get();
		fake->answers[UpdateCheck::latestReleaseUrl(UpdateCheck::defaultRepository()).toString()] = fixture();
		window.updates().checker().setFetcher(std::move(fetcher));
		window.updates().checker().setCurrentVersion(QStringLiteral("0.5.1"));
		window.updates().checker().setPortable(false);
		return fake;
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
		ADD_TEST(TST_updateNotice::noticeShowsNewerVersion);
		ADD_TEST(TST_updateNotice::settingsCheckboxAndCheckNow);
	}

private:
	TEST_FUNCTION(noticeShowsNewerVersion)
	{
		TEST_START;
		using namespace UpdateNoticeTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		FakeFetcher* fake = useFake(window);
		QToolButton* notice = window.statusBar()->findChild<QToolButton*>(QStringLiteral("statusBar.update"));
		TEST_ASSERT(notice != nullptr);
		if (!notice)
			return;
		TEST_ASSERT(!notice->isVisible());	// the window starts no check by itself
		TEST_ASSERT(fake->jsonRequests.isEmpty());

		window.updates().checkIfDue();
		TEST_COMPARE(fake->jsonRequests.size(), qsizetype(1));
		TEST_ASSERT(notice->isVisible());
		TEST_COMPARE(notice->text(), QStringLiteral("Version 0.6.0 available"));
		TEST_ASSERT(AppSettingsStore::instance().updateLastCheck().isValid());	// saved: no second check today
		window.updates().checkIfDue();
		TEST_COMPARE(fake->jsonRequests.size(), qsizetype(1));
		saveShot(&window, QStringLiteral("update-notice.png"));

		// Portable: the click opens the release page, nothing is downloaded, no dialog.
		window.updates().checker().setPortable(true);
		QStringList opened;
		window.updates().setUrlOpener([&opened](const QUrl& url) {
			opened << url.toString();
			return true;
		});
		TEST_ASSERT(UnitTest::Gui::click(notice));
		TEST_COMPARE(opened, QStringList{ QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/tag/v0.6.0") });
		TEST_ASSERT(fake->downloads.isEmpty());
		TEST_ASSERT(QApplication::activeModalWidget() == nullptr);

		// Up to date again: the notice goes.
		fake->answers.begin()->second = QByteArray(fixture()).replace("v0.6.0", "v0.5.1");
		window.updates().checkNow();
		TEST_ASSERT(!notice->isVisible());
		window.updates().setUrlOpener({});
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
				UnitTest::Gui::click(checkNow);	// whatever the checkbox and the last check say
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
		QToolButton* notice = window.statusBar()->findChild<QToolButton*>(QStringLiteral("statusBar.update"));
		TEST_ASSERT(notice && notice->isVisible());

		// Saved off: the daily check does not fetch any more.
		TEST_ASSERT(saved);
		TEST_ASSERT(!AppSettingsStore::instance().updateCheckEnabled());
		TEST_ASSERT(settingsFile().value("updates").toObject().value("checkForUpdates").toBool(true) == false);
		TEST_ASSERT(!window.updates().checker().isEnabled());
		window.updates().checker().setLastCheck(QDateTime());
		TEST_ASSERT(window.updates().checker().checkIfDue() == UpdateChecker::Result::Disabled);
		TEST_COMPARE(fake->jsonRequests.size(), qsizetype(1));
	}
};

TEST_INSTANTIATE(TST_updateNotice);
