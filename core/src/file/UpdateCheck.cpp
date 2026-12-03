// @file UpdateCheck.cpp
// @brief UpdateCheck: repository and version parsing, the release JSON, and the checksum file (T-223).
#include "file/UpdateCheck.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace CircuitSimulator
{
	const UpdateRelease::Asset* UpdateRelease::asset(const QString& name) const
	{
		for (const Asset& entry : assets)
			if (entry.name == name)
				return &entry;
		return nullptr;
	}

	QString UpdateCheck::normalizeRepository(const QString& text)
	{
		QString repository = text.trimmed();
		for (const char* prefix : { "https://github.com/", "http://github.com/", "github.com/" })
			if (repository.startsWith(QLatin1String(prefix), Qt::CaseInsensitive))
				repository = repository.mid(int(qstrlen(prefix)));
		while (repository.endsWith(QLatin1Char('/')))
			repository.chop(1);
		if (repository.endsWith(QLatin1String(".git")))
			repository.chop(4);
		static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$"));
		return valid.match(repository).hasMatch() ? repository : QString();
	}

	QUrl UpdateCheck::latestReleaseUrl(const QString& repository)
	{
		const QString normalized = normalizeRepository(repository);
		if (normalized.isEmpty())
			return QUrl();
		return QUrl(QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(normalized));
	}

	QUrl UpdateCheck::releasesPageUrl(const QString& repository)
	{
		const QString normalized = normalizeRepository(repository);
		if (normalized.isEmpty())
			return QUrl();
		return QUrl(QStringLiteral("https://github.com/%1/releases/latest").arg(normalized));
	}

	std::optional<QVersionNumber> UpdateCheck::parseVersion(const QString& text)
	{
		static const QRegularExpression pattern(QStringLiteral("^[vV]?(\\d+)(?:\\.(\\d+))?(?:\\.(\\d+))?$"));
		const QRegularExpressionMatch match = pattern.match(text.trimmed());
		if (!match.hasMatch())
			return std::nullopt;
		QList<int> segments;
		for (int part = 1; part <= 3; ++part)
			segments.append(match.captured(part).isEmpty() ? 0 : match.captured(part).toInt());
		return QVersionNumber(segments);
	}

	int UpdateCheck::compareVersions(const QString& a, const QString& b)
	{
		const std::optional<QVersionNumber> first = parseVersion(a);
		const std::optional<QVersionNumber> second = parseVersion(b);
		if (!first || !second)
			return first ? 1 : (second ? -1 : 0);
		return QVersionNumber::compare(*first, *second);
	}

	bool UpdateCheck::isNewer(const UpdateRelease& release, const QString& current)
	{
		if (release.prerelease || release.draft || !parseVersion(release.tag))
			return false;
		return compareVersions(release.tag, current) > 0;
	}

	std::optional<UpdateRelease> UpdateCheck::parseRelease(const QByteArray& json)
	{
		return releaseFromJson(QJsonDocument::fromJson(json).object());
	}

	std::optional<UpdateRelease> UpdateCheck::releaseFromJson(const QJsonObject& root)
	{
		const QString tag = root.value(QStringLiteral("tag_name")).toString().trimmed();
		if (tag.isEmpty())
			return std::nullopt;
		UpdateRelease release;
		release.tag = tag;
		release.version = (tag.startsWith(QLatin1Char('v')) || tag.startsWith(QLatin1Char('V'))) ? tag.mid(1) : tag;
		release.htmlUrl = QUrl(root.value(QStringLiteral("html_url")).toString());
		release.prerelease = root.value(QStringLiteral("prerelease")).toBool();
		release.draft = root.value(QStringLiteral("draft")).toBool();
		release.body = root.value(QStringLiteral("body")).toString();
		release.publishedAt = QDateTime::fromString(root.value(QStringLiteral("published_at")).toString(), Qt::ISODate);
		for (const QJsonValue& value : root.value(QStringLiteral("assets")).toArray())
		{
			const QJsonObject fields = value.toObject();
			UpdateRelease::Asset asset;
			asset.name = fields.value(QStringLiteral("name")).toString();
			asset.url = QUrl(fields.value(QStringLiteral("browser_download_url")).toString());
			asset.size = qint64(fields.value(QStringLiteral("size")).toDouble());
			if (!asset.name.isEmpty() && asset.url.isValid())
				release.assets.push_back(asset);
		}
		return release;
	}

	QString UpdateCheck::parseChecksum(const QByteArray& content, const QString& asset)
	{
		static const QRegularExpression hex(QStringLiteral("^[0-9A-Fa-f]{64}$"));
		QString text = QString::fromUtf8(content);
		if (text.startsWith(QChar(0xFEFF)))	// a byte order mark (PowerShell's Out-File)
			text.remove(0, 1);
		for (const QString& line : text.split(QRegularExpression(QStringLiteral("[\r\n]+")), Qt::SkipEmptyParts))
		{
			const QStringList fields = line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
			if (fields.isEmpty() || !hex.match(fields.front()).hasMatch())
				continue;
			QString name = fields.size() > 1 ? fields.mid(1).join(QLatin1Char(' ')) : QString();
			if (name.startsWith(QLatin1Char('*')))	// sha256sum's binary mode
				name.remove(0, 1);
			if (name.isEmpty() || name == asset)
				return fields.front().toLower();
		}
		return QString();
	}

	QString UpdateCheck::fileSha256(const QString& path)
	{
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly))
			return QString();
		QCryptographicHash hash(QCryptographicHash::Sha256);
		if (!hash.addData(&file))
			return QString();
		return QString::fromLatin1(hash.result().toHex());
	}

	bool UpdateCheck::verifyFile(const QString& path, const QString& expected)
	{
		static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
		const QString wanted = expected.trimmed().toLower();
		if (!hex.match(wanted).hasMatch())
			return false;
		return fileSha256(path) == wanted;
	}
}
