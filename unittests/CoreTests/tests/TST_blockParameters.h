// @file TST_blockParameters.h
// @brief Tests of the block parameter commands (T-073): block.setParameters declares, edits, reorders and removes in
// one undo step; instance values of a removed key stay as orphans and the ERC reports erc.orphanedParameterValue; bad
// declarations are refused; query.parameters gives values, formula text, source and the resolved preview per path.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"

namespace BlockParameterTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	inline QByteArray bytesOf(const ProjectSession& session)
	{
		return writeProject(session.context().project);
	}

	inline QVariantMap record(std::initializer_list<std::pair<QString, QVariant>> fields)
	{
		QVariantMap map;
		for (const auto& field : fields)
			map.insert(field.first, field.second);
		return map;
	}

	inline CommandResult setParameters(ProjectSession& session, const QString& definition, const QVariantList& parameters)
	{
		return session.run(QStringLiteral("block.setParameters"), { { "definition", definition }, { "parameters", parameters } });
	}

	inline QStringList keysOf(const Definition& definition)
	{
		QStringList keys;
		for (const ParameterDecl& decl : definition.parameters)
			keys.append(decl.key);
		return keys;
	}

	// The findings of erc.run with `code`.
	inline std::vector<Diagnostic> findings(ProjectSession& session, const QString& code)
	{
		std::vector<Diagnostic> found;
		for (const Diagnostic& diagnostic : session.run(QStringLiteral("erc.run")).diagnostics)
			if (diagnostic.code == code)
				found.push_back(diagnostic);
		return found;
	}

	// The query.parameters entry with `key`; empty when there is none.
	inline QVariantMap entryOf(const QVariantList& entries, const QString& key)
	{
		for (const QVariant& entry : entries)
			if (entry.toMap().value(QStringLiteral("key")).toString() == key)
				return entry.toMap();
		return {};
	}

	// A new project with the block "Light" placed twice on the root (A1, A2). Returns the block id text.
	inline QString lightTwice(ProjectSession& session)
	{
		if (!session.run(QStringLiteral("file.new")).ok)
			return {};
		const QString light = session.run(QStringLiteral("block.new"), { { "name", "Light" } }).data.toString();
		if (light.isEmpty() || !session.run(QStringLiteral("edit.place"), { { "definition", light }, { "x", 10 }, { "y", 10 } }).ok
			|| !session.run(QStringLiteral("edit.place"), { { "definition", light }, { "x", 30 }, { "y", 10 } }).ok)
			return {};
		return light;
	}
}

