// @file UpdateChangelog.h
// @brief UpdateChangelog (T-239, D-074): the "What's new" data of the update button: the release list of GitHub
// Releases, the versions between the installed and the newest one, and each release's `changelog.json` asset
// (or its release notes when it has none); UpdateChangelogLoader fetches them through an UpdateFetcher.
#pragma once

#include "CircuitSimulator_base.h"
#include "file/UpdateCheck.h"
#include <QDate>
#include <QMap>
#include <QObject>
#include <QString>
#include <QUrl>
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	class UpdateFetcher;

	// One line of a changelog.json.
	struct CIRCUIT_SIMULATOR_API ChangelogEntry
	{
		enum class Kind
		{
			New,		// "new"
			Improved,	// "improved"; also every unknown kind
			Fixed,		// "fixed"
			Changed		// "changed": changed behaviour
		};

		QString topic;	// "features", "ui", "module:<name>", "files", "bugfixes" or any other key
		Kind kind = Kind::Improved;
		QMap<QString, QString> text;		// language ("en", "de", ...) -> text
		QMap<QString, QString> details;		// optional second line, the same way

		// The text in `language`, else in "en", else in the first language there is.
		QString textIn(const QString& language) const { return localized(text, language); }
		QString detailsIn(const QString& language) const { return localized(details, language); }

		static QString localized(const QMap<QString, QString>& texts, const QString& language);
	};

	// The changes of one release, as the dialog shows them.
	struct CIRCUIT_SIMULATOR_API ReleaseChanges
	{
		QString version;	// "0.7.0"
		QDate date;			// changelog.json's date, else the release's publishing day
		QUrl htmlUrl;		// the release page
		bool hasChangelog = false;	// false: the release had no valid changelog.json; `notes` holds its body
		std::vector<ChangelogEntry> entries;
		QString notes;

		// x.y.z with z > 0.
		bool isPatch() const;
	};

	// The rules (no network). Format of changelog.json (tools/release/changelogs/<version>.json, README "Release"):
	//   { "format": 1, "version": "0.7.0", "date": "2026-12-05",
	//     "entries": [ { "topic": "...", "kind": "new|improved|fixed|changed",
	//                    "text": { "en": "...", "de": "..." }, "details": { "en": "...", "de": "..." } } ] }
	// - format must be 1 and entries a non-empty array, else the file is invalid (the release notes are shown instead);
	// - an entry without any text is skipped; "text" may also be a plain string (taken as "en"); "details" is optional;
	// - an empty or missing topic is "other"; an unknown kind is Improved.
	class CIRCUIT_SIMULATOR_API UpdateChangelog
	{
	public:
		UpdateChangelog() = delete;

		static QString assetName() { return QStringLiteral("changelog.json"); }
		static int maxReleases() { return 50; }
		// https://api.github.com/repos/<owner>/<name>/releases?per_page=50; empty for an invalid repository.
		static QUrl releasesUrl(const QString& repository);

		// The releases of a `releases` answer (a JSON array), in its order; empty when it is no list.
		static std::vector<UpdateRelease> parseReleaseList(const QByteArray& json);
		// The final releases (no draft, no pre-release, a version tag) with installed < version <= newest, newest first,
		// each version once.
		static std::vector<UpdateRelease> selectReleases(const std::vector<UpdateRelease>& releases, const QString& installed,
														 const QString& newest);

		static ChangelogEntry::Kind parseKind(const QString& kind);
		// The changelog.json of a release; empty when it is invalid (see above).
		static std::optional<ReleaseChanges> parseChangelog(const QByteArray& json);
		// The section of `release`: the entries of `changelog` (the asset's content; null when there is none or it
		// could not be fetched) when it is valid, else the release's body as notes.
		static ReleaseChanges changesOf(const UpdateRelease& release, const QByteArray* changelog);
	};

	// Fetches the changes between the installed and the newest version: the release list, then the changelog.json of
	// each release in the range, one after the other (a release without the asset, or with a failed or invalid one,
	// gets its body). A failed release list gives Failed (one log line). finished() follows every load; the fetcher
	// may answer at once. The fetcher is not owned; it must outlive the load (UpdateChecker::fetcher()).
	class CIRCUIT_SIMULATOR_API UpdateChangelogLoader : public QObject
	{
		Q_OBJECT
	public:
		enum class State
		{
			Idle,
			Loading,
			Loaded,
			Failed
		};

		explicit UpdateChangelogLoader(QObject* parent = nullptr);
		~UpdateChangelogLoader() override;

		// Starts a load (a running one is forgotten). False when it could not start (no fetcher, invalid repository):
		// the state is Failed then and finished() was emitted.
		bool load(UpdateFetcher* fetcher, const QString& repository, const QString& installed, const QString& newest);
		// True when the last load was for these versions and is running or loaded.
		bool covers(const QString& repository, const QString& installed, const QString& newest) const;

		State state() const { return m_state; }
		// Newest first; set when Loaded.
		const std::vector<ReleaseChanges>& releases() const { return m_releases; }
		QString installed() const { return m_installed; }
		QString newest() const { return m_newest; }

	signals:
		void finished();

	private:
		void listDone(int generation, bool ok, const QByteArray& body, const QString& error);
		void next(int generation);
		void finish(State state);

		UpdateFetcher* m_fetcher = nullptr;
		State m_state = State::Idle;
		int m_generation = 0;
		QString m_repository;
		QString m_installed;
		QString m_newest;
		std::vector<UpdateRelease> m_pending;	// the releases still to fetch, in order
		std::size_t m_index = 0;
		std::vector<ReleaseChanges> m_releases;
	};
}
