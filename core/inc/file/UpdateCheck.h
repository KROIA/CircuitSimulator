// @file UpdateCheck.h
// @brief UpdateCheck (T-223): the pure parts of the update check through GitHub Releases: the API address, the version
// compare, the release and its assets and the sha256 checksum of the installer.
#pragma once

#include "CircuitSimulator_base.h"
#include <QDateTime>
#include <QString>
#include <QUrl>
#include <QVersionNumber>
#include <optional>
#include <vector>

class QJsonObject;

namespace CircuitSimulator
{
	// A release as GitHub's `releases/latest` answers it (only the fields the update check reads).
	struct CIRCUIT_SIMULATOR_API UpdateRelease
	{
		struct Asset
		{
			QString name;
			QUrl url;			// browser_download_url
			qint64 size = 0;
		};

		QString tag;			// tag_name, e.g. "v0.6.0"
		QString version;		// the tag without its leading "v": "0.6.0"
		QUrl htmlUrl;			// html_url: the release page
		bool prerelease = false;
		bool draft = false;
		QString body;			// the release notes (Markdown as written on GitHub); T-239 shows them as plain text
		QDateTime publishedAt;	// published_at (UTC); invalid for a draft
		std::vector<Asset> assets;

		// The asset named `name`; null when the release has none.
		const Asset* asset(const QString& name) const;
	};

	// The rules of the update check. Nothing here touches the network or the settings.
	// - Repository: "owner/name" of github.com; the default is KROIA/CircuitSimulator. A pasted
	//   "https://github.com/owner/name(.git)" is taken too.
	// - Version: "major[.minor[.patch]]" with an optional leading "v"; missing parts are 0, so "v0.6" == "0.6.0".
	//   Anything after the numbers ("0.6.0-rc1", "0.6.0beta") makes it a pre-release, which the check ignores, as it
	//   ignores a release marked prerelease or draft.
	// - Assets (the release process, README "Building the installer / releasing"): the installer
	//   `CircuitSim-Setup-<version>.exe` and its checksum `CircuitSim-Setup-<version>.exe.sha256`. The checksum file
	//   holds the lowercase or uppercase hex SHA-256, optionally followed by the file name ("<hex>  <name>", the
	//   sha256sum format; "*<name>" too); with a name, it must be the installer's.
	// There is no daily limit any more (T-237): the app checks at every start (UpdateChecker::checkAtStart).
	class CIRCUIT_SIMULATOR_API UpdateCheck
	{
	public:
		UpdateCheck() = delete;

		static QString defaultRepository() { return QStringLiteral("KROIA/CircuitSimulator"); }
		// "owner/name", or empty when `text` is no repository.
		static QString normalizeRepository(const QString& text);
		// https://api.github.com/repos/<owner>/<name>/releases/latest; empty for an invalid repository.
		static QUrl latestReleaseUrl(const QString& repository);
		// https://github.com/<owner>/<name>/releases/latest: the page when a release has no html_url.
		static QUrl releasesPageUrl(const QString& repository);

		// The version of `text` with three segments; empty for a pre-release or no version.
		static std::optional<QVersionNumber> parseVersion(const QString& text);
		// < 0, 0, > 0 as `a` is older, the same, newer than `b`; a text that is no version is older than every version.
		static int compareVersions(const QString& a, const QString& b);
		// True when `release` is a final release (no pre-release, no draft) newer than `current`.
		static bool isNewer(const UpdateRelease& release, const QString& current);

		// The release of a `releases/latest` answer; empty when the JSON is no release (no tag_name).
		static std::optional<UpdateRelease> parseRelease(const QByteArray& json);
		// The release of one object of a release (or release list) answer; empty without tag_name.
		static std::optional<UpdateRelease> releaseFromJson(const QJsonObject& object);

		static QString setupAssetName(const QString& version) { return QStringLiteral("CircuitSim-Setup-%1.exe").arg(version); }
		static QString checksumAssetName(const QString& asset) { return asset + QStringLiteral(".sha256"); }
		// The lowercase hex SHA-256 the checksum file gives for `asset`; empty when it gives none.
		static QString parseChecksum(const QByteArray& content, const QString& asset);
		// The lowercase hex SHA-256 of the file; empty when it cannot be read.
		static QString fileSha256(const QString& path);
		// True when `expected` is a checksum and the file has it.
		static bool verifyFile(const QString& path, const QString& expected);
	};
}
