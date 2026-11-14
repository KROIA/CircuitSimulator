// @file TST_find.h
// @brief query.find (T-087) on the nested example with a coil Q1 added to the root and to "Delayed light" (A1, A2):
// tags, notations, definition names (any language) and sheet names, case-insensitive, in walk order with the instance
// paths of each hit's block; the lock flag (T-085) and a block the root does not reach; a device of several parts is
// one hit (I-012).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockLock.h"
#include "tests/TST_library.h"

namespace FindTestHelpers
{
	using namespace CircuitSimulator;

	struct Nested
	{
		QUuid root;
		Id rootQ1 = 0;
		Id lightQ1 = 0;
		Id a1 = 0;
		Id a2 = 0;
		Id a3 = 0;	// in Delayed light
		Id h1 = 0;	// in Delayed light
	};

	inline Id taggedInstance(const Definition& block, const QString& tag)
	{
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
				if (const Device* device = block.device(instance.device()); device && device->tag == tag)
					return instance.id();
		return 0;
	}

	// Opens the nested example in `session` and places a coil (Q1) on the root's sheet and on Delayed light's sheet.
	inline bool openNestedWithCoils(ProjectSession& session, Nested& ids)
	{
		session.addLibrary(LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath));
		if (!session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kNestedPath }, { "untitled", true } }).ok)
			return false;
		const QVariantMap coil{ { "definition", "Contactor / relay coil" }, { "x", 40 }, { "y", 40 } };
		const CommandResult root = session.run(QStringLiteral("edit.place"), coil);
		if (!root.ok || !session.run(QStringLiteral("view.open"), { { "path", "A1" } }).ok)
			return false;
		const CommandResult light = session.run(QStringLiteral("edit.place"), coil);
		if (!light.ok)
			return false;
		const Project& project = session.context().project;
		ids.root = project.root;
		ids.rootQ1 = Id(root.data.toULongLong());
		ids.lightQ1 = Id(light.data.toULongLong());
		const Definition* rootBlock = project.definition(project.root);
		const Definition* lightBlock = project.definition(BlockLockTestHelpers::lightId());
		if (!rootBlock || !lightBlock)
			return false;
		ids.a1 = taggedInstance(*rootBlock, QStringLiteral("A1"));
		ids.a2 = taggedInstance(*rootBlock, QStringLiteral("A2"));
		ids.a3 = taggedInstance(*lightBlock, QStringLiteral("A3"));
		ids.h1 = taggedInstance(*lightBlock, QStringLiteral("H1"));
		return taggedInstance(*rootBlock, QStringLiteral("Q1")) == ids.rootQ1 && taggedInstance(*lightBlock, QStringLiteral("Q1")) == ids.lightQ1;
	}

	inline QVariantList find(ProjectSession& session, const QString& text)
	{
		const CommandResult result = session.run(QStringLiteral("query.find"), { { "text", text } });
		return result.ok ? result.data.toList() : QVariantList{ QStringLiteral("failed") };
	}

	// The path texts of a hit, e.g. ["A1", "A2"]; the root's empty path is "".
	inline QStringList pathTexts(const QVariant& hit)
	{
		QStringList texts;
		for (const QVariant& place : hit.toMap().value(QStringLiteral("paths")).toList())
			texts.append(place.toMap().value(QStringLiteral("text")).toString());
		return texts;
	}

	inline QString field(const QVariant& hit, const char* name)
	{
		return hit.toMap().value(QString::fromLatin1(name)).toString();
	}

	inline Id element(const QVariant& hit)
	{
		return Id(hit.toMap().value(QStringLiteral("element")).toULongLong());
	}
}

class TST_find : public UnitTest::Test
{
	TEST_CLASS(TST_find)
public:
	TST_find()
		: Test("TST_find")
	{
		ADD_TEST(TST_find::tagsAcrossBlocks);
		ADD_TEST(TST_find::notationNamesAndSheets);
		ADD_TEST(TST_find::lockedAndUnreached);
		ADD_TEST(TST_find::deviceOnceAcrossParts);
	}

private:
	// "q1" finds the root's Q1 (the root's one empty path) and Delayed light's Q1 (paths A1 and A2), in walk order.
	TEST_FUNCTION(tagsAcrossBlocks)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FindTestHelpers;

		ProjectSession session;
		Nested ids;
		TEST_ASSERT(openNestedWithCoils(session, ids));
		const QString light = BlockLockTestHelpers::text(BlockLockTestHelpers::lightId());

