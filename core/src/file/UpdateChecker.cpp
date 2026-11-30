// @file UpdateChecker.cpp
// @brief UpdateChecker: the asynchronous check of the latest GitHub release and the verified installer download (T-223).
#include "file/UpdateChecker.h"
#include "file/AppFolders.h"
#include "CircuitSimulator_info.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace CircuitSimulator
{
	namespace
	{
		// One log line; never a dialog (a failed check is silent, T-223).
		void logLine(const QString& text, bool warning)
		{
#if LOGGER_LIBRARY_AVAILABLE == 1
			if (warning)
				Logger::logWarning(text.toStdString());
			else
				Logger::logInfo(text.toStdString());
#else
			CS_UNUSED(text);
			CS_UNUSED(warning);
#endif
		}

		QByteArray readFile(const QString& path)
		{
			QFile file(path);
			return file.open(QIODevice::ReadOnly) ? file.read(64 * 1024) : QByteArray();
		}
	}

	UpdateChecker::UpdateChecker(QObject* parent)
		: QObject(parent)
		, m_currentVersion(QString::fromStdString(LibraryInfo::versionText()))
		, m_repository(UpdateCheck::defaultRepository())
		, m_portable(AppFolders::isPortable())
	{
	}

	UpdateChecker::~UpdateChecker()
	{
		++m_generation;	// a fetcher that still calls back while it goes is ignored
		m_fetcher.reset();
	}

	void UpdateChecker::setFetcher(std::unique_ptr<UpdateFetcher> fetcher)
	{
		++m_generation;
		if (m_fetcher)
			m_fetcher->cancel();
		if (m_downloading)
			removeDownloads();
		m_checking = false;
		m_downloading = false;
		m_fetcher = std::move(fetcher);
	}

	void UpdateChecker::setClock(std::function<QDateTime()> clock)
	{
		m_clock = std::move(clock);
	}

	QDateTime UpdateChecker::now() const
	{
		return m_clock ? m_clock() : QDateTime::currentDateTimeUtc();
	}

	void UpdateChecker::setRepository(const QString& repository)
	{
		const QString normalized = UpdateCheck::normalizeRepository(repository);
		m_repository = normalized.isEmpty() ? UpdateCheck::defaultRepository() : normalized;
	}

	UpdateChecker::Result UpdateChecker::checkIfDue()
	{
		if (!m_enabled)
			return Result::Disabled;
		if (!UpdateCheck::isDue(m_lastCheck, now()))
			return Result::NotDue;
		return startCheck(m_repository);
	}

	UpdateChecker::Result UpdateChecker::checkNow(const QString& repository)
	{
		const QString normalized = UpdateCheck::normalizeRepository(repository);
		return startCheck(normalized.isEmpty() ? m_repository : normalized);
	}

	UpdateChecker::Result UpdateChecker::startCheck(const QString& repository)
	{
		if (m_checking)
			return Result::Busy;
		const QUrl url = UpdateCheck::latestReleaseUrl(repository);
		if (!m_fetcher || !url.isValid())
		{
			logLine(QStringLiteral("Update check: no fetcher or no repository (%1)").arg(repository), true);
			emit checkFinished(Result::Failed);
			return Result::Failed;
		}
		m_checking = true;
		m_lastResult.reset();
		const int generation = m_generation;
		m_fetcher->fetchJson(url, [this, generation, repository](bool ok, const QByteArray& body, const QString& error) {
			finishCheck(generation, ok, body, error, repository);
		});
		const std::optional<Result> result = m_lastResult;	// set when the fetcher answered at once
		m_lastResult.reset();
		return result ? *result : Result::Busy;
	}

	void UpdateChecker::finishCheck(int generation, bool ok, const QByteArray& body, const QString& error, const QString& repository)
	{
		if (generation != m_generation || !m_checking)
			return;
		m_checking = false;
		Result result = Result::Failed;
		if (!ok)
			logLine(QStringLiteral("Update check of %1 failed: %2").arg(repository, error), true);
		else
		{
			m_lastCheck = now();
			emit lastCheckChanged(m_lastCheck);
			std::optional<UpdateRelease> release = UpdateCheck::parseRelease(body);
			if (!release)
				logLine(QStringLiteral("Update check of %1: the answer is no release").arg(repository), true);
			else if (UpdateCheck::isNewer(*release, m_currentVersion))
			{
				if (release->htmlUrl.isEmpty())
					release->htmlUrl = UpdateCheck::releasesPageUrl(repository);
				m_available = release;
				result = Result::Available;
				logLine(QStringLiteral("Update check: version %1 is available (this is %2)").arg(release->version, m_currentVersion), false);
			}
			else
			{
				m_available.reset();
				result = Result::UpToDate;
				logLine(QStringLiteral("Update check: %1 is the latest version (release %2)").arg(m_currentVersion, release->tag), false);
			}
		}
		m_lastResult = result;
		emit checkFinished(result);
		if (result == Result::Available)
			emit updateAvailable(m_available->version);
	}

	UpdateChecker::Apply UpdateChecker::apply(const QString& folder)
	{
		if (!m_available || m_downloading)
			return Apply::Nothing;
		if (m_portable)
		{
			emit openPage(m_available->htmlUrl);
			return Apply::OpenPage;
		}
		const UpdateRelease& release = *m_available;
		const QString setupName = UpdateCheck::setupAssetName(release.version);
		const UpdateRelease::Asset* setup = release.asset(setupName);
		const UpdateRelease::Asset* checksum = release.asset(UpdateCheck::checksumAssetName(setupName));
		if (!m_fetcher || !setup || !checksum)
		{
			const QString message = !setup ? tr("The release %1 has no installer (%2).").arg(release.tag, setupName)
										   : tr("The release %1 has no checksum of its installer (%2), so the installer cannot be verified.")
												 .arg(release.tag, UpdateCheck::checksumAssetName(setupName));
			logLine(QStringLiteral("Update download refused: ") + message, true);
			emit installFailed(message);
			return Apply::Download;
		}
		QDir().mkpath(folder);
		m_setupPath = QDir(folder).filePath(setupName);
		m_checksumPath = QDir(folder).filePath(checksum->name);
		removeDownloads();
		m_downloading = true;
		m_cancelled = false;
		const int generation = m_generation;
		m_fetcher->download(checksum->url, m_checksumPath, UpdateFetcher::Progress(), [this, generation](bool ok, const QString& error) {
			if (generation != m_generation || !m_downloading)
				return;
			if (!ok)
			{
				failDownload(m_cancelled ? QString() : tr("The checksum could not be downloaded: %1").arg(error));
				return;
			}
			downloadInstaller(generation, m_checksumPath);
		});
		return Apply::Download;
	}

	void UpdateChecker::downloadInstaller(int generation, const QString& checksumPath)
	{
		const QString setupName = QFileInfo(m_setupPath).fileName();
		const QString expected = UpdateCheck::parseChecksum(readFile(checksumPath), setupName);
		if (expected.isEmpty())
		{
			failDownload(tr("The checksum file of %1 holds no checksum for it.").arg(setupName));
			return;
		}
		const UpdateRelease::Asset* setup = m_available ? m_available->asset(setupName) : nullptr;
		if (!setup)
		{
			failDownload(tr("The release has no installer (%1).").arg(setupName));
			return;
		}
		m_fetcher->download(
			setup->url, m_setupPath,
			[this, generation](qint64 received, qint64 total) {
				if (generation == m_generation && m_downloading)
					emit downloadProgress(received, total);
			},
			[this, generation, expected](bool ok, const QString& error) {
				if (generation != m_generation || !m_downloading)
					return;
				if (!ok)
				{
					failDownload(m_cancelled ? QString() : tr("The installer could not be downloaded: %1").arg(error));
					return;
				}
				if (!UpdateCheck::verifyFile(m_setupPath, expected))
				{
					failDownload(tr("The downloaded installer does not match its checksum. It was deleted."));
					return;
				}
				m_downloading = false;
				QFile::remove(m_checksumPath);
				logLine(QStringLiteral("Update: installer downloaded and verified: %1").arg(QDir::toNativeSeparators(m_setupPath)), false);
				emit installerReady(m_setupPath);
			});
	}

	void UpdateChecker::cancelDownload()
	{
		if (!m_downloading)
			return;
		m_cancelled = true;
		if (m_fetcher)
			m_fetcher->cancel();
		if (m_downloading)	// the fetcher did not call back: end it here
		{
			++m_generation;
			failDownload(QString());
		}
	}

	void UpdateChecker::failDownload(const QString& message)
	{
		m_downloading = false;
		removeDownloads();
		if (message.isEmpty())
		{
			logLine(QStringLiteral("Update download cancelled"), false);
			emit installCancelled();
			return;
		}
		logLine(QStringLiteral("Update download failed: ") + message, true);
		emit installFailed(message);
	}

	void UpdateChecker::removeDownloads()
	{
		if (!m_setupPath.isEmpty())
			QFile::remove(m_setupPath);
		if (!m_checksumPath.isEmpty())
			QFile::remove(m_checksumPath);
	}
}
