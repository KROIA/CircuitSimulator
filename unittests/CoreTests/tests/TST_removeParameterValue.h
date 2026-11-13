// @file TST_removeParameterValue.h
// @brief Tests of block.removeParameterValue (T-078): an orphaned instance value goes in one undo step and the ERC no
// longer reports it; undo brings it back byte for byte; a declared key returns to the default; refusals change nothing.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockParameters.h"

class TST_removeParameterValue : public UnitTest::Test
{
	TEST_CLASS(TST_removeParameterValue)
public:
	TST_removeParameterValue()
		: Test("TST_removeParameterValue")
	{
		ADD_TEST(TST_removeParameterValue::removesOrphanInOneStep);
		ADD_TEST(TST_removeParameterValue::declaredKeyAndRefusals);
	}

private:
	// "delay" removed from Light leaves A1 = 5 and A2 = =3+2 as orphans; removing A2's (by tag) clears its finding only,
	// one undo step; undo restores it; the selected instance is the default.
	TEST_FUNCTION(removesOrphanInOneStep)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockParameterTestHelpers;

		ProjectSession session;
		const QString light = lightTwice(session);
		TEST_ASSERT(setParameters(session, light, { record({ { "key", "delay" }, { "default", 2.0 } }) }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A1" }, { "key", "delay" }, { "value", 5.0 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A2" }, { "key", "delay" }, { "value", "=3+2" } }).ok);
		TEST_ASSERT(setParameters(session, light, {}).ok);
		TEST_COMPARE(int(findings(session, QStringLiteral("erc.orphanedParameterValue")).size()), 2);
		const QByteArray orphaned = bytesOf(session);
		const int steps = session.undoStack().count();

		TEST_ASSERT(session.run(QStringLiteral("block.removeParameterValue"), { { "instance", "A2" }, { "key", "delay" } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const std::vector<Diagnostic> left = findings(session, QStringLiteral("erc.orphanedParameterValue"));
		TEST_COMPARE(int(left.size()), 1);
		if (!left.empty())
			TEST_COMPARE(left.front().arguments.join(','), QString("A1,delay"));

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == orphaned);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(int(findings(session, QStringLiteral("erc.orphanedParameterValue")).size()), 1);

		// Without `instance`: the selected one.
		const Definition* root = session.context().project.definition(session.context().project.root);
		const Id a1 = root->sheets().front().instances().front().id();
		session.setSelection({ a1 });
		TEST_ASSERT(session.run(QStringLiteral("block.removeParameterValue"), { { "key", "delay" } }).ok);
		TEST_ASSERT(findings(session, QStringLiteral("erc.orphanedParameterValue")).empty());
		TEST_ASSERT(session.context().project.definition(session.context().project.root)->instance(a1)->parameters.empty());
	}

	// A declared key returns to the default; a key without a value and an unknown instance are refused unchanged.
	TEST_FUNCTION(declaredKeyAndRefusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockParameterTestHelpers;

		ProjectSession session;
		const QString light = lightTwice(session);
		TEST_ASSERT(setParameters(session, light, { record({ { "key", "delay" }, { "default", 2.0 } }) }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A1" }, { "key", "delay" }, { "value", 5.0 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("block.removeParameterValue"), { { "instance", "A1" }, { "key", "delay" } }).ok);
		const QVariantMap entry = entryOf(session.run(QStringLiteral("query.parameters"), { { "instance", "A1" } }).data.toList(), QStringLiteral("delay"));
		TEST_ASSERT(entry.value("source") == "default" && entry.value("value") == 2.0);

		const QByteArray before = bytesOf(session);
		const int steps = session.undoStack().count();
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.removeParameterValue"), { { "instance", "A1" }, { "key", "delay" } })), QString("edit.unknownKey"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.removeParameterValue"), { { "instance", "Z9" }, { "key", "delay" } })), QString("command.badArgument"));
		session.setSelection({});
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.removeParameterValue"), { { "key", "delay" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.removeParameterValue"), { { "instance", "A1" } })), QString("command.missingArgument"));
		TEST_ASSERT(bytesOf(session) == before);
		TEST_COMPARE(session.undoStack().count(), steps);
	}
};

TEST_INSTANTIATE(TST_removeParameterValue);
