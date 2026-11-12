// @file TST_file.h
// @brief Tests of the file module: golden file, placeholders, refused files, atomic save with backup.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace FileTestHelpers
{
	using namespace CircuitSimulator;

	const QUuid kRoot("9a1e0000-0000-4000-8000-000000000001");
	const QUuid kPushbutton("c44b0000-0000-4000-8000-000000000002");
	const QUuid kLamp("1a300000-0000-4000-8000-000000000003");
	const QUuid kUnknownBehaviour("e7e70000-0000-4000-8000-000000000004");
	const QUuid kMissing("dead0000-0000-4000-8000-000000000005");	// referenced, not in the file

	// Everything the model holds today, including both placeholders: a part with a behaviour this app
	// does not have and an instance of a definition that is not in the file.
	inline Project sampleProject()
	{
		Project project;
		project.root = kRoot;

		Definition pushbutton(Definition::Kind::Part, kPushbutton);
		pushbutton.name = { { "en", "Pushbutton NO" }, { "de", "Taster Schliesser" } };
		pushbutton.behaviour = "Contact";
		pushbutton.drives = "switchManual";
		pushbutton.tagLetter = "S";
		pushbutton.parameters = { { "normallyOpen", true, Exposure::ReadOnly } };
		pushbutton.actions = { { "switch", { { ActionSource::Kind::Device, {}, ActionSource::Mode::Hold } }, false, Exposure::Hidden },
							   { "switchManual", { { ActionSource::Kind::Mouse, {}, ActionSource::Mode::Hold } }, false, Exposure::Editable,
								 { { "en", "Operate by hand" }, { "de", "Von Hand betaetigen" } } } };
		pushbutton.addPin({ {}, "1", QPoint(0, -2), {} });
		pushbutton.addPin({ {}, "2", QPoint(0, 2), {} });
		project.addDefinition(pushbutton);

		Definition lamp(Definition::Kind::Part, kLamp);
		lamp.name = { { "en", "Lamp" } };
		lamp.behaviour = "Load";
		lamp.tagLetter = "H";
		lamp.category = "loads";
		lamp.categoryName = { { "en", "Loads" }, { "de", "Verbraucher" } };
		lamp.description = { { "en", "Indicator lamp." } };
		lamp.parameters = { { "ratedVoltage", 24.0, Exposure::Editable, { { "en", "Rated voltage" }, { "de", "Bemessungsspannung" } }, "V", 0.1,
							  1000.0, { { 12.0, {} }, { 24.0, {} } } },
							{ "power", 1.5, Exposure::Editable, {}, "W", 0.0 },
							{ "colour", QString("green"), Exposure::Hidden, {}, {}, std::nullopt, std::nullopt,
							  { { QString("green"), { { "en", "Green" }, { "de", "Gruen" } } }, { QString("red"), {} } } } };
		lamp.addPin({ {}, "1", QPoint(0, -2), "X1" });
		lamp.addPin({ {}, "2", QPoint(0, 2), "X2" });
		project.addDefinition(lamp);

		Definition valve(Definition::Kind::Part, kUnknownBehaviour);
		valve.name = { { "en", "Valve 5/2" } };
		valve.behaviour = "Valve52";
		valve.actions = { { "shift", {}, true, Exposure::Editable } };
		valve.addPin({ {}, "P", QPoint(-1, 2), "1" });
		project.addDefinition(valve);

		Definition root(Definition::Kind::Block, kRoot);
		root.name = { { "en", "Main" } };
		const Id control = root.addSheet("Control");
		const Id s1 = root.addDevice("S1");
		const Id h1 = root.addDevice("H1");

		Instance button;
		button.definition = kPushbutton;
		button.position = QPoint(10, 8);
		button.actions["switchManual"] = { { ActionSource::Kind::Key, "F5", ActionSource::Mode::Hold },
										   { ActionSource::Kind::Mouse, {}, ActionSource::Mode::Toggle } };
		root.setDevice(root.addInstance(control, button), s1);

		Instance light;
		light.definition = kLamp;
		light.position = QPoint(10, 14);
		light.rotation = 90;
		light.mirrored = true;
		light.parameters["ratedVoltage"] = 230.0;
		light.restoreTerminalOverrides({ { 1, "X1a" } });
		root.setDevice(root.addInstance(control, light), h1);

		Instance placeholder;
		placeholder.definition = kMissing;
		placeholder.position = QPoint(-20, 8);
		placeholder.rotation = 270;
		placeholder.parameters = { { "stroke", 0.25 }, { "label", QString("Y1") }, { "spring", false } };
		placeholder.actions["open"] = { { ActionSource::Kind::Device, {}, ActionSource::Mode::Hold } };
		placeholder.restoreTerminalOverrides({ { 2, "P" }, { 10, "R" } });
		root.setDevice(root.addInstance(control, placeholder), s1);

		Instance valveInstance;
		valveInstance.definition = kUnknownBehaviour;
		valveInstance.position = QPoint(30, 8);
		root.addInstance(control, valveInstance);

		root.addWire(control, { {}, { QPoint(10, 10), QPoint(10, 14), QPoint(16, 14) } });
		root.addWire(control, { {}, { QPoint(-4, 0), QPoint(4, 0) } });
		root.addSheet("Power");
		root.setNextId(20);	// the counter is saved, not derived from the highest id
		project.addDefinition(root);
		return project;
	}

	// The written form of sampleProject(). "writtenBy" is replaced by the running version before comparing.
	inline QByteArray golden()
	{
		static const char text[] = R"GOLDEN({
    "definitions": [
        {
            "actions": [
            ],
            "behaviour": "Load",
            "category": "loads",
            "categoryName": {
                "de": "Verbraucher",
                "en": "Loads"
            },
            "description": {
                "en": "Indicator lamp."
            },
            "drives": "",
            "id": "1a300000-0000-4000-8000-000000000003",
            "kind": "part",
            "name": {
                "en": "Lamp"
            },
            "nextId": 3,
            "parameters": [
                {
                    "choices": [
                        {
                            "label": {
                            },
                            "value": 12
                        },
                        {
                            "label": {
                            },
                            "value": 24
                        }
                    ],
                    "default": 24,
                    "exposure": "editable",
                    "key": "ratedVoltage",
                    "label": {
                        "de": "Bemessungsspannung",
                        "en": "Rated voltage"
                    },
                    "max": 1000,
                    "min": 0.1,
                    "unit": "V"
                },
                {
                    "choices": [
                    ],
                    "default": 1.5,
                    "exposure": "editable",
                    "key": "power",
                    "label": {
                    },
                    "min": 0,
                    "unit": "W"
                },
                {
                    "choices": [
                        {
                            "label": {
                                "de": "Gruen",
                                "en": "Green"
                            },
                            "value": "green"
                        },
                        {
                            "label": {
                            },
                            "value": "red"
                        }
                    ],
                    "default": "green",
                    "exposure": "hidden",
                    "key": "colour",
                    "label": {
                    },
                    "unit": ""
                }
            ],
            "pins": [
                {
                    "designation": "X1",
                    "id": 1,
                    "name": "1",
                    "x": 0,
                    "y": -2
                },
                {
                    "designation": "X2",
                    "id": 2,
                    "name": "2",
                    "x": 0,
                    "y": 2
                }
            ],
            "tagLetter": "H"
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
                {
                    "id": 2,
                    "tag": "S1"
                },
                {
                    "id": 3,
                    "tag": "H1"
                }
            ],
            "id": "9a1e0000-0000-4000-8000-000000000001",
            "kind": "block",
            "name": {
                "en": "Main"
            },
            "nextId": 20,
            "parameters": [
            ],
            "sheets": [
                {
                    "id": 1,
                    "instances": [
                        {
                            "actions": {
                                "switchManual": [
                                    {
                                        "key": "F5",
                                        "kind": "key",
                                        "mode": "hold"
                                    },
                                    {
                                        "kind": "mouse",
                                        "mode": "toggle"
                                    }
                                ]
                            },
                            "definition": "c44b0000-0000-4000-8000-000000000002",
                            "device": 2,
                            "id": 4,
                            "mirrored": false,
                            "parameters": {
                            },
                            "rotation": 0,
                            "terminals": {
                            },
                            "x": 10,
                            "y": 8
                        },
                        {
                            "actions": {
                            },
                            "definition": "1a300000-0000-4000-8000-000000000003",
                            "device": 3,
                            "id": 5,
                            "mirrored": true,
                            "parameters": {
                                "ratedVoltage": 230
                            },
                            "rotation": 90,
                            "terminals": {
                                "1": "X1a"
                            },
                            "x": 10,
                            "y": 14
                        },
                        {
                            "actions": {
                                "open": [
                                    {
                                        "kind": "device"
                                    }
                                ]
                            },
                            "definition": "dead0000-0000-4000-8000-000000000005",
                            "device": 2,
                            "id": 6,
                            "mirrored": false,
                            "parameters": {
                                "label": "Y1",
                                "spring": false,
                                "stroke": 0.25
                            },
                            "rotation": 270,
                            "terminals": {
                                "10": "R",
                                "2": "P"
                            },
                            "x": -20,
                            "y": 8
                        },
                        {
                            "actions": {
                            },
                            "definition": "e7e70000-0000-4000-8000-000000000004",
                            "device": 0,
                            "id": 7,
                            "mirrored": false,
                            "parameters": {
                            },
                            "rotation": 0,
                            "terminals": {
                            },
                            "x": 30,
                            "y": 8
                        }
                    ],
                    "name": "Control",
                    "wires": [
                        {
                            "id": 8,
                            "points": "10,10 10,14 16,14"
                        },
                        {
                            "id": 9,
                            "points": "-4,0 4,0"
                        }
                    ]
                },
                {
                    "id": 10,
                    "instances": [
                    ],
                    "name": "Power",
                    "wires": [
                    ]
                }
            ],
            "tagLetter": ""
        },
        {
            "actions": [
                {
                    "default": [
                        {
                            "kind": "device"
                        }
                    ],
                    "exposure": "hidden",
                    "key": "switch",
                    "label": {
                    },
                    "required": false
                },
                {
                    "default": [
                        {
                            "kind": "mouse",
                            "mode": "hold"
                        }
                    ],
                    "exposure": "editable",
                    "key": "switchManual",
                    "label": {
                        "de": "Von Hand betaetigen",
                        "en": "Operate by hand"
                    },
                    "required": false
                }
            ],
            "behaviour": "Contact",
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "drives": "switchManual",
            "id": "c44b0000-0000-4000-8000-000000000002",
            "kind": "part",
            "name": {
                "de": "Taster Schliesser",
                "en": "Pushbutton NO"
            },
            "nextId": 3,
            "parameters": [
                {
                    "choices": [
                    ],
                    "default": true,
                    "exposure": "readOnly",
                    "key": "normallyOpen",
                    "label": {
                    },
                    "unit": ""
                }
            ],
            "pins": [
                {
                    "designation": "",
                    "id": 1,
                    "name": "1",
                    "x": 0,
                    "y": -2
                },
                {
                    "designation": "",
                    "id": 2,
                    "name": "2",
                    "x": 0,
                    "y": 2
                }
            ],
            "tagLetter": "S"
        },
        {
            "actions": [
                {
                    "default": [
                    ],
                    "exposure": "editable",
                    "key": "shift",
                    "label": {
                    },
                    "required": true
                }
            ],
            "behaviour": "Valve52",
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "drives": "",
            "id": "e7e70000-0000-4000-8000-000000000004",
            "kind": "part",
            "name": {
                "en": "Valve 5/2"
            },
            "nextId": 2,
            "parameters": [
            ],
            "pins": [
                {
                    "designation": "1",
                    "id": 1,
                    "name": "P",
                    "x": -1,
                    "y": 2
                }
            ],
            "tagLetter": ""
        }
    ],
    "format": "CircuitSimulator",
    "formatVersion": 1,
    "root": "9a1e0000-0000-4000-8000-000000000001",
    "writtenBy": "0.0.0"
}
)GOLDEN";
		return QByteArray(text);
	}

	inline QByteArray withCurrentVersion(QByteArray json)
	{
		const LibraryInfo::Version& v = LibraryInfo::version;
		const QString writtenBy = QString("\"writtenBy\": \"%1.%2.%3\"").arg(v.major).arg(v.minor).arg(v.patch);
		return QString::fromUtf8(json).replace(QRegularExpression("\"writtenBy\": \"[^\"]*\""), writtenBy).toUtf8();
	}

	// Reads `json`, which must be refused; returns the diagnostic.
	inline Diagnostic refusal(const QByteArray& json)
	{
		Project project;
		Diagnostic error;
		if (readProject(json, project, error))
			error.code = "not refused";
		return error;
	}

	inline std::string firstDifference(const QByteArray& a, const QByteArray& b)
	{
		qsizetype k = 0;
		while (k < a.size() && k < b.size() && a[k] == b[k])
			++k;
		return "differs at byte " + std::to_string(k) + ":\n" + a.mid(k, 80).toStdString() + "\n--- expected ---\n" + b.mid(k, 80).toStdString();
	}
}

