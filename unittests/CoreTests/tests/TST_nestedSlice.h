// @file TST_nestedSlice.h
// @brief The M3 vertical slice fixture (T-070, unittests/fixtures/nestedSlice.csim): it loads without errors and
// round-trips, the two instances of "Light" simulate independently, and livePath maps a view's instance path to the
// running model's path (also for a block simulated standalone).
// The fixture: the root "Nested slice" with the supply G1 and the switches S1 and S2 (Switch NO, toggle by mouse),
// feeding the block instances A1 and A2 of "Light" through its ports P and N. "Light" holds A3, an instance of the
// block "Stage" fed from its ports; "Stage" holds the lamp H1 and the coil K1 between its ports P and N.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QFile>

namespace NestedSliceTestHelpers
{
	using namespace CircuitSimulator;

	inline QString fixturePath()
	{
		return QStringLiteral(CS_FIXTURES_DIR "/nestedSlice.csim");
	}

	inline bool flag(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok && result.data.toBool();
	}

	// The instance tagged `tag` in `block`; null when none.
	inline const Instance* tagged(const Definition& block, const QString& tag)
	{
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
				if (const Device* device = block.device(instance.device()); device && device->tag == tag)
					return &instance;
		return nullptr;
	}

	struct Ids
	{
		QUuid root, light, stage;
		Id a1 = 0, a2 = 0, a3 = 0;
	};

	inline Ids idsOf(const Project& project)
	{
		Ids ids;
		ids.root = project.root;
		const Definition* root = project.definition(project.root);
		const Instance* a1 = root ? tagged(*root, QStringLiteral("A1")) : nullptr;
		const Instance* a2 = root ? tagged(*root, QStringLiteral("A2")) : nullptr;
		const Definition* light = a1 ? project.definition(a1->definition) : nullptr;
		const Instance* a3 = light ? tagged(*light, QStringLiteral("A3")) : nullptr;
		ids.light = light ? light->id() : QUuid();
		ids.stage = a3 ? a3->definition : QUuid();
		ids.a1 = a1 ? a1->id() : 0;
		ids.a2 = a2 ? a2->id() : 0;
		ids.a3 = a3 ? a3->id() : 0;
		return ids;
	}
}

class TST_nestedSlice : public UnitTest::Test
{
	TEST_CLASS(TST_nestedSlice)
public:
	TST_nestedSlice()
		: Test("TST_nestedSlice")
	{
		ADD_TEST(TST_nestedSlice::loadsAndRoundTrips);
		ADD_TEST(TST_nestedSlice::instancesSimulateIndependently);
		ADD_TEST(TST_nestedSlice::blockAtPathWalks);
		ADD_TEST(TST_nestedSlice::livePathOfViews);
		ADD_TEST(TST_nestedSlice::livePathStandalone);
	}

private:
	// It loads without an error, every instance names a definition of the project, and writing what was read gives
	// text that reads back to the same text.
	TEST_FUNCTION(loadsAndRoundTrips)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NestedSliceTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT_M(loadProject(fixturePath(), project, error), (error.code + QLatin1Char(' ') + error.arguments.join(' ')).toStdString());
		for (const auto& entry : project.definitions())
			for (const Sheet& sheet : entry.second.sheets())
				for (const Instance& instance : sheet.instances())
					TEST_ASSERT(project.definition(instance.definition) != nullptr);
		const Ids ids = idsOf(project);
		TEST_ASSERT(ids.a1 != 0 && ids.a2 != 0 && ids.a3 != 0);
		TEST_ASSERT(!ids.light.isNull() && !ids.stage.isNull() && ids.light != ids.stage);
		const Definition* root = project.definition(project.root);
		TEST_COMPARE(root->instance(ids.a2)->definition, ids.light);
		TEST_ASSERT(tagged(*project.definition(ids.stage), QStringLiteral("H1")) != nullptr);
		TEST_ASSERT(tagged(*project.definition(ids.stage), QStringLiteral("K1")) != nullptr);

