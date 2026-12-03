// @file TST_updateChangelog.h
// @brief The "What's new" data (T-239, D-074): changelog.json parsing (valid, unknown topic and kind, missing "de",
// a plain string text, invalid JSON and wrong formats), the release list and the range installed < version <= newest
// (fixture update/releases.json: drafts, pre-releases, a suffixed tag and a newer release are left out), and the
// loader through a fake fetcher: changelog.json per release, the release body when the asset is missing or invalid,
// a failed release list. No test opens a network connection.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_updateCheck.h"
#include <QFile>

namespace UpdateChangelogTestHelpers
{
	using namespace CircuitSimulator;

	inline QByteArray fixture(const QString& name)
	{
		QFile file(QStringLiteral(CS_FIXTURES_DIR "/update/") + name);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	inline QString listUrl() { return QStringLiteral("https://api.github.com/repos/KROIA/CircuitSimulator/releases?per_page=50"); }
	inline QString assetUrl(const QString& tag)
	{
		return QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/download/%1/changelog.json").arg(tag);
	}

	// The fake fetcher with the release list and the changelogs of 0.7.1 and 0.7.0; 0.6.2's asset is no JSON.
	inline void answer(UpdateCheckTestHelpers::FakeFetcher& fake)
	{
		fake.answers[listUrl()] = fixture(QStringLiteral("releases.json"));
		fake.answers[assetUrl(QStringLiteral("v0.7.1"))] = fixture(QStringLiteral("changelog-0.7.1.json"));
		fake.answers[assetUrl(QStringLiteral("v0.7.0"))] = fixture(QStringLiteral("changelog-0.7.0.json"));
		fake.answers[assetUrl(QStringLiteral("v0.6.2"))] = "<html>Not Found</html>";
	}
}

class TST_updateChangelog : public UnitTest::Test
{
	TEST_CLASS(TST_updateChangelog)
public:
	TST_updateChangelog()
		: Test("TST_updateChangelog")
	{
		ADD_TEST(TST_updateChangelog::parsesChangelog);
		ADD_TEST(TST_updateChangelog::unknownTopicAndKind);
		ADD_TEST(TST_updateChangelog::invalidChangelogs);
		ADD_TEST(TST_updateChangelog::selectsVersionRange);
		ADD_TEST(TST_updateChangelog::bodyFallback);
		ADD_TEST(TST_updateChangelog::loaderFetchesRange);
		ADD_TEST(TST_updateChangelog::loaderFailsQuietly);
	}

private:
	TEST_FUNCTION(parsesChangelog)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateChangelogTestHelpers;
		const std::optional<ReleaseChanges> changes = UpdateChangelog::parseChangelog(fixture(QStringLiteral("changelog-0.7.0.json")));
		TEST_ASSERT(changes.has_value());
		if (!changes)
			return;
		TEST_ASSERT(changes->hasChangelog);
		TEST_COMPARE(changes->version, QStringLiteral("0.7.0"));
		TEST_ASSERT(changes->date == QDate(2026, 12, 5));
		TEST_COMPARE(int(changes->entries.size()), 14);
		TEST_ASSERT(!changes->isPatch());
		const ChangelogEntry& first = changes->entries.front();
		TEST_COMPARE(first.topic, QStringLiteral("features"));
		TEST_ASSERT(first.kind == ChangelogEntry::Kind::New);
		TEST_ASSERT(first.textIn(QStringLiteral("de")).startsWith(QStringLiteral("Updates: Eine grüne")));
		TEST_ASSERT(first.textIn(QStringLiteral("en")).startsWith(QStringLiteral("Updates: a green")));
		TEST_ASSERT(first.detailsIn(QStringLiteral("de")).isEmpty());
		// Details in both languages.
		const ChangelogEntry& gates = changes->entries[5];
		TEST_COMPARE(gates.topic, QStringLiteral("module:logic"));
		TEST_COMPARE(gates.detailsIn(QStringLiteral("de")), QStringLiteral("Die separaten Gatter mit 3 und 4 Eingängen entfallen; ältere Projekte öffnen sich weiterhin."));
		// No "de": English.
		const ChangelogEntry& previews = changes->entries[7];
		TEST_COMPARE(previews.textIn(QStringLiteral("de")), QStringLiteral("Timers, counters and flip-flops show a small signal preview in the tooltip and in Properties"));
		// Kinds.
		TEST_ASSERT(changes->entries[8].kind == ChangelogEntry::Kind::Changed);
		TEST_ASSERT(changes->entries[9].kind == ChangelogEntry::Kind::Improved);
		const std::optional<ReleaseChanges> patch = UpdateChangelog::parseChangelog(fixture(QStringLiteral("changelog-0.7.1.json")));
		TEST_ASSERT(patch && patch->isPatch() && patch->entries.front().kind == ChangelogEntry::Kind::Fixed);
		// A plain string text is English; a byte order mark is fine; an entry without text is skipped.
		const std::optional<ReleaseChanges> plain = UpdateChangelog::parseChangelog(
			"\xEF\xBB\xBF{\"format\":1,\"version\":\"1.0.0\",\"entries\":[{\"topic\":\"ui\",\"kind\":\"new\",\"text\":\"Plain\"},"
			"{\"topic\":\"ui\",\"kind\":\"new\",\"text\":{}}]}");
		TEST_ASSERT(plain.has_value());
		if (plain)
		{
			TEST_COMPARE(int(plain->entries.size()), 1);
			TEST_COMPARE(plain->entries.front().textIn(QStringLiteral("de")), QStringLiteral("Plain"));
			TEST_ASSERT(!plain->date.isValid());
		}
	}