class TST_file : public UnitTest::Test
{
	TEST_CLASS(TST_file)
public:
	TST_file()
		: Test("TST_file")
	{
		ADD_TEST(TST_file::writerMatchesGolden);
		ADD_TEST(TST_file::loadSaveIsByteIdentical);
		ADD_TEST(TST_file::placeholdersSurvive);
		ADD_TEST(TST_file::refusedFilesNamePosition);
		ADD_TEST(TST_file::atomicSaveWithBackup);
	}

private:
	TEST_FUNCTION(writerMatchesGolden)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		const QByteArray written = writeProject(sampleProject());
		const QByteArray expected = withCurrentVersion(golden());
		TEST_ASSERT_M(written == expected, firstDifference(written, expected));
	}

	TEST_FUNCTION(loadSaveIsByteIdentical)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		const QByteArray expected = withCurrentVersion(golden());
		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, project, error), (error.code + " " + error.arguments.join(' ')).toStdString());
		const QByteArray written = writeProject(project);
		TEST_ASSERT_M(written == expected, firstDifference(written, expected));
	}

	TEST_FUNCTION(placeholdersSurvive)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(readProject(golden(), project, error));

		// The unknown behaviour is kept as its key; the part keeps pins and actions.
		const Definition* valve = project.definition(kUnknownBehaviour);
		TEST_ASSERT(valve != nullptr);
		TEST_ASSERT(valve->behaviour == "Valve52");
		TEST_COMPARE(valve->pins().size(), std::size_t(1));
		TEST_ASSERT(valve->actions.at(0).required);

		// The instance of the missing definition keeps everything, including device and terminal overrides.
		TEST_ASSERT(project.definition(kMissing) == nullptr);
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root != nullptr);
		const Instance* placeholder = root->instance(6);
		TEST_ASSERT(placeholder != nullptr);
		TEST_ASSERT(placeholder->definition == kMissing);
		TEST_ASSERT(placeholder->position == QPoint(-20, 8));
		TEST_COMPARE(placeholder->device(), Id(2));
		TEST_ASSERT(std::get<double>(placeholder->parameters.at("stroke")) == 0.25);
		TEST_ASSERT(std::get<QString>(placeholder->parameters.at("label")) == "Y1");
		TEST_ASSERT(!std::get<bool>(placeholder->parameters.at("spring")));
		TEST_ASSERT(placeholder->actions.at("open").at(0).kind == ActionSource::Kind::Device);
		TEST_ASSERT(placeholder->terminalOverrides().at(10) == "R");
		TEST_COMPARE(root->nextId(), Id(20));
	}

	TEST_FUNCTION(refusedFilesNamePosition)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		const QString valid = QString::fromUtf8(golden());

		// Broken JSON: line and column of the parser error.
		Diagnostic error = refusal("{\n  \"format\": \"CircuitSimulator\",\n  \"formatVersion\" 1\n}");
		TEST_ASSERT(error.code == "file.notJson");
		TEST_ASSERT(error.source == Diagnostic::Source::File);
		TEST_ASSERT(error.severity == Diagnostic::Severity::Error);
		TEST_ASSERT_M(error.arguments.value(0).startsWith("3:"), error.arguments.join(' ').toStdString());

		// Wrong format name; also a JSON document that is no object.
		error = refusal(QString(valid).replace("\"CircuitSimulator\"", "\"SomethingElse\"").toUtf8());
		TEST_ASSERT(error.code == "file.wrongFormat");
		TEST_ASSERT(error.arguments == QStringList({ "/format", "SomethingElse" }));
		TEST_ASSERT(refusal("[1, 2]").code == "file.wrongFormat");

		// Newer format version: names the version and who wrote it.
		error = refusal(QString(valid).replace("\"formatVersion\": 1", "\"formatVersion\": 2").replace(QRegularExpression("\"writtenBy\": \"[^\"]*\""), "\"writtenBy\": \"9.0.0\"").toUtf8());
		TEST_ASSERT(error.code == "file.newerVersion");
		TEST_ASSERT_M(error.arguments == QStringList({ "/formatVersion", "2", "9.0.0" }), error.arguments.join(' ').toStdString());

		// Missing field, wrong type, unknown enum value, formula, duplicate id, foreign device: each with its JSON pointer.
		// The root block is definitions[1] (definitions are sorted by id).
		std::string problems;
		auto expect = [&](const QString& from, const QString& to, const QString& code, const QString& position)
		{
			const Diagnostic d = refusal(QString(valid).replace(from, to).toUtf8());
			if (d.code != code || d.arguments.value(0) != position)
				problems += "\n  " + to.toStdString() + ": got " + (d.code + " " + d.arguments.join(' ')).toStdString();
		};
		expect("\"nextId\": 20,", "", "file.invalid", "/definitions/1/nextId");
		expect("\"-4,0 4,0\"", "\"-4,0 4\"", "file.invalid", "/definitions/1/sheets/0/wires/1/points");
		expect("\"mirrored\": true", "\"mirrored\": 1", "file.invalid", "/definitions/1/sheets/0/instances/1/mirrored");
		expect("\"kind\": \"block\"", "\"kind\": \"script\"", "file.unsupported", "/definitions/1/kind");
		expect("\"ratedVoltage\": 230", "\"ratedVoltage\": { \"formula\": \"preset*2\" }", "file.unsupported",
			   "/definitions/1/sheets/0/instances/1/parameters/ratedVoltage");
		expect("\"tag\": \"H1\"", "\"tag\": \"H1\" }, { \"id\": 2, \"tag\": \"H2\"", "file.invalid", "/definitions/1/devices/2/id");
		expect("\"device\": 3", "\"device\": 4", "file.invalid", "/definitions/1/sheets/0/instances/1/device");
		TEST_ASSERT_M(problems.empty(), "wrong refusal:" + problems);

		// A refused file leaves the project unchanged.
		Project project;
		project.root = kRoot;
		TEST_ASSERT(!readProject("{", project, error));
		TEST_ASSERT(project.root == kRoot && project.definitions().empty());
	}

	TEST_FUNCTION(atomicSaveWithBackup)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("project.csim");
		auto contentOf = [](const QString& file)
		{
			QFile f(file);
			return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
		};

		Project project = sampleProject();
		project.id = QUuid("5b1a2c3d-0000-4000-8000-00000000f11e");	// with an id, loadProject keeps it (T-039)
		Diagnostic error;
		TEST_ASSERT(saveProject(path, project, error));
		const QByteArray first = contentOf(path);
		TEST_ASSERT(first == writeProject(project));
		TEST_ASSERT(!QFile::exists(path + ".bak"));	// nothing to back up yet

		// The second save keeps the first file as the backup; a third replaces the backup (one generation).
		project.root = kLamp;
		TEST_ASSERT(saveProject(path, project, error));
		TEST_ASSERT(contentOf(path + ".bak") == first);
		const QByteArray second = contentOf(path);
		project.root = kPushbutton;
		TEST_ASSERT(saveProject(path, project, error));
		TEST_ASSERT(contentOf(path + ".bak") == second);

		// No temporary files are left behind.
		TEST_COMPARE(QDir(dir.path()).entryList(QDir::Files).size(), qsizetype(2));

		Project loaded;
		TEST_ASSERT(loadProject(path, loaded, error));
		TEST_ASSERT(loaded.root == kPushbutton);
		TEST_ASSERT(writeProject(loaded) == contentOf(path));

		// A file that can't be read is refused with its path.
		TEST_ASSERT(!loadProject(dir.filePath("missing.csim"), loaded, error));
		TEST_ASSERT(error.code == "file.readFailed");
		TEST_ASSERT(error.arguments.value(0) == dir.filePath("missing.csim"));
	}
};

TEST_INSTANTIATE(TST_file);
