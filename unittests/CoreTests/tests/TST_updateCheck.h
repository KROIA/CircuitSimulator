// @file TST_updateCheck.h
// @brief The update check (T-223): version compare, the release JSON and its assets (fixture update/release-latest.json,
// a trimmed `releases/latest` answer of GitHub), the check at every start (T-237: no daily limit; the last check's time
// from an injected clock is kept as information), the switched-off check,
// newer / same / older / pre-release releases, the checksum file, the verified download (ok, mismatch, missing), the
// portable build (release page, no download) and no network (one failed result, nothing else). All through a fake
// fetcher: no test opens a network connection.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimeZone>
#include <map>
#include <memory>

namespace UpdateCheckTestHelpers
{
	using namespace CircuitSimulator;

	// Answers from a table, at once: url -> body; an url not in the table fails (as does everything while offline).
	class FakeFetcher : public UpdateFetcher
	{
	public:
		std::map<QString, QByteArray> answers;
		bool offline = false;
		QStringList jsonRequests;
		QStringList downloads;

		void fetchJson(const QUrl& url, JsonDone done) override
		{
			jsonRequests << url.toString();
			const auto found = answers.find(url.toString());
			if (offline || found == answers.end())
				done(false, QByteArray(), QStringLiteral("Host not found"));
			else
				done(true, found->second, QString());
		}
		void download(const QUrl& url, const QString& path, Progress progress, DownloadDone done) override
		{
			downloads << url.toString();
			const auto found = answers.find(url.toString());
			if (offline || found == answers.end())
			{
				done(false, QStringLiteral("Host not found"));
				return;
			}
			QFile file(path);
			if (!file.open(QIODevice::WriteOnly) || file.write(found->second) != found->second.size())
			{
				done(false, QStringLiteral("cannot write"));
				return;
			}
			file.close();
			if (progress)
				progress(found->second.size(), found->second.size());
			done(true, QString());
		}
		void cancel() override {}
	};

