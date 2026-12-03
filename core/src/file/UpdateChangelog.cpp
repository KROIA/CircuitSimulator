// @file UpdateChangelog.cpp
// @brief UpdateChangelog: the release list, the version range and changelog.json (T-239, D-074); UpdateChangelogLoader.
#include "file/UpdateChangelog.h"
#include "file/UpdateChecker.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QVersionNumber>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		// One log line; never a dialog (the dialog shows a quiet line instead).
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

		// {"en": "...", "de": "..."} or a plain string ("en"); empty texts are left out.
		QMap<QString, QString> textsOf(const QJsonValue& value)
		{
			QMap<QString, QString> texts;
			if (value.isString())
			{
				const QString text = value.toString().trimmed();
				if (!text.isEmpty())
					texts.insert(QStringLiteral("en"), text);
				return texts;
			}
			const QJsonObject object = value.toObject();
			for (auto it = object.begin(); it != object.end(); ++it)
			{
				const QString text = it.value().toString().trimmed();
				if (!text.isEmpty())
					texts.insert(it.key().trimmed().toLower(), text);
			}
			return texts;
		}
	}

	QString ChangelogEntry::localized(const QMap<QString, QString>& texts, const QString& language)
	{
		const auto found = texts.find(language);
		if (found != texts.end())
			return found.value();
		const auto english = texts.find(QStringLiteral("en"));
		if (english != texts.end())
			return english.value();
		return texts.isEmpty() ? QString() : texts.first();
	}

	bool ReleaseChanges::isPatch() const
	{
		const std::optional<QVersionNumber> number = UpdateCheck::parseVersion(version);
		return number && number->microVersion() > 0;
	}

	QUrl UpdateChangelog::releasesUrl(const QString& repository)
	{
		const QString normalized = UpdateCheck::normalizeRepository(repository);
		if (normalized.isEmpty())
			return QUrl();
		return QUrl(QStringLiteral("https://api.github.com/repos/%1/releases?per_page=%2").arg(normalized).arg(maxReleases()));
	}

	std::vector<UpdateRelease> UpdateChangelog::parseReleaseList(const QByteArray& json)
	{
		std::vector<UpdateRelease> releases;
		const QJsonDocument document = QJsonDocument::fromJson(json);
		if (!document.isArray())
			return releases;
		for (const QJsonValue& value : document.array())
			if (std::optional<UpdateRelease> release = UpdateCheck::releaseFromJson(value.toObject()))
				releases.push_back(std::move(*release));
		return releases;
	}

	std::vector<UpdateRelease> UpdateChangelog::selectReleases(const std::vector<UpdateRelease>& releases, const QString& installed,
															   const QString& newest)
	{
		std::vector<UpdateRelease> selected;
		for (const UpdateRelease& release : releases)
		{
			if (release.draft || release.prerelease || !UpdateCheck::parseVersion(release.tag))
				continue;
			if (UpdateCheck::compareVersions(release.tag, installed) <= 0 || UpdateCheck::compareVersions(release.tag, newest) > 0)
				continue;
			const bool known = std::any_of(selected.begin(), selected.end(), [&release](const UpdateRelease& other) {
				return UpdateCheck::compareVersions(other.tag, release.tag) == 0;
			});
			if (!known)
				selected.push_back(release);
		}
		std::stable_sort(selected.begin(), selected.end(), [](const UpdateRelease& a, const UpdateRelease& b) {
			return UpdateCheck::compareVersions(a.tag, b.tag) > 0;
		});
		return selected;
	}

	ChangelogEntry::Kind UpdateChangelog::parseKind(const QString& kind)
	{
		const QString key = kind.trimmed().toLower();
		if (key == QLatin1String("new"))
			return ChangelogEntry::Kind::New;
		if (key == QLatin1String("fixed"))
			return ChangelogEntry::Kind::Fixed;
		if (key == QLatin1String("changed"))
			return ChangelogEntry::Kind::Changed;
		return ChangelogEntry::Kind::Improved;
	}

	std::optional<ReleaseChanges> UpdateChangelog::parseChangelog(const QByteArray& json)
	{
		QString text = QString::fromUtf8(json);
		if (text.startsWith(QChar(0xFEFF)))	// a byte order mark
			text.remove(0, 1);
		const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8());
		if (!document.isObject())
			return std::nullopt;
		const QJsonObject root = document.object();
		if (root.value(QStringLiteral("format")).toInt() != 1 || !root.value(QStringLiteral("entries")).isArray())
			return std::nullopt;
		ReleaseChanges changes;
		changes.hasChangelog = true;
		changes.version = root.value(QStringLiteral("version")).toString().trimmed();
		changes.date = QDate::fromString(root.value(QStringLiteral("date")).toString().trimmed(), Qt::ISODate);
		for (const QJsonValue& value : root.value(QStringLiteral("entries")).toArray())
		{
			const QJsonObject fields = value.toObject();
			ChangelogEntry entry;
			entry.text = textsOf(fields.value(QStringLiteral("text")));
			if (entry.text.isEmpty())
				continue;
			entry.details = textsOf(fields.value(QStringLiteral("details")));
			entry.topic = fields.value(QStringLiteral("topic")).toString().trimmed().toLower();
			if (entry.topic.isEmpty())
				entry.topic = QStringLiteral("other");
			entry.kind = parseKind(fields.value(QStringLiteral("kind")).toString());
			changes.entries.push_back(std::move(entry));
		}
		if (changes.entries.empty())
			return std::nullopt;
		return changes;
	}

	ReleaseChanges UpdateChangelog::changesOf(const UpdateRelease& release, const QByteArray* changelog)
	{
		std::optional<ReleaseChanges> parsed = changelog ? parseChangelog(*changelog) : std::nullopt;
		ReleaseChanges changes = parsed ? std::move(*parsed) : ReleaseChanges();
		changes.version = release.version;	// the release's tag decides, whatever the file says
		if (!changes.date.isValid())
			changes.date = release.publishedAt.toUTC().date();
		changes.htmlUrl = release.htmlUrl;
		if (!changes.hasChangelog)
			changes.notes = release.body.trimmed();
		return changes;
	}

	UpdateChangelogLoader::UpdateChangelogLoader(QObject* parent)
		: QObject(parent)
	{
	}

	UpdateChangelogLoader::~UpdateChangelogLoader()
	{
		++m_generation;
	}

	bool UpdateChangelogLoader::covers(const QString& repository, const QString& installed, const QString& newest) const
	{
		return (m_state == State::Loading || m_state == State::Loaded) && m_repository == repository && m_installed == installed
			&& m_newest == newest;
	}

	bool UpdateChangelogLoader::load(UpdateFetcher* fetcher, const QString& repository, const QString& installed, const QString& newest)
	{
		const int generation = ++m_generation;
		m_fetcher = fetcher;
		m_repository = repository;
		m_installed = installed;
		m_newest = newest;
		m_pending.clear();
		m_index = 0;
		m_releases.clear();
		const QUrl url = UpdateChangelog::releasesUrl(repository);
		if (!fetcher || !url.isValid())
		{
			logLine(QStringLiteral("What's new: no fetcher or no repository (%1)").arg(repository), true);
			finish(State::Failed);
			return false;
		}
		m_state = State::Loading;
		QPointer<UpdateChangelogLoader> self(this);
		fetcher->fetchJson(url, [self, generation](bool ok, const QByteArray& body, const QString& error) {
			if (self)
				self->listDone(generation, ok, body, error);
		});
		return true;
	}

	void UpdateChangelogLoader::listDone(int generation, bool ok, const QByteArray& body, const QString& error)
	{
		if (generation != m_generation || m_state != State::Loading)
			return;
		if (!ok)
		{
			logLine(QStringLiteral("What's new: the release list of %1 could not be fetched: %2").arg(m_repository, error), true);
			finish(State::Failed);
			return;
		}
		const QJsonDocument document = QJsonDocument::fromJson(body);
		if (!document.isArray())
		{
			logLine(QStringLiteral("What's new: the answer of %1 is no release list").arg(m_repository), true);
			finish(State::Failed);
			return;
		}
		m_pending = UpdateChangelog::selectReleases(UpdateChangelog::parseReleaseList(body), m_installed, m_newest);
		m_index = 0;
		next(generation);
	}

	void UpdateChangelogLoader::next(int generation)
	{
		// A loop for the releases without the asset; a fetch continues it from its callback.
		while (generation == m_generation && m_state == State::Loading)
		{
			if (m_index >= m_pending.size())
			{
				finish(State::Loaded);
				return;
			}
			const UpdateRelease& release = m_pending[m_index];
			const UpdateRelease::Asset* asset = release.asset(UpdateChangelog::assetName());
			if (!asset || !m_fetcher)
			{
				m_releases.push_back(UpdateChangelog::changesOf(release, nullptr));
				++m_index;
				continue;
			}
			const QUrl url = asset->url;	// the callback may clear m_pending
			QPointer<UpdateChangelogLoader> self(this);
			m_fetcher->fetchJson(url, [self, generation](bool ok, const QByteArray& body, const QString& error) {
				if (!self || generation != self->m_generation || self->m_state != State::Loading || self->m_index >= self->m_pending.size())
					return;
				const UpdateRelease& current = self->m_pending[self->m_index];
				if (!ok)
					logLine(QStringLiteral("What's new: changelog.json of %1 could not be fetched: %2").arg(current.tag, error), true);
				ReleaseChanges changes = UpdateChangelog::changesOf(current, ok ? &body : nullptr);
				if (ok && !changes.hasChangelog)
					logLine(QStringLiteral("What's new: changelog.json of %1 is invalid; the release notes are shown").arg(current.tag), true);
				self->m_releases.push_back(std::move(changes));
				++self->m_index;
				self->next(generation);
			});
			return;
		}
	}

	void UpdateChangelogLoader::finish(State state)
	{
		m_state = state;
		m_pending.clear();
		m_index = 0;
		emit finished();
	}
}
