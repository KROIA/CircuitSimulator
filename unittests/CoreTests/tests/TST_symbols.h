// @file TST_symbols.h
// @brief Tests of the symbol format in model and file (T-035): golden round trip of a symbol with every shape type,
// rule kind, target and condition; unknown shape and rule types kept as raw JSON; per-instance text placement;
// refused symbol content.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_file.h"
#include <QJsonDocument>

namespace SymbolTestHelpers
{
	using namespace CircuitSimulator;

	const QUuid kRoot("5b000000-0000-4000-8000-000000000002");
	const QUuid kPart("5b000000-0000-4000-8000-000000000001");

	inline SymbolShape line(QPointF a, QPointF b)
	{
		SymbolShape shape;
		shape.points = { a, b };
		return shape;
	}

	inline SymbolTransition transition(double duration, std::optional<double> leave = std::nullopt,
									   SymbolTransition::Easing easing = SymbolTransition::Easing::Linear)
	{
		SymbolTransition t;
		t.duration = duration;
		t.leave = leave;
		t.easing = easing;
		return t;
	}

	inline SymbolCondition when(const QString& signal, SymbolCondition::Test test = SymbolCondition::Test::On,
								std::variant<bool, double, QString> value = false)
	{
		return { signal, test, value };
	}

	inline SymbolRule stateRule(SymbolRule::Target target, std::vector<SymbolState> states)
	{
		SymbolRule rule;
		rule.kind = SymbolRule::Kind::State;
		rule.target = target;
		rule.states = std::move(states);
		return rule;
	}

	inline SymbolRule signalRule(SymbolRule::Kind kind, SymbolRule::Target target, const QString& signal, SymbolValue base, SymbolValue factor)
	{
		SymbolRule rule;
		rule.kind = kind;
		rule.target = target;
		rule.signal = signal;
		rule.base = base;
		rule.factor = factor;
		return rule;
	}

	inline QJsonObject json(const char* text) { return QJsonDocument::fromJson(text).object(); }