class TST_blockParameters : public UnitTest::Test
{
	TEST_CLASS(TST_blockParameters)
public:
	TST_blockParameters()
		: Test("TST_blockParameters")
	{
		ADD_TEST(TST_blockParameters::declareSetValuesAndUndo);
		ADD_TEST(TST_blockParameters::editAndReorderInOneStep);
		ADD_TEST(TST_blockParameters::removedKeyLeavesOrphans);
		ADD_TEST(TST_blockParameters::badDeclarationsAreRefused);
		ADD_TEST(TST_blockParameters::queryParametersPreview);
		ADD_TEST(TST_blockParameters::queryParametersTwoLevels);
	}

private:
	// Declares two parameters in one step, sets values on two instances, and undo gives back each state byte for byte.
	TEST_FUNCTION(declareSetValuesAndUndo)
	{
		TEST_START;
		using namespace BlockParameterTestHelpers;

		ProjectSession session;
		const QString light = lightTwice(session);
		TEST_ASSERT(!light.isEmpty());
		const QByteArray undeclared = bytesOf(session);
		const int steps = session.undoStack().count();

		const CommandResult declared = setParameters(session, QStringLiteral("Light"),
			{ record({ { "key", "delay" }, { "type", "number" }, { "default", 2.0 }, { "unit", "s" }, { "label", "Delay" }, { "tunable", true }, { "min", 0.0 } }),
			  record({ { "key", "count" }, { "type", "integer" }, { "default", 3 } }) });
		TEST_ASSERT(declared.ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const Definition* block = session.context().project.definition(QUuid::fromString(light));
		TEST_ASSERT(block);
		TEST_COMPARE(keysOf(*block).join(' '), QString("delay count"));
		const ParameterDecl* delay = block->parameter(QStringLiteral("delay"));
		TEST_ASSERT(delay && delay->defaultValue == ParameterValue(2.0) && delay->unit == "s" && delay->tunable && delay->minimum == 0.0);
		TEST_ASSERT(localized(delay->label, "en") == "Delay" && delay->type == ParameterType::Number);
		TEST_ASSERT(block->parameter(QStringLiteral("count"))->type == ParameterType::Integer);
		const QByteArray declaredBytes = bytesOf(session);

		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A1" }, { "key", "delay" }, { "value", 5.0 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A2" }, { "key", "delay" }, { "value", "=4.7k/1000" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A2" }, { "key", "count" }, { "value", 7 } }).ok);
		const QByteArray valued = bytesOf(session);

		for (int i = 0; i < 3; ++i)
			TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == declaredBytes);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == undeclared);
		for (int i = 0; i < 4; ++i)
			TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == valued);
	}

	// Editing one field and reordering is one step; fields not given stay.
	TEST_FUNCTION(editAndReorderInOneStep)
	{
		TEST_START;
		using namespace BlockParameterTestHelpers;

		ProjectSession session;
		const QString light = lightTwice(session);
		TEST_ASSERT(setParameters(session, light,
			{ record({ { "key", "delay" }, { "default", 2.0 }, { "unit", "s" }, { "label", QVariantMap{ { "en", "Delay" }, { "de", "Verzoegerung" } } } }),
			  record({ { "key", "count" }, { "type", "integer" } }),
			  record({ { "key", "on" }, { "type", "boolean" }, { "exposure", "readOnly" } }) }).ok);
		const Definition* block = session.context().project.definition(QUuid::fromString(light));
		TEST_ASSERT(block->parameter(QStringLiteral("count"))->defaultValue == ParameterValue(0.0));
		TEST_ASSERT(block->parameter(QStringLiteral("on"))->defaultValue == ParameterValue(false));
		TEST_ASSERT(block->parameter(QStringLiteral("on"))->exposure == Exposure::ReadOnly);
		const QByteArray before = bytesOf(session);
		const int steps = session.undoStack().count();

		TEST_ASSERT(setParameters(session, light,
			{ record({ { "key", "on" } }), record({ { "key", "count" }, { "default", 4 } }), record({ { "key", "delay" }, { "min", 1.0 } }) }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		block = session.context().project.definition(QUuid::fromString(light));
		TEST_COMPARE(keysOf(*block).join(' '), QString("on count delay"));
		const ParameterDecl* delay = block->parameter(QStringLiteral("delay"));
		TEST_ASSERT(delay->unit == "s" && localized(delay->label, "de") == "Verzoegerung" && delay->defaultValue == ParameterValue(2.0) && delay->minimum == 1.0);
		TEST_ASSERT(block->parameter(QStringLiteral("count"))->defaultValue == ParameterValue(4.0));
		TEST_ASSERT(block->parameter(QStringLiteral("on"))->exposure == Exposure::ReadOnly);

		// null removes a bound
		TEST_ASSERT(setParameters(session, light, { record({ { "key", "on" } }), record({ { "key", "count" } }), record({ { "key", "delay" }, { "min", QVariant::fromValue(nullptr) } }) }).ok);
		TEST_ASSERT(!session.context().project.definition(QUuid::fromString(light))->parameter(QStringLiteral("delay"))->minimum);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
	}

	// A removed key keeps the instance values; the ERC reports each once, naming the instance and the key; undo clears it.
	TEST_FUNCTION(removedKeyLeavesOrphans)
	{
		TEST_START;
		using namespace BlockParameterTestHelpers;

		ProjectSession session;
		const QString light = lightTwice(session);
		TEST_ASSERT(setParameters(session, light, { record({ { "key", "delay" }, { "default", 2.0 } }), record({ { "key", "count" }, { "default", 1.0 } }) }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A1" }, { "key", "delay" }, { "value", 5.0 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A2" }, { "key", "delay" }, { "value", "=3+2" } }).ok);
		TEST_ASSERT(findings(session, QStringLiteral("erc.orphanedParameterValue")).empty());

		TEST_ASSERT(setParameters(session, light, { record({ { "key", "count" } }) }).ok);
		const Definition* root = session.context().project.definition(session.context().project.root);
		std::vector<const Instance*> instances;
		for (const Instance& instance : root->sheets().front().instances())
			instances.push_back(&instance);
		TEST_COMPARE(int(instances.size()), 2);
		TEST_ASSERT(instances[0]->parameters.at(QStringLiteral("delay")) == ParameterValue(5.0));
		TEST_ASSERT(instances[1]->parameters.at(QStringLiteral("delay")) == ParameterValue(Formula{ QStringLiteral("3+2") }));

		const std::vector<Diagnostic> orphans = findings(session, QStringLiteral("erc.orphanedParameterValue"));
		TEST_COMPARE(int(orphans.size()), 2);
		TEST_COMPARE(orphans[0].arguments.join(','), QString("A1,delay"));
		TEST_COMPARE(orphans[1].arguments.join(','), QString("A2,delay"));
		TEST_ASSERT(orphans[0].severity == Diagnostic::Severity::Warning && orphans[0].source == Diagnostic::Source::Erc);
		TEST_ASSERT(orphans[0].locations.size() == 1 && orphans[0].locations[0].definition == root->id()
					&& orphans[0].locations[0].element == instances[0]->id());
		TEST_ASSERT(session.run(QStringLiteral("erc.run")).data.toStringList().join('\n').contains("erc.orphanedParameterValue (A1, delay)"));

		// query.parameters flags the orphan after the declared ones.
		const QVariantList entries = session.run(QStringLiteral("query.parameters"), { { "instance", "A2" } }).data.toList();
		TEST_COMPARE(int(entries.size()), 2);
		TEST_COMPARE(entries[0].toMap().value("key").toString(), QString("count"));
		TEST_ASSERT(!entries[0].toMap().value("orphan").toBool());
		const QVariantMap orphan = entries[1].toMap();
		TEST_ASSERT(orphan.value("key") == "delay" && orphan.value("orphan").toBool() && orphan.value("value") == "=3+2" && orphan.value("source") == "instance");

		// sim.start keeps the warning in its findings and still runs.
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		const QStringList diagnostics = session.run(QStringLiteral("query.diagnostics")).data.toStringList();
		TEST_COMPARE(int(diagnostics.filter("erc.orphanedParameterValue").size()), 2);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);

		// Declaring the key again adopts the values.
		TEST_ASSERT(setParameters(session, light, { record({ { "key", "count" } }), record({ { "key", "delay" }, { "default", 1.0 } }) }).ok);
		TEST_ASSERT(findings(session, QStringLiteral("erc.orphanedParameterValue")).empty());
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(int(findings(session, QStringLiteral("erc.orphanedParameterValue")).size()), 2);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(findings(session, QStringLiteral("erc.orphanedParameterValue")).empty());
	}

	// Each rule refuses with its code and changes nothing.
	TEST_FUNCTION(badDeclarationsAreRefused)
	{
		TEST_START;
		using namespace BlockParameterTestHelpers;

		ProjectSession session;
		const QString light = lightTwice(session);
		TEST_ASSERT(setParameters(session, light, { record({ { "key", "delay" }, { "default", 2.0 } }) }).ok);
		const QByteArray before = bytesOf(session);
		const int steps = session.undoStack().count();

		const auto refusal = [&](const QVariantList& parameters) { return setParameters(session, light, parameters); };
		const auto one = [&](std::initializer_list<std::pair<QString, QVariant>> fields) { return refusal({ record(fields) }); };
		TEST_COMPARE(firstCode(one({ { "key", "" } })), QString("edit.badParameterKey"));
		TEST_COMPARE(firstCode(one({ { "key", "1st" } })), QString("edit.badParameterKey"));
		TEST_COMPARE(firstCode(one({ { "key", "on delay" } })), QString("edit.badParameterKey"));
		TEST_COMPARE(firstCode(one({ { "key", "a-b" } })), QString("edit.badParameterKey"));
		TEST_COMPARE(firstCode(refusal({ record({ { "key", "x" } }), record({ { "key", "x" } }) })), QString("edit.duplicateParameterKey"));
		const CommandResult unknownType = one({ { "key", "x" }, { "type", "float" } });
		TEST_COMPARE(firstCode(unknownType), QString("edit.unknownParameterType"));
		TEST_COMPARE(unknownType.diagnostics.front().arguments.join(','), QString("x,float"));
		TEST_COMPARE(firstCode(one({ { "key", "x" }, { "type", "boolean" }, { "default", 2.0 } })), QString("edit.badParameterValue"));
		TEST_COMPARE(firstCode(one({ { "key", "x" }, { "type", "integer" }, { "default", 2.5 } })), QString("edit.badParameterValue"));
		TEST_COMPARE(firstCode(one({ { "key", "x" }, { "type", "text" }, { "default", "=1+1" } })), QString("edit.badParameterValue"));
		TEST_COMPARE(firstCode(one({ { "key", "x" }, { "type", "number" }, { "default", "fast" } })), QString("edit.badParameterValue"));
		// An existing key changed to a type its default does not fit.
		TEST_COMPARE(firstCode(one({ { "key", "delay" }, { "type", "boolean" } })), QString("edit.badParameterValue"));
		const CommandResult badFormula = one({ { "key", "x" }, { "default", "=2*" } });
		TEST_COMPARE(firstCode(badFormula), QString("edit.badFormula"));
		TEST_COMPARE(badFormula.diagnostics.front().arguments.join(','), QString("x,=2*,4,"));
		TEST_COMPARE(firstCode(one({ { "key", "x" }, { "min", 5.0 }, { "max", 1.0 } })), QString("edit.badParameterRange"));
		TEST_COMPARE(firstCode(one({ { "key", "x" }, { "colour", "red" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(one({ { "key", "x" }, { "exposure", "secret" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(one({ { "key", "x" }, { "tunable", "yes" } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(one({ { "key", 3 } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(setParameters(session, QStringLiteral("No such"), {})), QString("edit.unknownDefinition"));

		// A part is not a block.
		ProjectSession latch;
		TEST_ASSERT(latch.run(QStringLiteral("file.open"), { { "path", ":/examples/latch.csim" } }).ok);
		QString part;
		for (const auto& entry : latch.context().project.definitions())
			if (entry.second.kind() == Definition::Kind::Part)
				part = entry.first.toString(QUuid::WithoutBraces);
		TEST_ASSERT(!part.isEmpty());
		TEST_COMPARE(firstCode(setParameters(latch, part, {})), QString("edit.notBlock"));

		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(bytesOf(session) == before);

		// An empty list removes every declaration.
		TEST_ASSERT(setParameters(session, light, {}).ok);
		TEST_ASSERT(session.context().project.definition(QUuid::fromString(light))->parameters.empty());
	}

	// Values, formula text, source and the preview resolved over the enclosing instance of the context path.
	TEST_FUNCTION(queryParametersPreview)
	{
		TEST_START;
		using namespace BlockParameterTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QString root = session.context().project.root.toString(QUuid::WithoutBraces);
		const QString inner = session.run(QStringLiteral("block.new"), { { "name", "Inner" } }).data.toString();
		const QString outer = session.run(QStringLiteral("block.new"), { { "name", "Outer" } }).data.toString();
		TEST_ASSERT(setParameters(session, inner,
			{ record({ { "key", "t" }, { "default", 1.0 } }), record({ { "key", "u" }, { "default", "=delay/2" } }),
			  record({ { "key", "w" }, { "default", "=nope+1" } }), record({ { "key", "mode" }, { "type", "choice" }, { "default", "fast" }, { "exposure", "hidden" } }) }).ok);
		TEST_ASSERT(setParameters(session, outer, { record({ { "key", "delay" }, { "default", 2.0 }, { "tunable", true } }) }).ok);
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", outer } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", inner }, { "x", 10 }, { "y", 10 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A1" }, { "key", "t" }, { "value", "=delay*2" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", root } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", outer }, { "x", 10 }, { "y", 10 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", outer }, { "x", 30 }, { "y", 10 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A1" }, { "key", "delay" }, { "value", 5.0 } }).ok);

		// Root level: A1 has its own literal, A2 the default.
		QVariantList entries = session.run(QStringLiteral("query.parameters"), { { "instance", "A1" } }).data.toList();
		TEST_COMPARE(int(entries.size()), 1);
		QVariantMap delay = entries[0].toMap();
		TEST_ASSERT(delay.value("type") == "number" && delay.value("tunable").toBool() && delay.value("exposure") == "editable");
		TEST_ASSERT(delay.value("value").toDouble() == 5.0 && delay.value("source") == "instance" && delay.value("resolved").toDouble() == 5.0);
		TEST_ASSERT(!delay.contains("error") && !delay.value("orphan").toBool());
		delay = session.run(QStringLiteral("query.parameters"), { { "instance", "A2" } }).data.toList().value(0).toMap();
		TEST_ASSERT(delay.value("value").toDouble() == 2.0 && delay.value("source") == "default");

		// Inside A1 (delay 5) and inside A2 (delay 2).
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A1" } }).ok);
		entries = session.run(QStringLiteral("query.parameters"), { { "instance", "A1" } }).data.toList();
		TEST_COMPARE(int(entries.size()), 4);
		QVariantMap t = entryOf(entries, "t");
		TEST_ASSERT(t.value("value") == "=delay*2" && t.value("source") == "instance" && t.value("resolved").toDouble() == 10.0);
		QVariantMap u = entryOf(entries, "u");
		TEST_ASSERT(u.value("value") == "=delay/2" && u.value("source") == "default" && u.value("resolved").toDouble() == 2.5);
		const QVariantMap w = entryOf(entries, "w");
		TEST_ASSERT(w.value("resolved").isNull() && w.value("error") == "unknownName at 2: nope");
		const QVariantMap mode = entryOf(entries, "mode");
		TEST_ASSERT(mode.value("type") == "choice" && mode.value("exposure") == "hidden" && mode.value("resolved") == "fast");

		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A2" } }).ok);
		entries = session.run(QStringLiteral("query.parameters"), { { "instance", "A1" } }).data.toList();
		TEST_ASSERT(entryOf(entries, "t").value("resolved").toDouble() == 4.0);

		// Without an instance path, the block's defaults; the selection is the default instance.
		const Definition* outerBlock = session.context().project.definition(QUuid::fromString(outer));
		session.setLocation(outerBlock->id(), outerBlock->sheets().front().id());
		session.setSelection({ outerBlock->sheets().front().instances().front().id() });
		entries = session.run(QStringLiteral("query.parameters")).data.toList();
		TEST_ASSERT(entryOf(entries, "t").value("resolved").toDouble() == 4.0);

		TEST_COMPARE(firstCode(session.run(QStringLiteral("query.parameters"), { { "instance", "Z9" } })), QString("command.badArgument"));
	}

	// Formulas resolve through every level (T-080): Inner's t = m + 1 reads Mid's m = delay * 3, which reads Outer's delay.
	TEST_FUNCTION(queryParametersTwoLevels)
	{
		TEST_START;
		using namespace BlockParameterTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QString root = session.context().project.root.toString(QUuid::WithoutBraces);
		const QString inner = session.run(QStringLiteral("block.new"), { { "name", "Inner" } }).data.toString();
		const QString mid = session.run(QStringLiteral("block.new"), { { "name", "Mid" } }).data.toString();
		const QString outer = session.run(QStringLiteral("block.new"), { { "name", "Outer" } }).data.toString();
		TEST_ASSERT(setParameters(session, inner, { record({ { "key", "t" }, { "default", "=m+1" } }), record({ { "key", "n" }, { "type", "integer" }, { "default", "=m/2" } }) }).ok);
		TEST_ASSERT(setParameters(session, mid, { record({ { "key", "m" }, { "default", 0.0 } }) }).ok);
		TEST_ASSERT(setParameters(session, outer, { record({ { "key", "delay" }, { "default", 2.0 } }) }).ok);
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", mid } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", inner }, { "x", 10 }, { "y", 10 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", outer } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", mid }, { "x", 10 }, { "y", 10 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A1" }, { "key", "m" }, { "value", "=delay*3" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", root } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", outer }, { "x", 10 }, { "y", 10 } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "A1" }, { "key", "delay" }, { "value", 5.0 } }).ok);

		// Inside A1 (Outer, delay 5): Mid's m = 15.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A1" } }).ok);
		TEST_ASSERT(entryOf(session.run(QStringLiteral("query.parameters"), { { "instance", "A1" } }).data.toList(), "m").value("resolved").toDouble() == 15.0);

		// Inside A1/A1 (Mid): Inner's t = 16; n = 7.5 is no whole number.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "path", "A1/A1" } }).ok);
		const QVariantList entries = session.run(QStringLiteral("query.parameters"), { { "instance", "A1" } }).data.toList();
		const QVariantMap t = entryOf(entries, "t");
		TEST_ASSERT_M(t.value("resolved").toDouble() == 16.0 && !t.contains("error"), t.value("error").toString().toStdString());
		const QVariantMap n = entryOf(entries, "n");
		TEST_ASSERT_M(n.value("resolved").isNull() && n.value("error") == "notInteger: 7.5", n.value("error").toString().toStdString());
	}
};

TEST_INSTANTIATE(TST_blockParameters);
