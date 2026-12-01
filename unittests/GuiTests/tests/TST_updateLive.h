// @file TST_updateLive.h
// @brief Opt-in LIVE test of the update check (T-223) against the real GitHub release v0.6.99 of KROIA/CircuitSimulator,
// with the real NetworkUpdateFetcher (no fake). Does nothing (passes, logs "skipped") unless the environment variable
// CS_LIVE_UPDATE_TEST=1 is set. When set:
// - check: UpdateChecker::checkNow finds 0.6.99 (newer than the app), its release page and both assets;
// - download: apply() (installed mode) into .claude/tmp/update-live/ gives installerReady; size and SHA-256 match the
//   published values; a tampered checksum (the real download, its .sha256 rewritten) gives installFailed and no files;
// - notice: a MainWindow (temporary settings folder) shows "Version 0.6.99 available"; its click downloads, verifies and
//   calls the injected launcher stub with the installer and installerArguments(). The stub starts NO process, the
//   window's close is refused (so the app does not quit), the download is deleted at the end.
// Never runs the downloaded Setup. Everything it downloads lands under .claude/tmp/update-live/ and is deleted.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_fileWorkflow.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QStatusBar>
#include <QToolButton>
#include <memory>
#include <optional>

namespace UpdateLiveTestHelpers
{
	using namespace CircuitSimulator;

	constexpr int kNetworkTimeoutMs = 60000;
	constexpr int kDownloadTimeoutMs = 300000;
	inline const QString kVersion = QStringLiteral("0.6.99");
	inline const QString kSetupName = QStringLiteral("CircuitSim-Setup-0.6.99.exe");
	inline const QString kSha256 = QStringLiteral("4ff87cd334aec93b7ff020835225ea53f5af851159807957c1962e7e582c2464");
	constexpr qint64 kSetupSize = 24067613;

	inline bool enabled()
	{
		return qEnvironmentVariable("CS_LIVE_UPDATE_TEST") == QStringLiteral("1");
	}

	// <repo>/.claude/tmp/update-live
	inline QString scratchFolder()
	{
		return QDir::cleanPath(QStringLiteral(CS_FIXTURES_DIR "/../../.claude/tmp/update-live"));
	}

	// Independent of UpdateCheck::fileSha256.
	inline QString sha256Of(const QString& path)
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
			return QString();
		QCryptographicHash hash(QCryptographicHash::Sha256);
		hash.addData(&file);
		return QString::fromLatin1(hash.result().toHex());
	}

	// The real fetcher; after the checksum file came, its hash is replaced by a wrong one (the installer still comes
	// from the network).
	class TamperingFetcher : public UpdateFetcher
	{
	public:
		std::unique_ptr<NetworkUpdateFetcher> inner = std::make_unique<NetworkUpdateFetcher>();

		void fetchJson(const QUrl& url, JsonDone done) override { inner->fetchJson(url, std::move(done)); }
		void download(const QUrl& url, const QString& path, Progress progress, DownloadDone done) override
		{
			if (!path.endsWith(QStringLiteral(".sha256")))
			{
				inner->download(url, path, std::move(progress), std::move(done));
				return;
			}
			inner->download(url, path, std::move(progress), [path, done = std::move(done)](bool ok, const QString& error) {
				if (ok)
				{
					QFile file(path);
					if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
						file.write(QByteArray(64, '0') + "  " + QFileInfo(path).completeBaseName().toUtf8() + "\r\n");
				}
				done(ok, error);
			});
		}
		void cancel() override { inner->cancel(); }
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

	// Runs one check through `checker` and waits for its result.
	inline std::optional<UpdateChecker::Result> checkAndWait(UpdateChecker& checker, qint64& elapsedMs)
	{
		std::optional<UpdateChecker::Result> result;
		QObject context;
		QObject::connect(&checker, &UpdateChecker::checkFinished, &context, [&result](UpdateChecker::Result r) { result = r; });
		QElapsedTimer timer;
		timer.start();
		checker.checkNow(UpdateCheck::defaultRepository());
		UnitTest::Gui::waitFor([&result]() { return result.has_value(); }, kNetworkTimeoutMs);
		elapsedMs = timer.elapsed();
		return result;
	}
}