	// A part whose IEC symbol uses every shape type, rule kind, target, condition test and easing, plus an unknown
	// shape type, an unknown rule kind and an unknown target; a second, minimal ANSI symbol; a root block whose
	// instance moves one text field and hides the other.
	inline Project sampleProject()
	{
		using Target = SymbolRule::Target;
		using Kind = SymbolRule::Kind;
		using Test = SymbolCondition::Test;

		Project project;
		project.root = kRoot;

		Definition part(Definition::Kind::Part, kPart);
		part.name = { { "en", "Symbol sample" } };
		part.behaviour = "Contact";
		part.tagLetter = "K";
		part.addPin({ {}, "1", QPoint(0, -2), {} });
		part.addPin({ {}, "2", QPoint(0, 2), {} });

		Symbol iec;
		iec.bounds = QRectF(-1.7, -2.2, 2.9, 4.4);

		// Line with an offset that follows a signal.
		SymbolShape lead = line({ 0, -2 }, { 0, -0.6 });
		lead.rules.push_back(signalRule(Kind::Proportional, Target::Offset, "position", QPointF(0, 0), QPointF(0.5, -0.25)));
		iec.shapes.push_back(lead);

		// Closed, filled, thick, dashed polyline with moving dashes.
		SymbolShape arrow;
		arrow.type = SymbolShape::Type::Polyline;
		arrow.points = { { -1, 0 }, { -0.5, 0.5 }, { -1, 1 } };
		arrow.closed = true;
		arrow.fill = "fill";
		arrow.width = 0.2;
		arrow.dash = { 0.15, 0.1 };
		arrow.rules.push_back(signalRule(Kind::Rate, Target::DashOffset, "current", 0.0, 2.0));
		iec.shapes.push_back(arrow);

		// Rounded rect: fill by state (first match wins, comparing tests), progress bar scale proportional.
		SymbolShape coil;
		coil.type = SymbolShape::Type::Rect;
		coil.points = { { -0.8, -0.5 }, { 0.8, 0.5 } };
		coil.radius = 0.3;
		coil.rules.push_back(stateRule(Target::Fill, { { when("on"), QString("on"), std::nullopt },
													   { when("progress", Test::Greater, 0.0), QString("warn"), transition(0.1) } }));
		coil.rules.push_back(signalRule(Kind::Proportional, Target::Scale, "progress", QPointF(0, 1), QPointF(1, 0)));
		iec.shapes.push_back(coil);

		// Circle: hidden while off, no stroke.
		SymbolShape lamp;
		lamp.type = SymbolShape::Type::Circle;
		lamp.position = QPointF(0, 0);
		lamp.radius = 0.65;
		lamp.stroke = "";
		lamp.fill = "lamp";
		lamp.rules.push_back(stateRule(Target::Visible, { { when("on", Test::Off), false, std::nullopt } }));
		iec.shapes.push_back(lamp);

		// Arc with opacity proportional to the speed, faded in.
		SymbolShape arc;
		arc.type = SymbolShape::Type::Arc;
		arc.position = QPointF(0, 0);
		arc.radius = 1;
		arc.startAngle = -30;
		arc.sweepAngle = 68.75;
		SymbolRule fade = signalRule(Kind::Proportional, Target::Opacity, "speed", 0.25, 0.5);
		fade.transition = transition(0.2, std::nullopt, SymbolTransition::Easing::EaseInOut);
		arc.rules.push_back(fade);
		iec.shapes.push_back(arc);

		// Rotated bold text whose colour follows a string signal.
		SymbolShape mode;
		mode.type = SymbolShape::Type::Text;
		mode.position = QPointF(0, 0.05);
		mode.text = "M";
		mode.anchor = TextAnchor::Bottom;
		mode.size = 0.7;
		mode.bold = true;
		mode.angle = -90;
		mode.stroke = "label";
		mode.rules.push_back(stateRule(Target::Stroke, { { when("mode", Test::Equal, QString("star")), QString("warn"), std::nullopt },
														 { when("speed", Test::Less, -0.5), QString("on"), std::nullopt } }));
		iec.shapes.push_back(mode);

		// Blade group: closes in 40 ms, opens in 80 ms; a nested rotor turns at a signed speed.
		SymbolShape blade;
		blade.type = SymbolShape::Type::Group;
		blade.pivot = QPointF(0, 0.6);
		blade.shapes.push_back(line({ 0, 0.6 }, { -0.6, -0.5 }));
		SymbolShape rotor;
		rotor.type = SymbolShape::Type::Group;
		rotor.pivot = QPointF(0, 0);
		rotor.shapes.push_back(line({ 0, 0 }, { 1, 0 }));
		rotor.rules.push_back(signalRule(Kind::Rate, Target::Rotation, "speed", 0.0, 360.0));
		blade.shapes.push_back(rotor);
		SymbolRule close = stateRule(Target::Rotation, { { when("closed"), 31.0, transition(0.04, 0.08, SymbolTransition::Easing::EaseInOut) } });
		close.transition = transition(0.05);
		blade.rules.push_back(close);
		// Rule kind and target from a later version: kept as written.
		SymbolRule keyframes;
		keyframes.kind = Kind::Unknown;
		keyframes.raw = json(R"({"kind": "keyframes", "steps": [{"at": 0, "value": 0}, {"at": 0.5, "value": 90}], "target": "rotation"})");
		blade.rules.push_back(keyframes);
		SymbolRule shimmer;
		shimmer.kind = Kind::Unknown;
		shimmer.raw = json(R"({"kind": "state", "states": [], "target": "shimmer"})");
		blade.rules.push_back(shimmer);
		iec.shapes.push_back(blade);

		// Shape type from a later version: kept as written.
		SymbolShape bezier;
		bezier.type = SymbolShape::Type::Unknown;
		bezier.raw = json(R"({"type": "bezier", "points": "0,0 1,1 2,0", "stroke": "ink", "rules": [{"kind": "rate", "target": "rotation"}]})");
		iec.shapes.push_back(bezier);

		iec.texts = { { "tag", "{tag}", QPointF(1.5, 0), TextAnchor::Left, 0.0 },
					  { "volt", "{volt} V", QPointF(0, 1.2), TextAnchor::Top, 0.45 } };
		part.symbols["IEC"] = iec;

		Symbol ansi;
		ansi.bounds = QRectF(-1, -2, 2, 4);
		ansi.shapes.push_back(line({ 0, -2 }, { 0, 2 }));
		ansi.texts = { { "tag", "{tag}", QPointF(1.5, 0), TextAnchor::Center, 0.0 } };
		part.symbols["ANSI"] = ansi;
		project.addDefinition(part);

		Definition root(Definition::Kind::Block, kRoot);
		root.name = { { "en", "Main" } };
		const Id sheet = root.addSheet("Sheet 1");
		Instance k1;
		k1.definition = kPart;
		k1.position = QPoint(4, 6);
		k1.texts["tag"].offset = QPointF(0.5, -1);
		k1.texts["volt"].hidden = true;
		root.setDevice(root.addInstance(sheet, k1), root.addDevice("K1"));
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
            "behaviour": "Contact",
            "category": "",
            "categoryName": {
            },
            "description": {
            },
            "drives": "",
            "id": "5b000000-0000-4000-8000-000000000001",
            "kind": "part",
            "name": {
                "en": "Symbol sample"
            },
            "nextId": 3,
            "parameters": [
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
            "symbols": {
                "ANSI": {
                    "bounds": {
                        "height": 4,
                        "width": 2,
                        "x": -1,
                        "y": -2
                    },
                    "shapes": [
                        {
                            "points": "0,-2 0,2",
                            "type": "line"
                        }
                    ],
                    "texts": [
                        {
                            "at": "1.5,0",
                            "key": "tag",
                            "text": "{tag}"
                        }
                    ]
                },
                "IEC": {
                    "bounds": {
                        "height": 4.4,
                        "width": 2.9,
                        "x": -1.7,
                        "y": -2.2
                    },
                    "shapes": [
                        {
                            "points": "0,-2 0,-0.6",
                            "rules": [
                                {
                                    "base": "0,0",
                                    "factor": "0.5,-0.25",
                                    "kind": "proportional",
                                    "signal": "position",
                                    "target": "offset"
                                }
                            ],
                            "type": "line"
                        },
                        {
                            "closed": true,
                            "dash": [
                                0.15,
                                0.1
                            ],
                            "fill": "fill",
                            "points": "-1,0 -0.5,0.5 -1,1",
                            "rules": [
                                {
                                    "factor": 2,
                                    "kind": "rate",
                                    "signal": "current",
                                    "target": "dashOffset"
                                }
                            ],
                            "type": "polyline",
                            "width": 0.2
                        },
                        {
                            "points": "-0.8,-0.5 0.8,0.5",
                            "radius": 0.3,
                            "rules": [
                                {
                                    "kind": "state",
                                    "states": [
                                        {
                                            "value": "on",
                                            "when": {
                                                "signal": "on"
                                            }
                                        },
                                        {
                                            "transition": {
                                                "duration": 0.1
                                            },
                                            "value": "warn",
                                            "when": {
                                                "signal": "progress",
                                                "test": ">",
                                                "value": 0
                                            }
                                        }
                                    ],
                                    "target": "fill"
                                },
                                {
                                    "base": "0,1",
                                    "factor": "1,0",
                                    "kind": "proportional",
                                    "signal": "progress",
                                    "target": "scale"
                                }
                            ],
                            "type": "rect"
                        },
                        {
                            "center": "0,0",
                            "fill": "lamp",
                            "radius": 0.65,
                            "rules": [
                                {
                                    "kind": "state",
                                    "states": [
                                        {
                                            "value": false,
                                            "when": {
                                                "signal": "on",
                                                "test": "off"
                                            }
                                        }
                                    ],
                                    "target": "visible"
                                }
                            ],
                            "stroke": "",
                            "type": "circle"
                        },
                        {
                            "center": "0,0",
                            "radius": 1,
                            "rules": [
                                {
                                    "base": 0.25,
                                    "factor": 0.5,
                                    "kind": "proportional",
                                    "signal": "speed",
                                    "target": "opacity",
                                    "transition": {
                                        "duration": 0.2,
                                        "easing": "easeInOut"
                                    }
                                }
                            ],
                            "start": -30,
                            "sweep": 68.75,
                            "type": "arc"
                        },
                        {
                            "anchor": "bottom",
                            "angle": -90,
                            "at": "0,0.05",
                            "bold": true,
                            "rules": [
                                {
                                    "kind": "state",
                                    "states": [
                                        {
                                            "value": "warn",
                                            "when": {
                                                "signal": "mode",
                                                "test": "==",
                                                "value": "star"
                                            }
                                        },
                                        {
                                            "value": "on",
                                            "when": {
                                                "signal": "speed",
                                                "test": "<",
                                                "value": -0.5
                                            }
                                        }
                                    ],
                                    "target": "stroke"
                                }
                            ],
                            "size": 0.7,
                            "stroke": "label",
                            "text": "M",
                            "type": "text"
                        },
                        {
                            "pivot": "0,0.6",
                            "rules": [
                                {
                                    "kind": "state",
                                    "states": [
                                        {
                                            "transition": {
                                                "duration": 0.04,
                                                "easing": "easeInOut",
                                                "leave": 0.08
                                            },
                                            "value": 31,
                                            "when": {
                                                "signal": "closed"
                                            }
                                        }
                                    ],
                                    "target": "rotation",
                                    "transition": {
                                        "duration": 0.05
                                    }
                                },
                                {
                                    "kind": "keyframes",
                                    "steps": [
                                        {
                                            "at": 0,
                                            "value": 0
                                        },
                                        {
                                            "at": 0.5,
                                            "value": 90
                                        }
                                    ],
                                    "target": "rotation"
                                },
                                {
                                    "kind": "state",
                                    "states": [
                                    ],
                                    "target": "shimmer"
                                }
                            ],
                            "shapes": [
                                {
                                    "points": "0,0.6 -0.6,-0.5",
                                    "type": "line"
                                },
                                {
                                    "pivot": "0,0",
                                    "rules": [
                                        {
                                            "factor": 360,
                                            "kind": "rate",
                                            "signal": "speed",
                                            "target": "rotation"
                                        }
                                    ],
                                    "shapes": [
                                        {
                                            "points": "0,0 1,0",
                                            "type": "line"
                                        }
                                    ],
                                    "type": "group"
                                }
                            ],
                            "type": "group"
                        },
                        {
                            "points": "0,0 1,1 2,0",
                            "rules": [
                                {
                                    "kind": "rate",
                                    "target": "rotation"
                                }
                            ],
                            "stroke": "ink",
                            "type": "bezier"
                        }
                    ],
                    "texts": [
                        {
                            "anchor": "left",
                            "at": "1.5,0",
                            "key": "tag",
                            "text": "{tag}"
                        },
                        {
                            "anchor": "top",
                            "at": "0,1.2",
                            "key": "volt",
                            "size": 0.45,
                            "text": "{volt} V"
                        }
                    ]
                }
            },
            "tagLetter": "K"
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
                    "tag": "K1"
                }
            ],
            "id": "5b000000-0000-4000-8000-000000000002",
            "kind": "block",
            "name": {
                "en": "Main"
            },
            "nextId": 4,
            "parameters": [
            ],
            "sheets": [
                {
                    "id": 1,
                    "instances": [
                        {
                            "actions": {
                            },
                            "definition": "5b000000-0000-4000-8000-000000000001",
                            "device": 2,
                            "id": 3,
                            "mirrored": false,
                            "parameters": {
                            },
                            "rotation": 0,
                            "terminals": {
                            },
                            "texts": {
                                "tag": {
                                    "hidden": false,
                                    "offset": "0.5,-1"
                                },
                                "volt": {
                                    "hidden": true,
                                    "offset": "0,0"
                                }
                            },
                            "x": 4,
                            "y": 6
                        }
                    ],
                    "name": "Sheet 1",
                    "wires": [
                    ]
                }
            ],
            "tagLetter": ""
        }
    ],
    "format": "CircuitSimulator",
    "formatVersion": 2,
    "root": "5b000000-0000-4000-8000-000000000002",
    "writtenBy": "0.0.0"
}
)GOLDEN";
		return QByteArray(text);
	}
}