		const QVariantList hits = find(session, QStringLiteral("q1"));
		TEST_COMPARE(hits.size(), qsizetype(2));
		if (hits.size() != 2)
			return;
		TEST_COMPARE(field(hits[0], "kind"), QStringLiteral("tag"));
		TEST_COMPARE(field(hits[0], "text"), QStringLiteral("Q1"));
		TEST_COMPARE(field(hits[0], "definition"), ids.root.toString(QUuid::WithoutBraces));
		TEST_COMPARE(element(hits[0]), ids.rootQ1);
		TEST_COMPARE(pathTexts(hits[0]), QStringList({ QString() }));
		TEST_COMPARE(field(hits[1], "kind"), QStringLiteral("tag"));
		TEST_COMPARE(field(hits[1], "definition"), light);
		TEST_COMPARE(element(hits[1]), ids.lightQ1);
		TEST_COMPARE(pathTexts(hits[1]), QStringList({ "A1", "A2" }));
		const QVariantList places = hits[1].toMap().value(QStringLiteral("paths")).toList();
		TEST_ASSERT(places[0].toMap().value(QStringLiteral("path")).toList() == QVariantList{ QVariant(qulonglong(ids.a1)) });
		TEST_ASSERT(places[1].toMap().value(QStringLiteral("path")).toList() == QVariantList{ QVariant(qulonglong(ids.a2)) });
		TEST_ASSERT(!hits[1].toMap().value(QStringLiteral("locked")).toBool());
		const Id sheet = session.context().project.definition(BlockLockTestHelpers::lightId())->sheets().front().id();
		TEST_COMPARE(hits[1].toMap().value(QStringLiteral("sheet")).toULongLong(), qulonglong(sheet));

