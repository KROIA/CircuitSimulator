// @file UpdateChecker.h
// @brief UpdateFetcher (the injectable network access) and UpdateChecker (T-223): the asynchronous update check through
// GitHub Releases and the download of the verified installer.
#pragma once

#include "CircuitSimulator_base.h"
#include "file/UpdateCheck.h"
#include <QDateTime>
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>
#include <memory>
#include <optional>

namespace CircuitSimulator
{
	// The network access of the update check. The app uses NetworkUpdateFetcher (ui/UpdateNotice.h, Qt Network); tests
	// a fake one, so no test opens a connection. A call returns at once or after the request; `done` is called once,
	// also when the request fails or is cancelled (ok false). The fetcher never calls back after it is destroyed.
	class CIRCUIT_SIMULATOR_API UpdateFetcher
	{
	public:
		using JsonDone = std::function<void(bool ok, const QByteArray& body, const QString& error)>;
		using Progress = std::function<void(qint64 received, qint64 total)>;	// total -1 while unknown
		using DownloadDone = std::function<void(bool ok, const QString& error)>;

		virtual ~UpdateFetcher() = default;
		// GET `url` (the GitHub API, JSON). `error` says why it failed, for the log.
		virtual void fetchJson(const QUrl& url, JsonDone done) = 0;
		// GET `url` into the file `path` (replaced). On failure the file may be left partly written.
		virtual void download(const QUrl& url, const QString& path, Progress progress, DownloadDone done) = 0;
		// Stops the running requests; their `done` gets ok false.
		virtual void cancel() = 0;
	};

	// The update check (T-223) and the installer download. Holds the values of the settings (AppSettingsStore, group
	// "updates", and the time of the last check); UpdateNotice keeps them in sync.
	// - checkIfDue(): the daily check at start: only when enabled and due (UpdateCheck::isDue against the clock).
	// - checkNow(): Settings' "Check now": always, whatever the setting and the last check.
	// A check fetches UpdateCheck::latestReleaseUrl(repository) through the fetcher, asynchronously. An answer sets the
	// last check (lastCheckChanged) and gives UpToDate, or Available with available() set and updateAvailable; a failure
	// (no network, HTTP error, no release, an answer that is no release) gives Failed with one log line, nothing else.
	// apply() takes the available update (the notice's click):
	// - portable: emits openPage with the release page and downloads nothing;
	// - installed: downloads the installer's checksum file, then the installer (downloadProgress), into `folder` (made
	//   when missing) and verifies its SHA-256. installerReady(path) when it matches; installFailed(message) and both
	//   files deleted when the release has no installer or checksum asset, a download failed, or the checksum is no
	//   checksum or does not match. cancelDownload() stops it: installCancelled, files deleted.
	class CIRCUIT_SIMULATOR_API UpdateChecker : public QObject
	{
		Q_OBJECT
	public:
		enum class Result
		{
			Disabled,	// checkIfDue: the setting is off
			NotDue,		// checkIfDue: checked less than a day ago
			Busy,		// a check is running already
			UpToDate,
			Available,
			Failed
		};
		Q_ENUM(Result)
		enum class Apply
		{
			Nothing,	// no update available, or a download is running
			OpenPage,	// portable: openPage was emitted
			Download	// installed: the download started, or installFailed came already (no asset)
		};

		explicit UpdateChecker(QObject* parent = nullptr);
		~UpdateChecker() override;

		// Replaces the fetcher (a running request is cancelled first, without its result).
		void setFetcher(std::unique_ptr<UpdateFetcher> fetcher);
		UpdateFetcher* fetcher() const { return m_fetcher.get(); }
		// The clock of the daily limit; default QDateTime::currentDateTimeUtc.
		void setClock(std::function<QDateTime()> clock);
		QDateTime now() const;

		// Default: the app's version (LibraryInfo::versionText).
		void setCurrentVersion(const QString& version) { m_currentVersion = version; }
		QString currentVersion() const { return m_currentVersion; }
		void setEnabled(bool enabled) { m_enabled = enabled; }
		bool isEnabled() const { return m_enabled; }
		// "owner/name"; empty or invalid: the default.
		void setRepository(const QString& repository);
		QString repository() const { return m_repository; }
		void setLastCheck(const QDateTime& when) { m_lastCheck = when; }
		QDateTime lastCheck() const { return m_lastCheck; }
		// Default: AppFolders::isPortable.
		void setPortable(bool portable) { m_portable = portable; }
		bool isPortable() const { return m_portable; }

		// The daily check; returns Disabled, NotDue or Busy when it does not start one, else the result once known
		// (a fetcher may answer at once), else Busy. checkFinished follows every check that ran.
		Result checkIfDue();
		// "Check now": `repository` empty takes repository(). Returns like checkIfDue (never Disabled or NotDue).
		Result checkNow(const QString& repository = QString());
		bool isChecking() const { return m_checking; }
		// The newer release the last check found; empty when none.
		const std::optional<UpdateRelease>& available() const { return m_available; }

		Apply apply(const QString& folder);
		void cancelDownload();
		bool isDownloading() const { return m_downloading; }

	signals:
		void checkFinished(CircuitSimulator::UpdateChecker::Result result);
		void updateAvailable(const QString& version);
		void lastCheckChanged(const QDateTime& when);
		void openPage(const QUrl& url);
		void downloadProgress(qint64 received, qint64 total);
		void installerReady(const QString& path);
		void installFailed(const QString& message);
		void installCancelled();

	private:
		Result startCheck(const QString& repository);
		void finishCheck(int generation, bool ok, const QByteArray& body, const QString& error, const QString& repository);
		void downloadInstaller(int generation, const QString& checksumPath);
		void failDownload(const QString& message);
		void removeDownloads();

		std::unique_ptr<UpdateFetcher> m_fetcher;
		std::function<QDateTime()> m_clock;
		QString m_currentVersion;
		QString m_repository;
		QDateTime m_lastCheck;
		bool m_enabled = true;
		bool m_portable = false;
		bool m_checking = false;
		bool m_downloading = false;
		bool m_cancelled = false;
		int m_generation = 0;	// a request of an older generation (replaced fetcher, cancel) is ignored
		std::optional<Result> m_lastResult;	// the result of the check that finished during startCheck
		std::optional<UpdateRelease> m_available;
		QString m_setupPath;
		QString m_checksumPath;
	};
}