class TST_symbols : public UnitTest::Test
{
	TEST_CLASS(TST_symbols)
public:
	TST_symbols()
		: Test("TST_symbols")
	{
		ADD_TEST(TST_symbols::writerMatchesGolden);
		ADD_TEST(TST_symbols::loadSaveIsByteIdentical);
		ADD_TEST(TST_symbols::unknownTypesSurvive);
		ADD_TEST(TST_symbols::filesWithoutSymbolsKeepTheirBytes);
		ADD_TEST(TST_symbols::refusedSymbolContentNamesPosition);
	}

private:
	TEST_FUNCTION(writerMatchesGolden)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		const QByteArray written = writeProject(SymbolTestHelpers::sampleProject());
		const QByteArray expected = withCurrentVersion(SymbolTestHelpers::golden());
		TEST_ASSERT_M(written == expected, firstDifference(written, expected));
	}

	// Reading the golden gives the sample model; writing it again gives the same bytes.
	TEST_FUNCTION(loadSaveIsByteIdentical)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		const QByteArray expected = withCurrentVersion(SymbolTestHelpers::golden());
		Project project;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, project, error), (error.code + " " + error.arguments.join(' ')).toStdString());
		const Project sample = SymbolTestHelpers::sampleProject();
		for (const QUuid& id : { SymbolTestHelpers::kPart, SymbolTestHelpers::kRoot })
			TEST_ASSERT_M(project.definition(id) && sample.definition(id) && *project.definition(id) == *sample.definition(id), id.toString().toStdString());
		const QByteArray written = writeProject(project);
		TEST_ASSERT_M(written == expected, firstDifference(written, expected));
	}

	// Unknown shape types, rule kinds and targets are kept as raw JSON, also after an unrelated edit.
	TEST_FUNCTION(unknownTypesSurvive)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SymbolTestHelpers;

		Project project;
		Diagnostic error;
		TEST_ASSERT(readProject(golden(), project, error));
		Definition* part = project.definition(kPart);
		TEST_ASSERT(part != nullptr && part->symbols.count("IEC") == 1);
		if (!part || part->symbols.count("IEC") == 0)
			return;
		const std::vector<SymbolShape>& shapes = part->symbols.at("IEC").shapes;
		TEST_COMPARE(shapes.size(), std::size_t(8));
		if (shapes.size() != 8)
			return;
		const SymbolShape& bezier = shapes[7];
		TEST_ASSERT(bezier.type == SymbolShape::Type::Unknown);
		TEST_ASSERT(bezier.raw.value("type").toString() == "bezier" && bezier.raw.value("points").toString() == "0,0 1,1 2,0");
		TEST_ASSERT(bezier.raw.value("rules").toArray().size() == 1);
		const SymbolShape& blade = shapes[6];
		TEST_COMPARE(blade.rules.size(), std::size_t(3));
		if (blade.rules.size() != 3)
			return;
		TEST_ASSERT(blade.rules[1].kind == SymbolRule::Kind::Unknown && blade.rules[1].raw.value("kind").toString() == "keyframes");
		TEST_ASSERT(blade.rules[1].raw.value("steps").toArray().size() == 2);
		TEST_ASSERT(blade.rules[2].kind == SymbolRule::Kind::Unknown && blade.rules[2].raw.value("target").toString() == "shimmer");

		// An edit elsewhere leaves the raw content untouched.
		part->name = { { "en", "Renamed" } };
		const QByteArray written = writeProject(project);
		Project reloaded;
		TEST_ASSERT(readProject(written, reloaded, error));
		const Definition* again = reloaded.definition(kPart);
		TEST_ASSERT(again && again->symbols == part->symbols);
		TEST_ASSERT(written.contains("\"type\": \"bezier\"") && written.contains("\"kind\": \"keyframes\"") && written.contains("\"target\": \"shimmer\""));
	}

	// Files without symbols or moved texts load, and save without the new keys (the T-034 golden keeps its bytes).
	TEST_FUNCTION(filesWithoutSymbolsKeepTheirBytes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		const QByteArray expected = withCurrentVersion(FileTestHelpers::golden());
		Project project;
		Diagnostic error;
		TEST_ASSERT(readProject(expected, project, error));
		for (const auto& [id, definition] : project.definitions())
		{
			TEST_ASSERT(definition.symbols.empty());
			for (const Sheet& sheet : definition.sheets())
				for (const Instance& instance : sheet.instances())
					TEST_ASSERT(instance.texts.empty());
		}
		const QByteArray written = writeProject(project);
		TEST_ASSERT(written == expected);
		TEST_ASSERT(!written.contains("\"symbols\"") && !written.contains("\"texts\""));
	}

	TEST_FUNCTION(refusedSymbolContentNamesPosition)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileTestHelpers;

		// The part is definitions[0]; its IEC shapes are in drawing order.
		const QString valid = QString::fromUtf8(SymbolTestHelpers::golden());
		const QString shapes = "/definitions/0/symbols/IEC/shapes/";
		std::string problems;
		auto expect = [&](const QString& from, const QString& to, const QString& code, const QString& position)
		{
			if (!valid.contains(from))
			{
				problems += "\n  not in the golden: " + from.toStdString();
				return;
			}
			const Diagnostic d = refusal(QString(valid).replace(from, to).toUtf8());
			if (d.code != code || d.arguments.value(0) != position)
				problems += "\n  " + to.toStdString() + ": got " + (d.code + " " + d.arguments.join(' ')).toStdString();
		};
		expect("\"fill\": \"lamp\"", "\"fill\": \"#ffcc00\"", "file.invalid", shapes + "3/fill");	// literal colour
		expect("\"points\": \"0,-2 0,-0.6\"", "\"points\": \"0,-2 0,-0.6 1,1\"", "file.invalid", shapes + "0/points");
		expect("\"points\": \"0,-2 0,-0.6\"", "\"points\": \"0,-2 0,x\"", "file.invalid", shapes + "0/points");
		expect("\"radius\": 0.65", "\"radius\": -1", "file.invalid", shapes + "3/radius");
		expect("\"target\": \"dashOffset\"", "\"target\": \"fill\"", "file.invalid", shapes + "1/rules/0/target");	// rate on a colour
		expect("\"value\": 31", "\"value\": \"31\"", "file.invalid", shapes + "6/rules/0/states/0/value");
		expect("\"easing\": \"easeInOut\"", "\"easing\": \"bounce\"", "file.unsupported", shapes + "4/rules/0/transition/easing");
		expect("\"test\": \"==\"", "\"test\": \"~=\"", "file.unsupported", shapes + "5/rules/0/states/0/when/test");
		expect("\"anchor\": \"left\"", "\"anchor\": \"west\"", "file.unsupported", "/definitions/0/symbols/IEC/texts/0/anchor");
		expect("\"offset\": \"0.5,-1\"", "\"offset\": \"0.5\"", "file.invalid", "/definitions/1/sheets/0/instances/0/texts/tag/offset");
		TEST_ASSERT_M(problems.empty(), "wrong refusal:" + problems);
	}
};

TEST_INSTANTIATE(TST_symbols);