		TEST_ASSERT(find(session, QStringLiteral("Q1")) == hits);	// any case
		TEST_ASSERT(find(session, QString()).isEmpty());
		TEST_ASSERT(find(session, QStringLiteral("   ")).isEmpty());
		TEST_ASSERT(find(session, QStringLiteral("no such thing")).isEmpty());
		TEST_ASSERT(!session.run(QStringLiteral("query.find")).ok);	// text is required
	}

	// A notation lists only the paths it names; definition names match in any language; sheet names.
	TEST_FUNCTION(notationNamesAndSheets)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FindTestHelpers;

		ProjectSession session;
		Nested ids;
		TEST_ASSERT(openNestedWithCoils(session, ids));
		const QString light = BlockLockTestHelpers::text(BlockLockTestHelpers::lightId());
		const QString stage = BlockLockTestHelpers::text(BlockLockTestHelpers::stageId());

		QVariantList hits = find(session, QStringLiteral("a2/q"));
		TEST_COMPARE(hits.size(), qsizetype(1));
		if (hits.size() == 1)
		{
			TEST_COMPARE(field(hits[0], "kind"), QStringLiteral("notation"));
			TEST_COMPARE(field(hits[0], "text"), QStringLiteral("A2/Q1"));
			TEST_COMPARE(element(hits[0]), ids.lightQ1);
			TEST_COMPARE(pathTexts(hits[0]), QStringList({ "A2" }));
		}

		hits = find(session, QStringLiteral("LAMP"));
		TEST_COMPARE(hits.size(), qsizetype(1));
		if (hits.size() == 1)
		{
			TEST_COMPARE(field(hits[0], "kind"), QStringLiteral("definition"));
			TEST_COMPARE(field(hits[0], "text"), QStringLiteral("Lamp"));
			TEST_COMPARE(field(hits[0], "definition"), light);
			TEST_COMPARE(element(hits[0]), ids.h1);
		}
		hits = find(session, QStringLiteral("meldeleuchte"));
		TEST_COMPARE(hits.size(), qsizetype(1));
		if (hits.size() == 1)
			TEST_COMPARE(field(hits[0], "text"), QStringLiteral("Meldeleuchte"));

		// The instance A3 of "Timer stage" in Delayed light, then the sheet "Timer stage" of that block (at A1/A3, A2/A3).
		hits = find(session, QStringLiteral("timer stage"));
		TEST_COMPARE(hits.size(), qsizetype(2));
		if (hits.size() == 2)
		{
			TEST_COMPARE(field(hits[0], "kind"), QStringLiteral("definition"));
			TEST_COMPARE(element(hits[0]), ids.a3);
			TEST_COMPARE(pathTexts(hits[0]), QStringList({ "A1", "A2" }));
			TEST_COMPARE(field(hits[1], "kind"), QStringLiteral("sheet"));
			TEST_COMPARE(field(hits[1], "text"), QStringLiteral("Timer stage"));
			TEST_COMPARE(field(hits[1], "definition"), stage);
			TEST_COMPARE(element(hits[1]), Id(0));
			TEST_COMPARE(pathTexts(hits[1]), QStringList({ "A1/A3", "A2/A3" }));
		}
	}

	// Hits in a locked block are listed with `locked`; a block the root does not reach comes last, without paths.
	TEST_FUNCTION(lockedAndUnreached)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FindTestHelpers;

		ProjectSession session;
		Nested ids;
		TEST_ASSERT(openNestedWithCoils(session, ids));
		TEST_ASSERT(session.run(QStringLiteral("block.lock"), { { "definition", "Delayed light" } }).ok);
		QVariantList hits = find(session, QStringLiteral("Q1"));
		TEST_COMPARE(hits.size(), qsizetype(2));
		if (hits.size() == 2)
		{
			TEST_ASSERT(!hits[0].toMap().value(QStringLiteral("locked")).toBool());
			TEST_ASSERT(hits[1].toMap().value(QStringLiteral("locked")).toBool());
			TEST_COMPARE(pathTexts(hits[1]), QStringList({ "A1", "A2" }));
		}

		const CommandResult spare = session.run(QStringLiteral("block.new"), { { "name", "Spare" } });
		TEST_ASSERT(spare.ok);
		hits = find(session, QStringLiteral("main"));
		TEST_COMPARE(hits.size(), qsizetype(2));
		if (hits.size() == 2)
		{
			TEST_COMPARE(field(hits[0], "definition"), ids.root.toString(QUuid::WithoutBraces));
			TEST_COMPARE(pathTexts(hits[0]), QStringList({ QString() }));
			TEST_COMPARE(field(hits[1], "kind"), QStringLiteral("sheet"));
			TEST_COMPARE(field(hits[1], "definition"), spare.data.toString());
			TEST_ASSERT(pathTexts(hits[1]).isEmpty());
		}
	}

	// I-012: the timer T1 of Timer stage has two parts (its coil and its contact); its tag and its notation are one
	// hit each, at the first part, with both parts in `elements` (sheet order).
	TEST_FUNCTION(deviceOnceAcrossParts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FindTestHelpers;

		ProjectSession session;
		Nested ids;
		TEST_ASSERT(openNestedWithCoils(session, ids));
		const Definition* stage = session.context().project.definition(BlockLockTestHelpers::stageId());
		TEST_ASSERT(stage != nullptr && !stage->sheets().empty());
		if (!stage || stage->sheets().empty())
			return;
		QVariantList parts;
		for (const Instance& instance : stage->sheets().front().instances())
			if (const Device* device = stage->device(instance.device()); device && device->tag == QStringLiteral("T1"))
				parts.append(qulonglong(instance.id()));
		TEST_COMPARE(parts.size(), qsizetype(2));
		if (parts.size() != 2)
			return;

		QVariantList hits = find(session, QStringLiteral("t1"));
		TEST_COMPARE(hits.size(), qsizetype(1));
		if (hits.size() == 1)
		{
			TEST_COMPARE(field(hits[0], "kind"), QStringLiteral("tag"));
			TEST_COMPARE(field(hits[0], "definition"), BlockLockTestHelpers::text(BlockLockTestHelpers::stageId()));
			TEST_COMPARE(element(hits[0]), Id(parts[0].toULongLong()));
			TEST_ASSERT(hits[0].toMap().value(QStringLiteral("elements")).toList() == parts);
			TEST_COMPARE(pathTexts(hits[0]), QStringList({ "A1/A3", "A2/A3" }));
		}
		hits = find(session, QStringLiteral("a2/a3/t"));
		TEST_COMPARE(hits.size(), qsizetype(1));
		if (hits.size() == 1)
		{
			TEST_COMPARE(field(hits[0], "kind"), QStringLiteral("notation"));
			TEST_COMPARE(field(hits[0], "text"), QStringLiteral("A2/A3/T1"));
			TEST_COMPARE(element(hits[0]), Id(parts[0].toULongLong()));
			TEST_ASSERT(hits[0].toMap().value(QStringLiteral("elements")).toList() == parts);
			TEST_COMPARE(pathTexts(hits[0]), QStringList({ "A2/A3" }));
		}
		// A single-part device: `elements` is its one instance; a sheet hit has none.
		hits = find(session, QStringLiteral("q1"));
		TEST_ASSERT(!hits.isEmpty() && hits[0].toMap().value(QStringLiteral("elements")).toList() == QVariantList{ qulonglong(ids.rootQ1) });
		hits = find(session, QStringLiteral("timer stage"));
		TEST_ASSERT(hits.size() == 2 && hits[1].toMap().value(QStringLiteral("elements")).toList().isEmpty());
	}
};

TEST_INSTANTIATE(TST_find);
