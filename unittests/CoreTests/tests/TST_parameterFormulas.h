// @file TST_parameterFormulas.h
// @brief Tests of parameter formulas in the model, the file and edit.setParameter (T-071): the golden form of a
// formula value and of a block's parameter declarations (type, tunable), read refusals, and edit.setParameter with
// "=expr" (accepted, refused with edit.badFormula and its position, unknown names allowed, one undo step).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_file.h"
#include "tests/TST_library.h"
#include "tests/TST_model.h"

namespace ParameterFormulaTestHelpers
{
	using namespace CircuitSimulator;

	const QUuid kRootId("00000000-0000-0000-0000-000000000001");
	const QUuid kStageId("00000000-0000-0000-0000-000000000003");

	// A root block with one instance of the block "Stage", which declares three parameters: `delay` (number, tunable,
	// explicit type, a range), `base` (a formula default) and `count` (integer). The instance sets delay by a formula.
	inline Project formulaProject()
	{
		Project project;
		Definition stage(Definition::Kind::Block, kStageId);
		stage.name = { { "en", "Stage" } };
		ParameterDecl delay;
		delay.key = QStringLiteral("delay");
		delay.defaultValue = 2.0;
		delay.label = { { "en", "Delay" }, { "de", "Verzoegerung" } };
		delay.unit = QStringLiteral("s");
		delay.minimum = 0.0;
		delay.type = ParameterType::Number;
		delay.tunable = true;
		ParameterDecl base;
		base.key = QStringLiteral("base");
		base.defaultValue = Formula{ QStringLiteral("4,7k / 2") };
		ParameterDecl count;
		count.key = QStringLiteral("count");
		count.defaultValue = 3.0;
		count.type = ParameterType::Integer;
		stage.parameters = { delay, base, count };
		stage.addSheet(QStringLiteral("Inner"));
		project.addDefinition(stage);

		Definition root(Definition::Kind::Block, kRootId);
		root.name = { { "en", "Main" } };
		const Id sheet = root.addSheet(QStringLiteral("Main"));
		Instance instance = ModelTestHelpers::instanceOf(kStageId, 4, 6);
		instance.parameters[QStringLiteral("delay")] = Formula{ QStringLiteral("base*2 + 1") };
		instance.parameters[QStringLiteral("count")] = 5.0;
		root.addInstance(sheet, instance);
		project.addDefinition(root);
		project.root = root.id();
		return project;
	}

	// The written form of formulaProject(). "writtenBy" is replaced by the running version before comparing.
	inline QByteArray formulaGolden()
	{
		static const char text[] = R"GOLDEN({
    "definitions": [
        {
            "actions": [
            ],
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "devices": [
            ],
            "id": "00000000-0000-0000-0000-000000000001",
            "kind": "block",
            "name": {
                "en": "Main"
            },
            "nextId": 3,
            "parameters": [
            ],
            "sheets": [
                {
                    "id": 1,
                    "instances": [
                        {
                            "actions": {
                            },
                            "definition": "00000000-0000-0000-0000-000000000003",
                            "device": 0,
                            "id": 2,
                            "mirrored": false,
                            "parameters": {
                                "count": 5,
                                "delay": {
                                    "formula": "base*2 + 1"
                                }
                            },
                            "rotation": 0,
                            "terminals": {
                            },
                            "x": 4,
                            "y": 6
                        }
                    ],
                    "name": "Main",
                    "wires": [
                    ]
                }
            ],
            "tagLetter": ""
        },
        {
            "actions": [
            ],
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "devices": [
            ],
            "id": "00000000-0000-0000-0000-000000000003",
            "kind": "block",
            "name": {
                "en": "Stage"
            },
            "nextId": 2,
            "parameters": [
                {
                    "choices": [
                    ],
                    "default": 2,
                    "exposure": "editable",
                    "key": "delay",
                    "label": {
                        "de": "Verzoegerung",
                        "en": "Delay"
                    },
                    "min": 0,
                    "tunable": true,
                    "type": "number",
                    "unit": "s"
                },
                {
                    "choices": [
                    ],
                    "default": {
                        "formula": "4,7k / 2"
                    },
                    "exposure": "editable",
                    "key": "base",
                    "label": {
                    },
                    "unit": ""
                },
                {
                    "choices": [
                    ],
                    "default": 3,
                    "exposure": "editable",
                    "key": "count",
                    "label": {
                    },
                    "type": "integer",
                    "unit": ""
                }
            ],
            "sheets": [
                {
                    "id": 1,
                    "instances": [
                    ],
                    "name": "Inner",
                    "wires": [
                    ]
                }
            ],
            "tagLetter": ""
        }
    ],
    "format": "CircuitSimulator",
    "formatVersion": 1,
    "root": "00000000-0000-0000-0000-000000000001",
    "writtenBy": "0.0.0"
}
)GOLDEN";
		return QByteArray(text);
	}

	// The lamp of the latch example: an instance whose part declares the editable number `ratedVoltage`.
	inline Id lampOf(const Project& project)
	{
		for (const Sheet& sheet : project.definition(project.root)->sheets())
			for (const Instance& instance : sheet.instances())
				if (const Definition* part = project.definition(instance.definition); part && part->parameter(QStringLiteral("ratedVoltage")))
					return instance.id();
		return 0;
	}
}