		const QByteArray written = writeProject(project);
		Project again;
		TEST_ASSERT(readProject(written, again, error));
		TEST_ASSERT(writeProject(again) == written);
		QFile file(fixturePath());
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		Project raw;
		TEST_ASSERT(readProject(file.readAll(), raw, error));
		TEST_COMPARE(raw.definitions().size(), project.definitions().size());
	}

	// S1 lights the lamp of A1 only and pulls in its coil; S2 then lights A2 too. No compile error, no ERC error.
	TEST_FUNCTION(instancesSimulateIndependently)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NestedSliceTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", fixturePath() } }).ok);
		const CommandResult start = session.run(QStringLiteral("sim.start"));
		TEST_ASSERT_M(start.ok, start.diagnostics.empty() ? std::string() : diagnosticLine(start.diagnostics.front()).toStdString());
		for (const Diagnostic& finding : session.context().findings)
			TEST_ASSERT_M(finding.severity != Diagnostic::Severity::Error, diagnosticLine(finding).toStdString());
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(!flag(session, "A1/A3/H1.on"));
		TEST_ASSERT(!flag(session, "A2/A3/H1.on"));

		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "kind", "toggle" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(flag(session, "A1/A3/H1.on"));
		TEST_ASSERT(flag(session, "A1/A3/K1.on"));
		TEST_ASSERT(!flag(session, "A2/A3/H1.on"));
		TEST_ASSERT(!flag(session, "A2/A3/K1.on"));

		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", "S2.switchManual" }, { "kind", "toggle" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(flag(session, "A2/A3/H1.on"));
		TEST_ASSERT(flag(session, "A1/A3/H1.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	TEST_FUNCTION(blockAtPathWalks)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NestedSliceTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(loadProject(fixturePath(), project, error));
		const Ids ids = idsOf(project);
		TEST_COMPARE(blockAtPath(project, ids.root, {}), ids.root);
		TEST_COMPARE(blockAtPath(project, ids.root, { ids.a2 }), ids.light);
		TEST_COMPARE(blockAtPath(project, ids.root, { ids.a1, ids.a3 }), ids.stage);
		TEST_COMPARE(blockAtPath(project, ids.light, { ids.a3 }), ids.stage);
		TEST_ASSERT(blockAtPath(project, ids.root, { 9999 }).isNull());
		// A part is no block level.
		const Instance* s1 = tagged(*project.definition(ids.root), QStringLiteral("S1"));
		TEST_ASSERT(s1 && blockAtPath(project, ids.root, { s1->id() }).isNull());
	}

	// The root's instances map to their own paths; a definition without an instance has no live path; nothing while
	// editing.
	TEST_FUNCTION(livePathOfViews)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NestedSliceTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", fixturePath() } }).ok);
		const Ids ids = idsOf(session.context().project);
		TEST_ASSERT(!livePath(session.context(), ids.root, {}).has_value());	// editing
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		const CommandContext& context = session.context();
		TEST_ASSERT(livePath(context, ids.root, {}) == std::optional<InstancePath>(InstancePath{}));
		TEST_ASSERT(livePath(context, ids.light, { ids.a2 }) == std::optional<InstancePath>(InstancePath{ ids.a2 }));
		TEST_ASSERT(livePath(context, ids.stage, { ids.a1, ids.a3 }) == std::optional<InstancePath>(InstancePath{ ids.a1, ids.a3 }));
		TEST_ASSERT(!livePath(context, ids.light, {}).has_value());				// no instance
		TEST_ASSERT(!livePath(context, ids.stage, { ids.a1 }).has_value());		// the path leads to Light
		TEST_ASSERT(!livePath(context, QUuid(), {}).has_value());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// sim.start {root: Light}: Light itself has the empty path, its Stage the part of the path below A1 or A2; the
	// project's root is not simulated.
	TEST_FUNCTION(livePathStandalone)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NestedSliceTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", fixturePath() } }).ok);
		const Ids ids = idsOf(session.context().project);
		TEST_ASSERT(session.run(QStringLiteral("sim.start"), { { "root", ids.light.toString(QUuid::WithoutBraces) } }).ok);
		const CommandContext& context = session.context();
		TEST_ASSERT(livePath(context, ids.light, {}) == std::optional<InstancePath>(InstancePath{}));
		TEST_ASSERT(livePath(context, ids.light, { ids.a2 }) == std::optional<InstancePath>(InstancePath{}));
		TEST_ASSERT(livePath(context, ids.stage, { ids.a2, ids.a3 }) == std::optional<InstancePath>(InstancePath{ ids.a3 }));
		TEST_ASSERT(!livePath(context, ids.root, {}).has_value());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_nestedSlice);