	inline QString apiUrl() { return QStringLiteral("https://api.github.com/repos/KROIA/CircuitSimulator/releases/latest"); }
	inline QString setupUrl() { return QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/download/v0.6.0/CircuitSim-Setup-0.6.0.exe"); }
	inline QString checksumUrl() { return setupUrl() + QStringLiteral(".sha256"); }

	inline QByteArray fixture()
	{
		QFile file(QStringLiteral(CS_FIXTURES_DIR "/update/release-latest.json"));
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	// The fixture with other values: tag (and the asset names that follow it), prerelease, without the checksum asset.
	inline QByteArray release(const QString& tag, bool prerelease = false, bool withChecksum = true)
	{
		QJsonObject root = QJsonDocument::fromJson(fixture()).object();
		const QString version = tag.mid(1);
		root.insert(QStringLiteral("tag_name"), tag);
		root.insert(QStringLiteral("prerelease"), prerelease);
		QJsonArray assets;
		for (const QJsonValue& value : root.value(QStringLiteral("assets")).toArray())
		{
			QJsonObject asset = value.toObject();
			const QString name = asset.value(QStringLiteral("name")).toString().replace(QStringLiteral("0.6.0"), version);
			if (!withChecksum && name.endsWith(QStringLiteral(".sha256")))
				continue;
			asset.insert(QStringLiteral("name"), name);
			asset.insert(QStringLiteral("browser_download_url"),
						 asset.value(QStringLiteral("browser_download_url")).toString().replace(QStringLiteral("0.6.0"), version));
			assets.append(asset);
		}
		root.insert(QStringLiteral("assets"), assets);
		return QJsonDocument(root).toJson();
	}

	inline QString sha256(const QByteArray& content)
	{
		return QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
	}

	// A checker on a fake fetcher (kept in `fake`), version 0.5.1, installed, clock fixed at `now`.
	struct Setup
	{
		UpdateChecker checker;
		FakeFetcher* fake = nullptr;
		QDateTime now = QDateTime(QDate(2026, 12, 6), QTime(9, 0), QTimeZone::UTC);
		std::vector<UpdateChecker::Result> results;
		QStringList available;
		QStringList opened;
		QStringList ready;
		QStringList failed;
		int lastCheckChanges = 0;

		Setup()
		{
			auto fetcher = std::make_unique<FakeFetcher>();
			fake = fetcher.get();
			fake->answers[apiUrl()] = fixture();
			checker.setFetcher(std::move(fetcher));
			checker.setClock([this]() { return now; });
			checker.setCurrentVersion(QStringLiteral("0.5.1"));
			checker.setPortable(false);
			QObject::connect(&checker, &UpdateChecker::checkFinished, [this](UpdateChecker::Result result) { results.push_back(result); });
			QObject::connect(&checker, &UpdateChecker::updateAvailable, [this](const QString& version) { available << version; });
			QObject::connect(&checker, &UpdateChecker::openPage, [this](const QUrl& url) { opened << url.toString(); });
			QObject::connect(&checker, &UpdateChecker::installerReady, [this](const QString& path) { ready << path; });
			QObject::connect(&checker, &UpdateChecker::installFailed, [this](const QString& message) { failed << message; });
			QObject::connect(&checker, &UpdateChecker::lastCheckChanged, [this](const QDateTime&) { ++lastCheckChanges; });
		}
	};
}

class TST_updateCheck : public UnitTest::Test
{
	TEST_CLASS(TST_updateCheck)
public:
	TST_updateCheck()
		: Test("TST_updateCheck")
	{
		ADD_TEST(TST_updateCheck::versionCompare);
		ADD_TEST(TST_updateCheck::repositoryAndUrls);
		ADD_TEST(TST_updateCheck::parsesReleaseAndAssets);
		ADD_TEST(TST_updateCheck::everyStartChecks);
		ADD_TEST(TST_updateCheck::switchedOffDoesNotFetch);
		ADD_TEST(TST_updateCheck::newerReportedSameOrOlderNot);
		ADD_TEST(TST_updateCheck::prereleaseIgnored);
		ADD_TEST(TST_updateCheck::checksumFile);
		ADD_TEST(TST_updateCheck::downloadVerified);
		ADD_TEST(TST_updateCheck::downloadMismatchDeleted);
		ADD_TEST(TST_updateCheck::checksumMissingRefused);
		ADD_TEST(TST_updateCheck::portableOpensPage);
		ADD_TEST(TST_updateCheck::noNetworkIsSilent);
	}

private:
	TEST_FUNCTION(versionCompare)
	{
		TEST_START;
		using CircuitSimulator::UpdateCheck;
		TEST_ASSERT(UpdateCheck::compareVersions(QStringLiteral("v0.6.0"), QStringLiteral("0.5.1")) > 0);
		TEST_ASSERT(UpdateCheck::compareVersions(QStringLiteral("0.5.1"), QStringLiteral("v0.6.0")) < 0);
		TEST_ASSERT(UpdateCheck::compareVersions(QStringLiteral("v0.6"), QStringLiteral("0.6.0")) == 0);
		TEST_ASSERT(UpdateCheck::compareVersions(QStringLiteral("0.10.0"), QStringLiteral("0.9.9")) > 0);	// numeric, not text
		TEST_ASSERT(UpdateCheck::compareVersions(QStringLiteral("1.0.0"), QStringLiteral("0.99.99")) > 0);
		TEST_ASSERT(UpdateCheck::compareVersions(QStringLiteral("V2"), QStringLiteral("1.9.9")) > 0);
		TEST_ASSERT(UpdateCheck::parseVersion(QStringLiteral("v0.6.0")) == QVersionNumber(0, 6, 0));
		// Pre-releases and junk are no version.
		TEST_ASSERT(!UpdateCheck::parseVersion(QStringLiteral("v0.6.0-rc1")));
		TEST_ASSERT(!UpdateCheck::parseVersion(QStringLiteral("0.6.0beta")));
		TEST_ASSERT(!UpdateCheck::parseVersion(QStringLiteral("latest")));
		TEST_ASSERT(!UpdateCheck::parseVersion(QString()));
		TEST_ASSERT(UpdateCheck::compareVersions(QStringLiteral("junk"), QStringLiteral("0.0.1")) < 0);
	}

	TEST_FUNCTION(repositoryAndUrls)
	{
		TEST_START;
		using CircuitSimulator::UpdateCheck;
		TEST_COMPARE(UpdateCheck::normalizeRepository(QStringLiteral(" KROIA/CircuitSimulator ")), QStringLiteral("KROIA/CircuitSimulator"));
		TEST_COMPARE(UpdateCheck::normalizeRepository(QStringLiteral("https://github.com/KROIA/CircuitSimulator.git")), QStringLiteral("KROIA/CircuitSimulator"));
		TEST_ASSERT(UpdateCheck::normalizeRepository(QStringLiteral("KROIA")).isEmpty());
		TEST_ASSERT(UpdateCheck::normalizeRepository(QStringLiteral("a/b/c")).isEmpty());
		TEST_ASSERT(UpdateCheck::normalizeRepository(QStringLiteral("a b/c")).isEmpty());
		TEST_COMPARE(UpdateCheck::latestReleaseUrl(UpdateCheck::defaultRepository()).toString(), UpdateCheckTestHelpers::apiUrl());
		TEST_ASSERT(!UpdateCheck::latestReleaseUrl(QStringLiteral("nothing")).isValid());
	}

	TEST_FUNCTION(parsesReleaseAndAssets)
	{
		TEST_START;
		using namespace CircuitSimulator;
		const std::optional<UpdateRelease> release = UpdateCheck::parseRelease(UpdateCheckTestHelpers::fixture());
		TEST_ASSERT(release.has_value());
		if (!release)
			return;
		TEST_COMPARE(release->tag, QStringLiteral("v0.6.0"));
		TEST_COMPARE(release->version, QStringLiteral("0.6.0"));
		TEST_COMPARE(release->htmlUrl.toString(), QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/tag/v0.6.0"));
		TEST_ASSERT(!release->prerelease && !release->draft);
		TEST_COMPARE(int(release->assets.size()), 3);
		const UpdateRelease::Asset* setup = release->asset(UpdateCheck::setupAssetName(release->version));
		TEST_ASSERT(setup != nullptr);
		if (setup)
		{
			TEST_COMPARE(setup->name, QStringLiteral("CircuitSim-Setup-0.6.0.exe"));
			TEST_COMPARE(setup->url.toString(), UpdateCheckTestHelpers::setupUrl());
			TEST_ASSERT(setup->size == 31457280);
		}
		TEST_ASSERT(release->asset(QStringLiteral("CircuitSim-Setup-0.6.0.exe.sha256")) != nullptr);
		TEST_ASSERT(release->asset(QStringLiteral("missing.exe")) == nullptr);
		// No release: not JSON, an error object, a list.
		TEST_ASSERT(!UpdateCheck::parseRelease("not json"));
		TEST_ASSERT(!UpdateCheck::parseRelease(R"({"message":"Not Found"})"));
		TEST_ASSERT(!UpdateCheck::parseRelease("[]"));
	}

	// T-237: no daily limit any more; every start checks, also right after the last check. The time of the last
	// answered check is still recorded (information only).
	TEST_FUNCTION(everyStartChecks)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateCheckTestHelpers;
		Setup setup;
		TEST_ASSERT(setup.checker.checkAtStart() == UpdateChecker::Result::Available);
		TEST_COMPARE(setup.fake->jsonRequests.size(), qsizetype(1));
		TEST_ASSERT(setup.checker.lastCheck() == setup.now);
		TEST_COMPARE(setup.lastCheckChanges, 1);

		// A minute later (formerly "not due" for a day): checks again.
		setup.now = setup.now.addSecs(60);
		TEST_ASSERT(setup.checker.checkAtStart() == UpdateChecker::Result::Available);
		TEST_COMPARE(setup.fake->jsonRequests.size(), qsizetype(2));
		TEST_ASSERT(setup.checker.lastCheck() == setup.now);
		TEST_COMPARE(setup.lastCheckChanges, 2);

		// A last check in the future (the clock was set back) blocks nothing either.
		setup.checker.setLastCheck(setup.now.addDays(30));
		TEST_ASSERT(setup.checker.checkAtStart() == UpdateChecker::Result::Available);
		TEST_COMPARE(setup.fake->jsonRequests.size(), qsizetype(3));
		// Check now as before.
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::Available);
		TEST_COMPARE(setup.fake->jsonRequests.size(), qsizetype(4));
		TEST_ASSERT(setup.results.size() == 4);
	}

	TEST_FUNCTION(switchedOffDoesNotFetch)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateCheckTestHelpers;
		Setup setup;
		setup.checker.setEnabled(false);
		TEST_ASSERT(setup.checker.checkAtStart() == UpdateChecker::Result::Disabled);
		TEST_ASSERT(setup.fake->jsonRequests.isEmpty());
		TEST_ASSERT(setup.results.empty());
		TEST_ASSERT(!setup.checker.lastCheck().isValid());
		// Check now still works.
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::Available);
		TEST_COMPARE(setup.fake->jsonRequests.size(), qsizetype(1));
	}

	TEST_FUNCTION(newerReportedSameOrOlderNot)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateCheckTestHelpers;
		Setup setup;
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::Available);
		TEST_COMPARE(setup.available, QStringList{ QStringLiteral("0.6.0") });
		TEST_ASSERT(setup.checker.available().has_value());

		for (const QString& tag : { QStringLiteral("v0.5.1"), QStringLiteral("v0.5.0"), QStringLiteral("v0.4.0") })
		{
			setup.fake->answers[apiUrl()] = release(tag);
			TEST_ASSERT_M(setup.checker.checkNow() == UpdateChecker::Result::UpToDate, tag.toStdString());
			TEST_ASSERT(!setup.checker.available().has_value());
		}
		TEST_COMPARE(setup.available.size(), qsizetype(1));
		// Another repository: its own address.
		setup.fake->answers[QStringLiteral("https://api.github.com/repos/someone/fork/releases/latest")] = release(QStringLiteral("v1.0.0"));
		TEST_ASSERT(setup.checker.checkNow(QStringLiteral("someone/fork")) == UpdateChecker::Result::Available);
		TEST_COMPARE(setup.available.last(), QStringLiteral("1.0.0"));
	}

	TEST_FUNCTION(prereleaseIgnored)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateCheckTestHelpers;
		Setup setup;
		setup.fake->answers[apiUrl()] = release(QStringLiteral("v0.7.0"), true);
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::UpToDate);
		setup.fake->answers[apiUrl()] = release(QStringLiteral("v0.7.0-rc1"));
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::UpToDate);
		TEST_ASSERT(setup.available.isEmpty());
		TEST_ASSERT(!setup.checker.available().has_value());
	}

	TEST_FUNCTION(checksumFile)
	{
		TEST_START;
		using CircuitSimulator::UpdateCheck;
		const QString hex = UpdateCheckTestHelpers::sha256("x");
		const QString name = QStringLiteral("CircuitSim-Setup-0.6.0.exe");
		TEST_COMPARE(UpdateCheck::parseChecksum(hex.toUpper().toLatin1() + "\r\n", name), hex);
		TEST_COMPARE(UpdateCheck::parseChecksum((hex + "  " + name + "\n").toUtf8(), name), hex);
		TEST_COMPARE(UpdateCheck::parseChecksum((hex + " *" + name).toUtf8(), name), hex);
		TEST_COMPARE(UpdateCheck::parseChecksum("\xEF\xBB\xBF" + (hex + "  " + name).toUtf8(), name), hex);	// BOM
		// Another file's line is skipped; SHA256SUMS-like lists work too.
		const QString other = UpdateCheckTestHelpers::sha256("y");
		TEST_COMPARE(UpdateCheck::parseChecksum((other + "  CircuitSim-0.6.0.zip\n" + hex + "  " + name + "\n").toUtf8(), name), hex);
		TEST_ASSERT(UpdateCheck::parseChecksum((other + "  CircuitSim-0.6.0.zip").toUtf8(), name).isEmpty());
		TEST_ASSERT(UpdateCheck::parseChecksum("not a checksum", name).isEmpty());
		TEST_ASSERT(UpdateCheck::parseChecksum("", name).isEmpty());

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = QDir(dir.path()).filePath(name);
		QFile file(path);
		TEST_ASSERT(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
		file.close();
		TEST_COMPARE(UpdateCheck::fileSha256(path), hex);
		TEST_ASSERT(UpdateCheck::verifyFile(path, hex.toUpper()));
		TEST_ASSERT(!UpdateCheck::verifyFile(path, other));
		TEST_ASSERT(!UpdateCheck::verifyFile(path, QString()));
		TEST_ASSERT(!UpdateCheck::verifyFile(QDir(dir.path()).filePath(QStringLiteral("missing")), hex));
	}

	TEST_FUNCTION(downloadVerified)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateCheckTestHelpers;
		Setup setup;
		const QByteArray installer = "the installer bytes";
		setup.fake->answers[setupUrl()] = installer;
		setup.fake->answers[checksumUrl()] = (sha256(installer) + "  CircuitSim-Setup-0.6.0.exe\n").toUtf8();
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::Available);

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString folder = QDir(dir.path()).filePath(QStringLiteral("update"));
		TEST_ASSERT(setup.checker.apply(folder) == UpdateChecker::Apply::Download);
		TEST_COMPARE(setup.fake->downloads, (QStringList{ checksumUrl(), setupUrl() }));
		TEST_ASSERT(setup.failed.isEmpty());
		const QString expected = QDir(folder).filePath(QStringLiteral("CircuitSim-Setup-0.6.0.exe"));
		TEST_COMPARE(setup.ready, QStringList{ expected });
		TEST_ASSERT(QFile::exists(expected));
		TEST_ASSERT(!QFile::exists(expected + QStringLiteral(".sha256")));	// the checksum file is not needed any more
		TEST_ASSERT(setup.opened.isEmpty());
		TEST_ASSERT(!setup.checker.isDownloading());
	}

	TEST_FUNCTION(downloadMismatchDeleted)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateCheckTestHelpers;
		Setup setup;
		setup.fake->answers[setupUrl()] = "a tampered installer";
		setup.fake->answers[checksumUrl()] = (sha256("the installer bytes") + "  CircuitSim-Setup-0.6.0.exe\n").toUtf8();
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::Available);
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		TEST_ASSERT(setup.checker.apply(dir.path()) == UpdateChecker::Apply::Download);
		TEST_ASSERT(setup.ready.isEmpty());
		TEST_COMPARE(setup.failed.size(), qsizetype(1));
		TEST_ASSERT(QDir(dir.path()).entryList(QDir::Files).isEmpty());	// installer and checksum deleted

		// A checksum file without a checksum: refused, deleted, the installer not even downloaded.
		setup.failed.clear();
		setup.fake->downloads.clear();
		setup.fake->answers[checksumUrl()] = "<html>Not Found</html>";
		TEST_ASSERT(setup.checker.apply(dir.path()) == UpdateChecker::Apply::Download);
		TEST_COMPARE(setup.failed.size(), qsizetype(1));
		TEST_COMPARE(setup.fake->downloads, QStringList{ checksumUrl() });
		TEST_ASSERT(QDir(dir.path()).entryList(QDir::Files).isEmpty());
		TEST_ASSERT(setup.ready.isEmpty());
	}

	TEST_FUNCTION(checksumMissingRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateCheckTestHelpers;
		Setup setup;
		setup.fake->answers[apiUrl()] = release(QStringLiteral("v0.6.0"), false, false);
		setup.fake->answers[setupUrl()] = "the installer bytes";
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::Available);
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		setup.checker.apply(dir.path());
		TEST_COMPARE(setup.failed.size(), qsizetype(1));
		TEST_ASSERT(setup.fake->downloads.isEmpty());
		TEST_ASSERT(setup.ready.isEmpty());
		TEST_ASSERT(QDir(dir.path()).entryList(QDir::Files).isEmpty());

		// The checksum asset is listed, but its download fails: refused too.
		setup.failed.clear();
		setup.fake->answers[apiUrl()] = release(QStringLiteral("v0.6.0"));
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::Available);
		setup.checker.apply(dir.path());
		TEST_COMPARE(setup.failed.size(), qsizetype(1));
		TEST_COMPARE(setup.fake->downloads, QStringList{ checksumUrl() });
		TEST_ASSERT(setup.ready.isEmpty());
		TEST_ASSERT(QDir(dir.path()).entryList(QDir::Files).isEmpty());
	}

	TEST_FUNCTION(portableOpensPage)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateCheckTestHelpers;
		Setup setup;
		setup.checker.setPortable(true);
		setup.fake->answers[setupUrl()] = "the installer bytes";
		setup.fake->answers[checksumUrl()] = sha256("the installer bytes").toUtf8();
		TEST_ASSERT(setup.checker.checkNow() == UpdateChecker::Result::Available);
		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		TEST_ASSERT(setup.checker.apply(dir.path()) == UpdateChecker::Apply::OpenPage);
		TEST_COMPARE(setup.opened, QStringList{ QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/tag/v0.6.0") });
		TEST_ASSERT(setup.fake->downloads.isEmpty());
		TEST_ASSERT(setup.ready.isEmpty() && setup.failed.isEmpty());
		TEST_ASSERT(QDir(dir.path()).entryList(QDir::Files).isEmpty());
	}

	TEST_FUNCTION(noNetworkIsSilent)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateCheckTestHelpers;
		Setup setup;
		setup.fake->offline = true;
		TEST_ASSERT(setup.checker.checkAtStart() == UpdateChecker::Result::Failed);
		TEST_ASSERT(setup.results == std::vector<UpdateChecker::Result>{ UpdateChecker::Result::Failed });
		TEST_ASSERT(setup.available.isEmpty());
		TEST_ASSERT(!setup.checker.available().has_value());
		TEST_COMPARE(setup.lastCheckChanges, 0);	// not recorded: the next start tries again
		TEST_ASSERT(!setup.checker.lastCheck().isValid());
		TEST_ASSERT(!setup.checker.isChecking());
		// Nothing to apply.
		TEST_ASSERT(setup.checker.apply(QDir::tempPath()) == UpdateChecker::Apply::Nothing);
		TEST_ASSERT(setup.failed.isEmpty() && setup.opened.isEmpty());
		// Back online: works.
		setup.fake->offline = false;
		TEST_ASSERT(setup.checker.checkAtStart() == UpdateChecker::Result::Available);
	}
};

TEST_INSTANTIATE(TST_updateCheck);