	TEST_FUNCTION(unknownTopicAndKind)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateChangelogTestHelpers;
		const std::optional<ReleaseChanges> changes = UpdateChangelog::parseChangelog(fixture(QStringLiteral("changelog-0.7.0.json")));
		TEST_ASSERT(changes.has_value());
		if (!changes)
			return;
		const ChangelogEntry& last = changes->entries.back();
		TEST_COMPARE(last.topic, QStringLiteral("performance"));	// kept as it is; the dialog gives it a generic icon
		TEST_ASSERT(last.kind == ChangelogEntry::Kind::Improved);	// "removed" is unknown
		TEST_ASSERT(UpdateChangelog::parseKind(QStringLiteral(" FIXED ")) == ChangelogEntry::Kind::Fixed);
		TEST_ASSERT(UpdateChangelog::parseKind(QString()) == ChangelogEntry::Kind::Improved);
		const std::optional<ReleaseChanges> noTopic = UpdateChangelog::parseChangelog(R"({"format":1,"entries":[{"text":{"de":"Nur deutsch"}}]})");
		TEST_ASSERT(noTopic && noTopic->entries.front().topic == QStringLiteral("other"));
		if (noTopic)
			TEST_COMPARE(noTopic->entries.front().textIn(QStringLiteral("en")), QStringLiteral("Nur deutsch"));	// the only language
	}

	TEST_FUNCTION(invalidChangelogs)
	{
		TEST_START;
		using CircuitSimulator::UpdateChangelog;
		TEST_ASSERT(!UpdateChangelog::parseChangelog("not json"));
		TEST_ASSERT(!UpdateChangelog::parseChangelog(""));
		TEST_ASSERT(!UpdateChangelog::parseChangelog("[]"));
		TEST_ASSERT(!UpdateChangelog::parseChangelog(R"({"format":2,"entries":[{"text":"x"}]})"));	// unknown format
		TEST_ASSERT(!UpdateChangelog::parseChangelog(R"({"entries":[{"text":"x"}]})"));	// no format
		TEST_ASSERT(!UpdateChangelog::parseChangelog(R"({"format":1,"entries":{}})"));
		TEST_ASSERT(!UpdateChangelog::parseChangelog(R"({"format":1,"entries":[]})"));	// nothing to show
		TEST_ASSERT(!UpdateChangelog::parseChangelog(R"({"format":1,"entries":[{"topic":"ui"}]})"));
	}

	TEST_FUNCTION(selectsVersionRange)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateChangelogTestHelpers;
		TEST_COMPARE(UpdateChangelog::releasesUrl(UpdateCheck::defaultRepository()).toString(), listUrl());
		TEST_ASSERT(!UpdateChangelog::releasesUrl(QStringLiteral("nothing")).isValid());
		const std::vector<UpdateRelease> all = UpdateChangelog::parseReleaseList(fixture(QStringLiteral("releases.json")));
		TEST_COMPARE(int(all.size()), 10);
		TEST_ASSERT(UpdateChangelog::parseReleaseList("{}").empty());
		TEST_ASSERT(UpdateChangelog::parseReleaseList("junk").empty());

		const auto versions = [](const std::vector<UpdateRelease>& releases) {
			QStringList list;
			for (const UpdateRelease& release : releases)
				list << release.version;
			return list;
		};
		// installed < version <= newest; no draft (0.7.5), pre-release (0.6.9), suffixed tag (0.8.0-rc1), newer (0.7.2).
		TEST_COMPARE(versions(UpdateChangelog::selectReleases(all, QStringLiteral("0.6.0"), QStringLiteral("0.7.1"))),
					 (QStringList{ QStringLiteral("0.7.1"), QStringLiteral("0.7.0"), QStringLiteral("0.6.2"), QStringLiteral("0.6.1") }));
		TEST_COMPARE(versions(UpdateChangelog::selectReleases(all, QStringLiteral("v0.7.0"), QStringLiteral("v0.7.2"))),
					 (QStringList{ QStringLiteral("0.7.2"), QStringLiteral("0.7.1") }));
		TEST_ASSERT(UpdateChangelog::selectReleases(all, QStringLiteral("0.7.1"), QStringLiteral("0.7.1")).empty());
		// Unsorted input comes out newest first.
		std::vector<UpdateRelease> reversed(all.rbegin(), all.rend());
		TEST_COMPARE(versions(UpdateChangelog::selectReleases(reversed, QStringLiteral("0.5.0"), QStringLiteral("0.7.0"))),
					 (QStringList{ QStringLiteral("0.7.0"), QStringLiteral("0.6.2"), QStringLiteral("0.6.1"), QStringLiteral("0.6.0") }));
		// The release fields the dialog reads.
		const UpdateRelease& release = all[2];
		TEST_COMPARE(release.version, QStringLiteral("0.7.1"));
		TEST_COMPARE(release.body, QStringLiteral("Release notes of 0.7.1."));
		TEST_ASSERT(release.publishedAt.date() == QDate(2026, 12, 20));
		TEST_ASSERT(release.asset(UpdateChangelog::assetName()) != nullptr);
	}

	TEST_FUNCTION(bodyFallback)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateChangelogTestHelpers;
		const std::vector<UpdateRelease> all = UpdateChangelog::parseReleaseList(fixture(QStringLiteral("releases.json")));
		TEST_ASSERT(all.size() == 10);
		if (all.size() != 10)
			return;
		const UpdateRelease& noAsset = all[7];	// 0.6.1
		ReleaseChanges changes = UpdateChangelog::changesOf(noAsset, nullptr);
		TEST_ASSERT(!changes.hasChangelog);
		TEST_ASSERT(changes.entries.empty());
		TEST_COMPARE(changes.notes, QStringLiteral("Release notes of 0.6.1 (no changelog.json)."));
		TEST_COMPARE(changes.version, QStringLiteral("0.6.1"));
		TEST_ASSERT(changes.date == QDate(2026, 11, 30));
		TEST_ASSERT(changes.isPatch());
		TEST_COMPARE(changes.htmlUrl.toString(), QStringLiteral("https://github.com/KROIA/CircuitSimulator/releases/tag/v0.6.1"));
		const QByteArray invalid = "<html>Not Found</html>";
		changes = UpdateChangelog::changesOf(all[6], &invalid);
		TEST_ASSERT(!changes.hasChangelog);
		TEST_ASSERT(changes.notes.startsWith(QStringLiteral("Fixes for 0.6.1:")));
		// A valid file: its entries and date; the tag's version wins over the file's.
		const QByteArray valid = fixture(QStringLiteral("changelog-0.7.0.json"));
		changes = UpdateChangelog::changesOf(all[2], &valid);
		TEST_ASSERT(changes.hasChangelog && changes.notes.isEmpty());
		TEST_COMPARE(changes.version, QStringLiteral("0.7.1"));
		TEST_ASSERT(changes.date == QDate(2026, 12, 5));
	}

	TEST_FUNCTION(loaderFetchesRange)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateChangelogTestHelpers;
		UpdateCheckTestHelpers::FakeFetcher fake;
		answer(fake);
		UpdateChangelogLoader loader;
		int finished = 0;
		QObject::connect(&loader, &UpdateChangelogLoader::finished, [&finished]() { ++finished; });
		TEST_ASSERT(loader.load(&fake, UpdateCheck::defaultRepository(), QStringLiteral("0.6.0"), QStringLiteral("0.7.1")));
		TEST_COMPARE(finished, 1);
		TEST_ASSERT(loader.state() == UpdateChangelogLoader::State::Loaded);
		TEST_ASSERT(loader.covers(UpdateCheck::defaultRepository(), QStringLiteral("0.6.0"), QStringLiteral("0.7.1")));
		TEST_ASSERT(!loader.covers(UpdateCheck::defaultRepository(), QStringLiteral("0.6.0"), QStringLiteral("0.7.2")));
		// The list, then the assets of 0.7.1, 0.7.0, 0.6.2 (0.6.1 has none).
		TEST_COMPARE(fake.jsonRequests, (QStringList{ listUrl(), assetUrl(QStringLiteral("v0.7.1")), assetUrl(QStringLiteral("v0.7.0")),
													  assetUrl(QStringLiteral("v0.6.2")) }));
		const std::vector<ReleaseChanges>& releases = loader.releases();
		TEST_COMPARE(int(releases.size()), 4);
		if (releases.size() != 4)
			return;
		TEST_COMPARE(releases[0].version, QStringLiteral("0.7.1"));
		TEST_COMPARE(int(releases[0].entries.size()), 6);
		TEST_COMPARE(int(releases[1].entries.size()), 14);
		TEST_ASSERT(!releases[2].hasChangelog && releases[2].notes.startsWith(QStringLiteral("Fixes for 0.6.1:")));
		TEST_ASSERT(!releases[3].hasChangelog && releases[3].notes.startsWith(QStringLiteral("Release notes of 0.6.1")));
		TEST_ASSERT(fake.downloads.isEmpty());

		// A failed asset: that release's body.
		fake.answers.erase(assetUrl(QStringLiteral("v0.7.0")));
		TEST_ASSERT(loader.load(&fake, UpdateCheck::defaultRepository(), QStringLiteral("0.6.0"), QStringLiteral("0.7.1")));
		TEST_ASSERT(loader.state() == UpdateChangelogLoader::State::Loaded);
		TEST_ASSERT(loader.releases().size() == 4 && !loader.releases()[1].hasChangelog);
		if (loader.releases().size() == 4)
			TEST_COMPARE(loader.releases()[1].notes, QStringLiteral("Release notes of 0.7.0."));
	}

	TEST_FUNCTION(loaderFailsQuietly)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace UpdateChangelogTestHelpers;
		UpdateCheckTestHelpers::FakeFetcher fake;
		answer(fake);
		fake.offline = true;
		UpdateChangelogLoader loader;
		int finished = 0;
		QObject::connect(&loader, &UpdateChangelogLoader::finished, [&finished]() { ++finished; });
		TEST_ASSERT(loader.load(&fake, UpdateCheck::defaultRepository(), QStringLiteral("0.6.0"), QStringLiteral("0.7.1")));
		TEST_COMPARE(finished, 1);
		TEST_ASSERT(loader.state() == UpdateChangelogLoader::State::Failed);
		TEST_ASSERT(loader.releases().empty());
		TEST_ASSERT(!loader.covers(UpdateCheck::defaultRepository(), QStringLiteral("0.6.0"), QStringLiteral("0.7.1")));	// tried again
		// An answer that is no list.
		fake.offline = false;
		fake.answers[listUrl()] = R"({"message":"API rate limit exceeded"})";
		loader.load(&fake, UpdateCheck::defaultRepository(), QStringLiteral("0.6.0"), QStringLiteral("0.7.1"));
		TEST_ASSERT(loader.state() == UpdateChangelogLoader::State::Failed);
		// No fetcher, no repository.
		TEST_ASSERT(!loader.load(nullptr, UpdateCheck::defaultRepository(), QStringLiteral("0.6.0"), QStringLiteral("0.7.1")));
		TEST_ASSERT(!loader.load(&fake, QStringLiteral("nothing"), QStringLiteral("0.6.0"), QStringLiteral("0.7.1")));
		TEST_ASSERT(loader.state() == UpdateChangelogLoader::State::Failed);
		TEST_COMPARE(finished, 4);
		// An empty range is loaded, with nothing in it.
		fake.answers[listUrl()] = fixture(QStringLiteral("releases.json"));
		TEST_ASSERT(loader.load(&fake, UpdateCheck::defaultRepository(), QStringLiteral("0.7.1"), QStringLiteral("0.7.1")));
		TEST_ASSERT(loader.state() == UpdateChangelogLoader::State::Loaded && loader.releases().empty());
	}
};

TEST_INSTANTIATE(TST_updateChangelog);