class TST_parameterFormulas : public UnitTest::Test
{
	TEST_CLASS(TST_parameterFormulas)
public:
	TST_parameterFormulas()
		: Test("TST_parameterFormulas")
	{
		ADD_TEST(TST_parameterFormulas::formulaGoldenRoundTrip);
		ADD_TEST(TST_parameterFormulas::formulaReadRefusals);
		ADD_TEST(TST_parameterFormulas::setParameterFormula);
		ADD_TEST(TST_parameterFormulas::parameterTypes);
	}

private:
	// A formula value and a block's parameter declarations: the written form is the golden text (formula as
	// { "formula": text }, type only when set, tunable only when true), and reading it gives the same project and the
	// same bytes again. Files without them write neither key.
	TEST_FUNCTION(formulaGoldenRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ParameterFormulaTestHelpers;
		using namespace FileTestHelpers;

		const Project built = formulaProject();
		const QByteArray expected = withCurrentVersion(formulaGolden());
		const QByteArray written = writeProject(built);
		TEST_ASSERT_M(written == expected, firstDifference(written, expected) + "\n--- written ---\n" + written.toStdString());
		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, read, error), error.code.toStdString() + " " + error.arguments.join(' ').toStdString());
		TEST_ASSERT(read.definition(kRootId) && *read.definition(kRootId) == *built.definition(kRootId));
		TEST_ASSERT(read.definition(kStageId) && *read.definition(kStageId) == *built.definition(kStageId));
		TEST_ASSERT(writeProject(read) == expected);

		const Definition& stage = *read.definition(kStageId);
		TEST_ASSERT(stage.parameter("delay")->tunable && stage.parameter("delay")->type == ParameterType::Number);
		TEST_ASSERT(!stage.parameter("base")->type && parameterType(*stage.parameter("base")) == ParameterType::Number);
		TEST_ASSERT(stage.parameter("base")->defaultValue == ParameterValue(Formula{ "4,7k / 2" }));
		TEST_ASSERT(parameterType(*stage.parameter("count")) == ParameterType::Integer);
		const Instance& instance = read.definition(kRootId)->sheets().front().instances().front();
		TEST_ASSERT(instance.parameters.at("delay") == ParameterValue(Formula{ "base*2 + 1" }));

		// Defaults write nothing.
		const QByteArray plain = writeProject(sampleProject());
		TEST_ASSERT(!plain.contains("\"tunable\"") && !plain.contains("\"type\"") && !plain.contains("\"formula\""));
	}

	// A formula must be { "formula": <string> }; an unknown type is unsupported; a formula as a choice value is
	// unsupported. A formula that does not parse is kept (compile reports it, T-072).
	TEST_FUNCTION(formulaReadRefusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ParameterFormulaTestHelpers;
		using namespace FileTestHelpers;

		const QString text = QString::fromUtf8(formulaGolden());
		std::string problems;
		auto expect = [&](const QString& from, const QString& to, const QString& code, const QString& position)
		{
			if (!text.contains(from))
				problems += "\n  golden lacks " + from.toStdString();
			const Diagnostic d = refusal(QString(text).replace(from, to).toUtf8());
			if (d.code != code || d.arguments.value(0) != position)
				problems += "\n  " + to.toStdString() + ": got " + (d.code + " " + d.arguments.join(' ')).toStdString();
		};
		expect("\"formula\": \"base*2 + 1\"", "\"formula\": 5", "file.invalid", "/definitions/0/sheets/0/instances/0/parameters/delay/formula");
		expect("\"formula\": \"base*2 + 1\"", "\"text\": \"base*2 + 1\"", "file.invalid", "/definitions/0/sheets/0/instances/0/parameters/delay/formula");
		expect("\"type\": \"integer\"", "\"type\": \"matrix\"", "file.unsupported", "/definitions/1/parameters/2/type");
		expect("\"tunable\": true", "\"tunable\": 1", "file.invalid", "/definitions/1/parameters/0/tunable");
		expect("\"choices\": [\n                    ],\n                    \"default\": 3,",
			   "\"choices\": [ { \"value\": { \"formula\": \"1+1\" } } ],\n                    \"default\": 3,", "file.unsupported",
			   "/definitions/1/parameters/2/choices/0/value");
		TEST_ASSERT_M(problems.empty(), "wrong refusal:" + problems);

		Project project;
		Diagnostic error;
		TEST_ASSERT(readProject(QString(text).replace("base*2 + 1", "base*(").toUtf8(), project, error));
		TEST_ASSERT(project.definition(kRootId)->sheets().front().instances().front().parameters.at("delay") == ParameterValue(Formula{ "base*(" }));
	}

	// edit.setParameter takes "=expr" as a formula. A bad formula is refused with edit.badFormula (key, entry,
	// 1-based character in the entry, offending token) and leaves the document and the undo stack alone; an unknown
	// name is no edit-time error. A formula on a text parameter is a bad value. Undo takes one step back.
	TEST_FUNCTION(setParameterFormula)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;
		using namespace ParameterFormulaTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kLatchPath } }).ok);
		const Project& project = session.context().project;
		const Id lamp = lampOf(project);
		TEST_ASSERT(lamp != 0);
		const qulonglong lampArg = lamp;
		const auto valueOf = [&]() -> std::optional<ParameterValue>
		{
			const Instance* instance = project.definition(project.root)->instance(lamp);
			const auto it = instance->parameters.find(QStringLiteral("ratedVoltage"));
			return it == instance->parameters.end() ? std::nullopt : std::optional<ParameterValue>(it->second);
		};
		const std::optional<ParameterValue> original = valueOf();

		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", lampArg }, { "key", "ratedVoltage" }, { "value", "=4.7k*2" } }).ok);
		TEST_ASSERT(valueOf() == ParameterValue(Formula{ "4.7k*2" }));
		const int steps = session.undoStack().count();
		const QByteArray before = writeProject(project);

		const CommandResult bad = session.run(QStringLiteral("edit.setParameter"), { { "instance", lampArg }, { "key", "ratedVoltage" }, { "value", "=4.7k*" } });
		TEST_COMPARE(firstCode(bad), QString("edit.badFormula"));
		TEST_ASSERT_M(!bad.diagnostics.empty() && bad.diagnostics.front().arguments == QStringList({ "ratedVoltage", "=4.7k*", "7", "" }),
					  bad.diagnostics.empty() ? std::string() : bad.diagnostics.front().arguments.join('|').toStdString());
		const CommandResult token = session.run(QStringLiteral("edit.setParameter"), { { "instance", lampArg }, { "key", "ratedVoltage" }, { "value", "=2ms" } });
		TEST_ASSERT(!token.diagnostics.empty() && token.diagnostics.front().arguments == QStringList({ "ratedVoltage", "=2ms", "3", "ms" }));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setParameter"), { { "instance", lampArg }, { "key", "ratedVoltage" }, { "value", "=" } })),
					 QString("edit.badFormula"));
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(writeProject(project) == before);

		// Unknown names are resolved per instance when compiling, not here.
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", lampArg }, { "key", "ratedVoltage" }, { "value", "=preset * 2" } }).ok);
		TEST_ASSERT(valueOf() == ParameterValue(Formula{ "preset * 2" }));
		TEST_COMPARE(session.undoStack().count(), steps + 1);

		// One undo step each.
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(valueOf() == ParameterValue(Formula{ "4.7k*2" }));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(valueOf() == original);

		// A literal still works, and a formula on a non-number parameter is a bad value.
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", lampArg }, { "key", "ratedVoltage" }, { "value", 230.0 } }).ok);
		TEST_ASSERT(valueOf() == ParameterValue(230.0));
		for (const ParameterDecl& decl : project.definition(project.definition(project.root)->instance(lamp)->definition)->parameters)
			if (decl.exposure == Exposure::Editable && !std::holds_alternative<double>(decl.defaultValue))
				TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setParameter"), { { "instance", lampArg }, { "key", decl.key }, { "value", "=1+1" } })),
							 QString("edit.badParameterValue"));
	}

	// The edit checks a literal against the parameter type: an integer takes whole numbers only, a formula default
	// takes numbers and formulas, a text parameter no formula.
	TEST_FUNCTION(parameterTypes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ParameterFormulaTestHelpers;

		Project project = formulaProject();
		Definition& stage = *project.definition(kStageId);
		ParameterDecl label;
		label.key = QStringLiteral("label");
		label.defaultValue = QStringLiteral("X");
		stage.parameters.push_back(label);
		const Id instance = project.definition(kRootId)->sheets().front().instances().front().id();

		auto trySet = [&](const QString& key, const ParameterValue& value) -> QString
		{
			Transaction transaction(project, QStringLiteral("test"));
			const bool ok = setParameter(transaction, kRootId, instance, key, value);
			return ok ? QString() : transaction.refusal() ? transaction.refusal()->code : QStringLiteral("no reason");
		};
		TEST_COMPARE(trySet("count", 4.0), QString());
		TEST_COMPARE(trySet("count", 4.5), QString("edit.badParameterValue"));
		TEST_COMPARE(trySet("count", Formula{ "1+1" }), QString());
		TEST_COMPARE(trySet("base", 10.0), QString());
		TEST_COMPARE(trySet("base", Formula{ "delay*3" }), QString());
		TEST_COMPARE(trySet("base", QStringLiteral("ten")), QString("edit.badParameterValue"));
		TEST_COMPARE(trySet("label", QStringLiteral("Y")), QString());
		TEST_COMPARE(trySet("label", Formula{ "1" }), QString("edit.badParameterValue"));
		TEST_COMPARE(trySet("delay", Formula{ "(1" }), QString("edit.badFormula"));
		TEST_COMPARE(trySet("delay", true), QString("edit.badParameterValue"));
	}
};

TEST_INSTANTIATE(TST_parameterFormulas);