class TST_updateLive : public UnitTest::Test
{
	TEST_CLASS(TST_updateLive)
public:
	TST_updateLive()
		: Test("TST_updateLive")
	{
		ADD_TEST(TST_updateLive::liveCheck);
		ADD_TEST(TST_updateLive::liveDownload);
		ADD_TEST(TST_updateLive::liveNotice);
	}

private:
	TEST_FUNCTION(liveCheck)
	{
		TEST_START;
		using namespace UpdateLiveTestHelpers;
		if (!enabled())
		{
			TEST_MESSAGE("skipped: set CS_LIVE_UPDATE_TEST=1");
			return;
		}
		UpdateChecker checker;
		checker.setFetcher(std::make_unique<NetworkUpdateFetcher>());
		checker.setPortable(false);
		TEST_MESSAGE("current version " + checker.currentVersion().toStdString());
		TEST_ASSERT(UpdateCheck::isNewer(UpdateRelease{ QStringLiteral("v0.6.99"), kVersion }, checker.currentVersion()));

		qint64 ms = 0;
		const std::optional<UpdateChecker::Result> result = checkAndWait(checker, ms);
		TEST_MESSAGE("check took " + std::to_string(ms) + " ms");
		TEST_ASSERT_M(result.has_value(), "the check finished within the timeout");
		TEST_ASSERT(result && *result == UpdateChecker::Result::Available);
		TEST_ASSERT(checker.lastCheck().isValid());
		TEST_ASSERT(checker.available().has_value());
		if (!checker.available())
			return;
		const UpdateRelease& release = *checker.available();
		TEST_MESSAGE("tag " + release.tag.toStdString() + ", version " + release.version.toStdString() + ", page "
					 + release.htmlUrl.toString().toStdString());
		TEST_COMPARE(release.tag, QStringLiteral("v0.6.99"));
		TEST_COMPARE(release.version, kVersion);
		TEST_ASSERT(!release.prerelease && !release.draft);
		TEST_COMPARE(release.htmlUrl.toString(), QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/tag/v0.6.99"));
		const UpdateRelease::Asset* setup = release.asset(UpdateCheck::setupAssetName(release.version));
		const UpdateRelease::Asset* checksum = release.asset(UpdateCheck::checksumAssetName(kSetupName));
		TEST_ASSERT(setup != nullptr);
		TEST_ASSERT(checksum != nullptr);
		if (setup)
		{
			TEST_MESSAGE("setup asset " + setup->url.toString().toStdString() + " " + std::to_string(setup->size) + " bytes");
			TEST_COMPARE(setup->name, kSetupName);
			TEST_COMPARE(setup->size, kSetupSize);
		}
		if (checksum)
			TEST_MESSAGE("checksum asset " + checksum->url.toString().toStdString() + " " + std::to_string(checksum->size) + " bytes");
	}

	TEST_FUNCTION(liveDownload)
	{
		TEST_START;
		using namespace UpdateLiveTestHelpers;
		if (!enabled())
		{
			TEST_MESSAGE("skipped: set CS_LIVE_UPDATE_TEST=1");
			return;
		}
		const QString folder = QDir(scratchFolder()).filePath(QStringLiteral("download"));
		{
			UpdateChecker checker;
			checker.setFetcher(std::make_unique<NetworkUpdateFetcher>());
			checker.setPortable(false);
			qint64 ms = 0;
			const std::optional<UpdateChecker::Result> result = checkAndWait(checker, ms);
			TEST_ASSERT(result && *result == UpdateChecker::Result::Available);
			if (!checker.available())
				return;

			QString ready;
			QString failed;
			qint64 lastReceived = 0;
			qint64 lastTotal = 0;
			int progressCalls = 0;
			QObject context;
			QObject::connect(&checker, &UpdateChecker::installerReady, &context, [&ready](const QString& path) { ready = path; });
			QObject::connect(&checker, &UpdateChecker::installFailed, &context, [&failed](const QString& message) { failed = message; });
			QObject::connect(&checker, &UpdateChecker::downloadProgress, &context, [&](qint64 received, qint64 total) {
				lastReceived = received;
				lastTotal = total;
				++progressCalls;
			});
			QElapsedTimer timer;
			timer.start();
			TEST_ASSERT(checker.apply(folder) == UpdateChecker::Apply::Download);
			UnitTest::Gui::waitFor([&]() { return !ready.isEmpty() || !failed.isEmpty(); }, kDownloadTimeoutMs);
			TEST_MESSAGE("download took " + std::to_string(timer.elapsed()) + " ms, " + std::to_string(progressCalls)
						 + " progress signals, last " + std::to_string(lastReceived) + "/" + std::to_string(lastTotal));
			TEST_ASSERT_M(failed.isEmpty(), "installFailed: " + failed.toStdString());
			TEST_ASSERT_M(!ready.isEmpty(), "installerReady within the timeout");
			TEST_ASSERT(!checker.isDownloading());
			TEST_COMPARE(QDir::cleanPath(ready), QDir::cleanPath(QDir(folder).filePath(kSetupName)));
			const QFileInfo info(ready);
			const QString hash = sha256Of(ready);
			TEST_MESSAGE("installerReady " + QDir::toNativeSeparators(ready).toStdString() + ", " + std::to_string(info.size())
						 + " bytes, sha256 " + hash.toStdString());
			TEST_COMPARE(info.size(), kSetupSize);
			TEST_COMPARE(hash, kSha256);
			TEST_COMPARE(UpdateCheck::fileSha256(ready).toLower(), kSha256);
			TEST_COMPARE(lastReceived, kSetupSize);
			TEST_ASSERT_M(!QFile::exists(QDir(folder).filePath(kSetupName + QStringLiteral(".sha256"))), "the checksum file is removed");
			QFile::remove(ready);
		}

		// A tampered checksum: the real installer downloads, the check refuses it and deletes both files.
		{
			UpdateChecker checker;
			checker.setFetcher(std::make_unique<TamperingFetcher>());
			checker.setPortable(false);
			qint64 ms = 0;
			const std::optional<UpdateChecker::Result> result = checkAndWait(checker, ms);
			TEST_ASSERT(result && *result == UpdateChecker::Result::Available);
			if (!checker.available())
				return;
			QString ready;
			QString failed;
			QObject context;
			QObject::connect(&checker, &UpdateChecker::installerReady, &context, [&ready](const QString& path) { ready = path; });
			QObject::connect(&checker, &UpdateChecker::installFailed, &context, [&failed](const QString& message) { failed = message; });
			QElapsedTimer timer;
			timer.start();
			TEST_ASSERT(checker.apply(folder) == UpdateChecker::Apply::Download);
			UnitTest::Gui::waitFor([&]() { return !ready.isEmpty() || !failed.isEmpty(); }, kDownloadTimeoutMs);
			TEST_MESSAGE("tampered: " + std::to_string(timer.elapsed()) + " ms, installFailed \"" + failed.toStdString() + "\"");
			TEST_ASSERT_M(ready.isEmpty(), "a tampered checksum never gives installerReady");
			TEST_COMPARE(failed, QStringLiteral("The downloaded installer does not match its checksum. It was deleted."));
			TEST_ASSERT(!QFile::exists(QDir(folder).filePath(kSetupName)));
			TEST_ASSERT(!QFile::exists(QDir(folder).filePath(kSetupName + QStringLiteral(".sha256"))));
		}
		TEST_ASSERT(QDir(scratchFolder()).removeRecursively());
	}

	TEST_FUNCTION(liveNotice)
	{
		TEST_START;
		using namespace UpdateLiveTestHelpers;
		if (!enabled())
		{
			TEST_MESSAGE("skipped: set CS_LIVE_UPDATE_TEST=1");
			return;
		}
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;
		const QString temp = QDir(scratchFolder()).filePath(QStringLiteral("temp"));
		QString downloaded;
		{
			TempRedirect redirect(temp);
			const QString downloadFolder = UpdateNotice::downloadFolder();
			TEST_MESSAGE("download folder " + QDir::toNativeSeparators(downloadFolder).toStdString());
			TEST_ASSERT_M(QDir::cleanPath(downloadFolder).startsWith(QDir::cleanPath(temp), Qt::CaseInsensitive),
						  "the download goes to the scratch folder");

			MainWindow window;
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			UpdateNotice& updates = window.updates();
			TEST_ASSERT(dynamic_cast<NetworkUpdateFetcher*>(updates.checker().fetcher()) != nullptr);	// the real one
			updates.checker().setPortable(false);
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

			QToolButton* notice = window.statusBar()->findChild<QToolButton*>(QStringLiteral("statusBar.update"));
			TEST_ASSERT(notice != nullptr);
			if (!notice)
				return;
			TEST_ASSERT(!notice->isVisible());
			QElapsedTimer timer;
			timer.start();
			updates.checkNow();
			TEST_ASSERT(UnitTest::Gui::waitFor([notice]() { return notice->isVisible(); }, kNetworkTimeoutMs));
			TEST_MESSAGE("notice after " + std::to_string(timer.elapsed()) + " ms: \"" + notice->text().toStdString() + "\"");
			TEST_COMPARE(notice->text(), QStringLiteral("Version 0.6.99 available"));
			TEST_ASSERT(AppSettingsStore::instance().updateLastCheck().isValid());	// saved into the temporary settings

			bool savePrompt = false;
			FileWorkflowTestHelpers::answer("fileWorkflow.savePrompt", QMessageBox::Cancel, savePrompt);
			bool failureBox = false;
			UnitTest::Gui::onNextWindow(QStringLiteral("dialog.updateFailed"), [&failureBox](QWidget* box) {
				failureBox = true;
				UnitTest::Gui::closeWindow(box);
			}, kDownloadTimeoutMs);
			timer.restart();
			TEST_ASSERT(UnitTest::Gui::click(notice));
			TEST_ASSERT(UnitTest::Gui::waitFor([&]() { return launches > 0 || failureBox; }, kDownloadTimeoutMs));
			TEST_MESSAGE("download + verify + launcher after " + std::to_string(timer.elapsed()) + " ms");
			TEST_ASSERT(!savePrompt);	// a clean window asks nothing
			TEST_ASSERT(!failureBox);
			TEST_COMPARE(launches, 1);
			TEST_MESSAGE("launcher program " + program.toStdString() + ", arguments " + arguments.join(' ').toStdString());
			const QString expected = QDir::toNativeSeparators(QDir(downloadFolder).filePath(kSetupName));
			TEST_COMPARE(program, expected);
			TEST_COMPARE(arguments, (QStringList{ QStringLiteral("/SILENT"), QStringLiteral("/CLOSEAPPLICATIONS") }));
			TEST_COMPARE(arguments, UpdateNotice::installerArguments());
			downloaded = QDir::fromNativeSeparators(program);
			TEST_COMPARE(QFileInfo(downloaded).size(), kSetupSize);
			TEST_COMPARE(sha256Of(downloaded), kSha256);
			TEST_ASSERT_M(refuser.closes >= 1, "the window tried to close for the installer");
			TEST_ASSERT(UnitTest::Gui::waitFor([]() { return QApplication::activeModalWidget() == nullptr; }, 5000));
			TEST_ASSERT(UnitTest::Gui::find<QWidget>(QStringLiteral("dialog.updateDownload")) == nullptr
						|| !UnitTest::Gui::find<QWidget>(QStringLiteral("dialog.updateDownload"))->isVisible());
			window.removeEventFilter(&refuser);
			updates.setLauncher({});
		}
		if (!downloaded.isEmpty())
			QFile::remove(downloaded);
		TEST_ASSERT(QDir(scratchFolder()).removeRecursively());
		TEST_ASSERT(!QFileInfo::exists(scratchFolder()));
	}
};

TEST_INSTANTIATE(TST_updateLive);
