// @file TST_partAuthoring.h
// @brief Tests of part authoring (T-106): a part made from the Load behaviour is placed, wired and switched on; a pin
// move keeps its wire; every command is one undo step and undoes to the same bytes; library parts are read-only but
// can be copied; the authored part round-trips through the file; the refusals.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_library.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace PartAuthoringTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	inline Project standardLibrary()
	{
		Project library;
		Diagnostic error;
		loadLibrary(LibraryTestHelpers::kLibraryPath, library, error);
		return library;
	}

	inline QString libraryPart(const char* stableName)
	{
		return LibraryTestHelpers::stableId(stableName).toString(QUuid::WithoutBraces);
	}

	inline QByteArray bytesOf(const ProjectSession& session)
	{
		return writeProject(session.context().project);
	}

	inline const Definition& currentBlock(const ProjectSession& session)
	{
		return *session.context().project.definition(session.context().block);
	}

	inline QVariantList pointList(const std::vector<QPoint>& points)
	{
		QVariantList list;
		for (const QPoint& p : points)
			list.append(QVariant(QVariantList{ p.x(), p.y() }));
		return list;
	}

	inline QString tagOf(const ProjectSession& session, Id instance)
	{
		const Definition& block = currentBlock(session);
		const Instance* placed = block.instance(instance);
		const Device* device = placed ? block.device(placed->device()) : nullptr;
		return device ? device->tag : QString();
	}

	// A new project with the standard library: a DC supply at (0, 10), a Switch NO at (10, 10) and a new part "Signal
	// lamp" (behaviour Load, pins X1 (0, -2) and X2 (0, 2)) at (20, 10), wired L+ - switch - lamp - M.
	struct Circuit
	{
		QString part;
		Id supply = 0;
		Id toggle = 0;
		Id lamp = 0;
		Id toLamp = 0;	// switch 2 (10, 12) to lamp X1 (20, 8)
		Id back = 0;	// lamp X2 (20, 12) to M (0, 12)
	};

	inline bool buildCircuit(ProjectSession& session, Circuit& circuit)
	{
		session.addLibrary(standardLibrary());
		if (!session.run(QStringLiteral("file.new")).ok
			|| !session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "none" } }).ok)	// no frame (T-136)
			return false;
		circuit.part =session.run(QStringLiteral("part.new"), { { "name", "Signal lamp" }, { "behaviour", "Load" } }).data.toString();
		const auto place = [&session](const QString& definition, int x, int y) {
			return Id(session.run(QStringLiteral("edit.place"), { { "definition", definition }, { "x", x }, { "y", y } }).data.toULongLong());
		};
		const auto wire = [&session](const std::vector<QPoint>& points) {
			return Id(session.run(QStringLiteral("edit.addWire"), { { "points", pointList(points) } }).data.toULongLong());
		};
		circuit.supply = place(libraryPart("supply"), 0, 10);
		circuit.toggle = place(libraryPart("sw_no"), 10, 10);
		circuit.lamp = place(circuit.part, 20, 10);
		const Id feed = wire({ { 0, 8 }, { 10, 8 } });
		circuit.toLamp = wire({ { 10, 12 }, { 15, 12 }, { 15, 8 }, { 20, 8 } });
		circuit.back = wire({ { 20, 12 }, { 20, 16 }, { 0, 16 }, { 0, 12 } });
		return !circuit.part.isEmpty() && circuit.supply && circuit.toggle && circuit.lamp && feed && circuit.toLamp && circuit.back;
	}

	inline QVariant signalOf(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok ? result.data : QVariant();
	}
}

class TST_partAuthoring : public UnitTest::Test
{
	TEST_CLASS(TST_partAuthoring)
public:
	TST_partAuthoring()
		: Test("TST_partAuthoring")
	{
		ADD_TEST(TST_partAuthoring::newLoadPartSwitchesOn);
		ADD_TEST(TST_partAuthoring::pinMoveKeepsWire);
		ADD_TEST(TST_partAuthoring::oneUndoStepEach);
		ADD_TEST(TST_partAuthoring::libraryPartReadOnlyButCopyable);
		ADD_TEST(TST_partAuthoring::goldenRoundTrip);
		ADD_TEST(TST_partAuthoring::refusals);
		ADD_TEST(TST_partAuthoring::behaviourCatalogue);
		ADD_TEST(TST_partAuthoring::newPartCategory);
	}

private:
	// part.new from Load: listed with the project's parts in the category custom; placed, wired to a DC supply over a
	// switch and simulated, its `on` follows the switch.
	TEST_FUNCTION(newLoadPartSwitchesOn)
	{
		TEST_START;
		using namespace PartAuthoringTestHelpers;

		ProjectSession session;
		Circuit circuit;
		TEST_ASSERT(buildCircuit(session, circuit));
		const Definition* part = session.context().project.definition(QUuid::fromString(circuit.part));
		TEST_ASSERT(part != nullptr);
		if (!part)
			return;
		TEST_COMPARE(part->behaviour, QString("Load"));
		TEST_COMPARE(part->category, QString("custom"));
		TEST_ASSERT(!part->readOnly());
		TEST_COMPARE(int(part->pins().size()), 2);
		TEST_ASSERT(part->symbols.count(QStringLiteral("IEC")) == 1);
		bool listed = false;
		for (const QVariant& entry : session.run(QStringLiteral("query.definitions")).data.toList())
			listed = listed || entry.toMap().value(QStringLiteral("id")).toString() == circuit.part;
		TEST_ASSERT(listed);

		const QString lamp = tagOf(session, circuit.lamp);
		const QString toggle = tagOf(session, circuit.toggle);
		TEST_ASSERT_M(lamp.startsWith(QLatin1Char('P')), lamp.toStdString());
		TEST_ASSERT(!toggle.isEmpty());
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok);
		TEST_COMPARE(signalOf(session, lamp + QStringLiteral(".on")), QVariant(false));
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", toggle + QStringLiteral(".switchManual") }, { "value", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok);
		TEST_COMPARE(signalOf(session, lamp + QStringLiteral(".on")), QVariant(true));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// part.setPins moves X1 up by two: its id stays and the wire end on it follows; the lamp still lights.
	TEST_FUNCTION(pinMoveKeepsWire)
	{
		TEST_START;
		using namespace PartAuthoringTestHelpers;

		ProjectSession session;
		Circuit circuit;
		TEST_ASSERT(buildCircuit(session, circuit));
		const Definition* part = session.context().project.definition(QUuid::fromString(circuit.part));
		TEST_ASSERT(part && part->pins().size() == 2);
		if (!part || part->pins().size() != 2)
			return;
		const Id x1 = part->pins()[0].id();
		const Id x2 = part->pins()[1].id();
		const std::size_t wires = currentBlock(session).sheets().front().wires().size();
		TEST_ASSERT(session.run(QStringLiteral("part.setPins"), { { "definition", circuit.part },
																	{ "pins", QVariantList{ QVariantMap{ { "id", qulonglong(x1) }, { "y", -4 } },
																							QVariantMap{ { "id", qulonglong(x2) } } } } })
						.ok);
		part = session.context().project.definition(QUuid::fromString(circuit.part));
		TEST_ASSERT(part->pin(x1) && part->pin(x1)->position == QPoint(0, -4) && part->pin(x1)->name == QString("X1"));
		TEST_ASSERT(part->pin(x2) && part->pin(x2)->position == QPoint(0, 2));
		const Definition& block = currentBlock(session);
		// The rerouted wire is in segment form (T-129): its first segment keeps the id and the start, a bend piece
		// reaches the moved pin; every segment is orthogonal.
		const std::vector<Wire>& after = block.sheets().front().wires();
		TEST_ASSERT(after.size() >= wires);
		const Wire* toLamp = block.wire(circuit.toLamp);
		const Instance* lamp = block.instance(circuit.lamp);
		TEST_ASSERT(toLamp && lamp);
		if (!toLamp || !lamp)
			return;
		TEST_COMPARE(lamp->pinPosition(*part->pin(x1)), QPoint(20, 6));
		TEST_COMPARE(toLamp->points.front(), QPoint(10, 12));
		TEST_ASSERT(std::any_of(after.begin(), after.end(), [](const Wire& w) { return w.points.front() == QPoint(20, 6) || w.points.back() == QPoint(20, 6); }));
		for (const Wire& w : after)
			TEST_ASSERT(w.points.size() == 2 && (w.points[0].x() == w.points[1].x() || w.points[0].y() == w.points[1].y()));
		TEST_COMPARE(block.wire(circuit.back)->points.front(), QPoint(20, 12));	// X2 did not move

		const QString lampTag = tagOf(session, circuit.lamp);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", tagOf(session, circuit.toggle) + QStringLiteral(".switchManual") }, { "value", true } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok);
		TEST_COMPARE(signalOf(session, lampTag + QStringLiteral(".on")), QVariant(true));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Each authoring command is one undo step labelled with its id; undo and redo give the bytes of every state back.
	TEST_FUNCTION(oneUndoStepEach)
	{
		TEST_START;
		using namespace PartAuthoringTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		std::vector<QByteArray> states{ bytesOf(session) };
		QString part;
		QString contact;
		const auto step = [&](const QString& command, const QVariantMap& args) {
			const int before = session.undoStack().count();
			const CommandResult result = session.run(command, args);
			states.push_back(bytesOf(session));
			const bool one = session.undoStack().count() == before + 1 && session.undoStack().text(session.undoStack().count() - 1) == command;
			return result.ok && one ? (result.data.isValid() ? result.data.toString() : QStringLiteral("ok")) : QString();
		};
		part = step(QStringLiteral("part.new"), { { "name", "Buzzer" }, { "behaviour", "Load" } });
		contact = step(QStringLiteral("part.new"), { { "name", "Key switch" }, { "behaviour", "Contact" } });
		TEST_ASSERT(!part.isEmpty() && !contact.isEmpty());
		TEST_ASSERT(!step(QStringLiteral("definition.setSymbol"),
						  { { "definition", part },
							{ "symbol", QVariantMap{ { "bounds", QVariantMap{ { "x", -1 }, { "y", -2 }, { "width", 2 }, { "height", 4 } } },
													 { "shapes", QVariantList{ QVariantMap{ { "type", "circle" }, { "center", "0,0" }, { "radius", 0.8 } } } } } } })
						 .isEmpty());
		TEST_ASSERT(!step(QStringLiteral("part.setPins"),
						  { { "definition", part }, { "pins", QVariantList{ QVariantMap{ { "id", 1 }, { "x", 0 }, { "y", -4 } }, QVariantMap{ { "id", 2 } } } } })
						 .isEmpty());
		TEST_ASSERT(!step(QStringLiteral("definition.setParameters"),
						  { { "definition", part }, { "parameters", QVariantList{ QVariantMap{ { "key", "ratedVoltage" }, { "default", 230 } }, QVariantMap{ { "key", "power" } } } } })
						 .isEmpty());
		TEST_ASSERT(!step(QStringLiteral("definition.setActions"),
						  { { "definition", contact },
							{ "actions", QVariantList{ QVariantMap{ { "key", "switchManual" }, { "label", "Turn" }, { "default", QVariantList{ QVariantMap{ { "kind", "mouse" }, { "mode", "toggle" } } } } } } } })
						 .isEmpty());
		TEST_ASSERT(!step(QStringLiteral("definition.setInfo"), { { "definition", contact }, { "drives", "switchManual" }, { "tagLetter", "s" } }).isEmpty());
		TEST_ASSERT(!step(QStringLiteral("definition.setInfo"),
						  { { "definition", part }, { "name", QVariantMap{ { "en", "Horn" }, { "de", "Hupe" } } }, { "category", "signalling" } })
						 .isEmpty());
		const Definition* key = session.context().project.definition(QUuid::fromString(contact));
		TEST_ASSERT(key && key->drives == QString("switchManual") && key->tagLetter == QString("S") && key->actions.size() == 1);
		const Definition* horn = session.context().project.definition(QUuid::fromString(part));
		TEST_ASSERT(horn && localized(horn->name, QStringLiteral("de")) == QString("Hupe") && horn->category == QString("signalling"));
		TEST_ASSERT(horn && horn->parameters.size() == 2 && horn->parameters[0].unit == QString("V"));
		for (std::size_t k = 1; k < states.size(); ++k)
			TEST_ASSERT_M(states[k] != states[k - 1], "every step changes the file " + std::to_string(k));

		for (std::size_t k = states.size() - 1; k > 0; --k)
		{
			TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
			TEST_ASSERT_M(bytesOf(session) == states[k - 1], "undo of step " + std::to_string(k));
		}
		for (std::size_t k = 1; k < states.size(); ++k)
		{
			TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
			TEST_ASSERT_M(bytesOf(session) == states[k], "redo of step " + std::to_string(k));
		}
	}

	// A library part embedded by placing it refuses every authoring command (edit.readOnlyDefinition); part.new from
	// it (or from the library directly) makes an editable copy with the same behaviour and pins.
	TEST_FUNCTION(libraryPartReadOnlyButCopyable)
	{
		TEST_START;
		using namespace PartAuthoringTestHelpers;

		ProjectSession session;
		session.addLibrary(standardLibrary());
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QString lamp = libraryPart("lamp");
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", lamp }, { "x", 14 }, { "y", 14 } }).ok);
		const QByteArray placed = bytesOf(session);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("definition.setInfo"), { { "definition", lamp }, { "tagLetter", "H" } })), QString("edit.readOnlyDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("part.setPins"), { { "definition", lamp }, { "pins", QVariantList{ QVariantMap{ { "id", 1 } }, QVariantMap{ { "id", 2 } } } } })),
					 QString("edit.readOnlyDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("definition.setSymbol"), { { "definition", lamp }, { "standard", "ANSI" } })), QString("edit.readOnlyDefinition"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("definition.setParameters"), { { "definition", lamp }, { "parameters", QVariantList() } })),
					 QString("edit.readOnlyDefinition"));
		TEST_ASSERT(bytesOf(session) == placed);

		const Definition* original = session.context().project.definition(QUuid::fromString(lamp));
		TEST_ASSERT(original && original->readOnly());
		const QString copy = session.run(QStringLiteral("part.new"), { { "name", "My lamp" }, { "from", lamp } }).data.toString();
		const Definition* made = session.context().project.definition(QUuid::fromString(copy));
		TEST_ASSERT(made && original);
		if (!made || !original)
			return;
		TEST_ASSERT(made->id() != original->id() && !made->readOnly());
		TEST_COMPARE(made->behaviour, original->behaviour);
		TEST_ASSERT(made->pins() == original->pins());
		TEST_ASSERT(made->symbols == original->symbols);
		TEST_COMPARE(made->category, QString("custom"));
		TEST_COMPARE(localized(made->name, QStringLiteral("en")), QString("My lamp"));
		TEST_ASSERT(session.run(QStringLiteral("definition.setInfo"), { { "definition", copy }, { "tagLetter", "H" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", copy }, { "x", 10 }, { "y", 14 } }).ok);

		// From a library part that is not in the project: the library is searched too.
		const QString coil = session.run(QStringLiteral("part.new"), { { "name", "My coil" }, { "from", "Contactor / relay coil" } }).data.toString();
		const Definition* coilCopy = session.context().project.definition(QUuid::fromString(coil));
		TEST_ASSERT(coilCopy && coilCopy->behaviour == QString("Coil") && !coilCopy->readOnly());
		TEST_COMPARE(firstCode(session.run(QStringLiteral("part.new"), { { "name", "X" }, { "from", "No such part" } })), QString("edit.unknownDefinition"));
	}

	// The authored part as the file stores it: the keys of 02, the symbol exactly as given; read and written again it
	// gives the same bytes.
	TEST_FUNCTION(goldenRoundTrip)
	{
		TEST_START;
		using namespace PartAuthoringTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QString part = session.run(QStringLiteral("part.new"), { { "name", "Beacon" }, { "behaviour", "Load" } }).data.toString();
		const QJsonObject symbol = QJsonDocument::fromJson(R"({
			"bounds": { "x": -1, "y": -2, "width": 2, "height": 4 },
			"shapes": [
				{ "type": "line", "points": "0,-2 0,-1" },
				{ "type": "circle", "center": "0,0", "radius": 1, "fill": "fill",
				  "rules": [ { "kind": "state", "target": "fill", "states": [ { "when": { "signal": "on" }, "value": "lamp" } ] } ] },
				{ "type": "line", "points": "0,1 0,2" }
			],
			"texts": [ { "key": "tag", "text": "{tag}", "at": "1.3,0", "anchor": "left" } ]
		})").object();
		TEST_ASSERT(session.run(QStringLiteral("definition.setSymbol"), { { "definition", part }, { "symbol", symbol.toVariantMap() } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("part.setPins"), { { "definition", part },
																	{ "pins", QVariantList{ QVariantMap{ { "id", 1 } }, QVariantMap{ { "id", 2 }, { "designation", "X2" } } } } })
						.ok);
		TEST_ASSERT(session.run(QStringLiteral("definition.setInfo"), { { "definition", part }, { "description", QVariantMap{ { "en", "A flashing beacon" } } } }).ok);

		const QByteArray written = bytesOf(session);
		QJsonObject stored;
		for (const QJsonValue& value : QJsonDocument::fromJson(written).object()["definitions"].toArray())
			if (value.toObject()["id"].toString() == part)
				stored = value.toObject();
		TEST_COMPARE(stored["kind"].toString(), QString("part"));
		TEST_COMPARE(stored["behaviour"].toString(), QString("Load"));
		TEST_COMPARE(stored["category"].toString(), QString("custom"));
		TEST_COMPARE(stored["tagLetter"].toString(), QString("P"));
		TEST_COMPARE(stored["name"].toObject()["en"].toString(), QString("Beacon"));
		TEST_COMPARE(stored["description"].toObject()["en"].toString(), QString("A flashing beacon"));
		TEST_ASSERT_M(stored["symbols"].toObject()["IEC"].toObject() == symbol, QJsonDocument(stored["symbols"].toObject()).toJson().toStdString());
		const QJsonArray pins = stored["pins"].toArray();
		TEST_COMPARE(int(pins.size()), 2);
		TEST_COMPARE(pins[0].toObject()["name"].toString(), QString("X1"));
		TEST_COMPARE(pins[1].toObject()["designation"].toString(), QString("X2"));
		TEST_COMPARE(pins[1].toObject()["y"].toInt(), 2);

		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, read, error), error.code.toStdString() + " " + error.arguments.join(' ').toStdString());
		TEST_ASSERT(writeProject(read) == written);
		Symbol parsed;
		TEST_ASSERT(readSymbolJson(symbol, parsed, error));
		TEST_ASSERT(writeSymbolJson(parsed) == symbol);
	}

	TEST_FUNCTION(refusals)
	{
		TEST_START;
		using namespace PartAuthoringTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QString part = session.run(QStringLiteral("part.new"), { { "name", "Bell" }, { "behaviour", "Load" } }).data.toString();
		const QString contact = session.run(QStringLiteral("part.new"), { { "name", "Contact" }, { "behaviour", "Contact" } }).data.toString();
		TEST_ASSERT(!part.isEmpty() && !contact.isEmpty());
		const QString root = session.context().project.root.toString(QUuid::WithoutBraces);
		const QByteArray before = bytesOf(session);
		const auto code = [&session](const QString& command, const QVariantMap& args) { return firstCode(session.run(command, args)); };

		TEST_COMPARE(code(QStringLiteral("part.new"), { { "name", "X" }, { "behaviour", "Teleporter" } }), QString("edit.unknownBehaviour"));
		TEST_COMPARE(code(QStringLiteral("part.new"), { { "name", "X" }, { "behaviour", "Port" } }), QString("edit.unknownBehaviour"));
		TEST_COMPARE(code(QStringLiteral("part.new"), { { "name", "X" } }), QString("command.missingArgument"));
		TEST_COMPARE(code(QStringLiteral("part.new"), { { "name", " " }, { "behaviour", "Load" } }), QString("command.badArgument"));
		// Pins: a Load has two, a Contact an even number; two pins on one point; an id the part lacks.
		const QVariantMap third{ { "x", 2 }, { "y", 0 } };
		TEST_COMPARE(code(QStringLiteral("part.setPins"), { { "definition", part }, { "pins", QVariantList{ QVariantMap{ { "id", 1 } }, QVariantMap{ { "id", 2 } }, third } } }),
					 QString("edit.badPinCount"));
		TEST_ASSERT(session.run(QStringLiteral("part.setPins"), { { "definition", contact },
																  { "pins", QVariantList{ QVariantMap{ { "id", 1 } }, QVariantMap{ { "id", 2 } }, third, QVariantMap{ { "x", 2 }, { "y", 2 } } } } })
						.ok);
		TEST_COMPARE(code(QStringLiteral("part.setPins"), { { "definition", contact }, { "pins", QVariantList{ QVariantMap{ { "id", 1 } }, QVariantMap{ { "id", 2 } }, third } } }),
					 QString("edit.badPinCount"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_COMPARE(code(QStringLiteral("part.setPins"), { { "definition", part }, { "pins", QVariantList{ QVariantMap{ { "id", 1 } }, QVariantMap{ { "id", 2 }, { "y", -2 } } } } }),
					 QString("edit.pinPositionTaken"));
		TEST_COMPARE(code(QStringLiteral("part.setPins"), { { "definition", part }, { "pins", QVariantList{ QVariantMap{ { "id", 1 } }, QVariantMap{ { "id", 9 } } } } }),
					 QString("edit.unknownElement"));
		TEST_COMPARE(code(QStringLiteral("part.setPins"), { { "definition", part }, { "pins", QVariantList{ QVariantMap{ { "id", 1 } }, QVariantMap{ { "name", "X" } } } } }),
					 QString("command.badArgument"));
		// Parameters the behaviour does not read, or of the wrong kind.
		TEST_COMPARE(code(QStringLiteral("definition.setParameters"), { { "definition", part }, { "parameters", QVariantList{ QVariantMap{ { "key", "colour" }, { "default", "red" } } } } }),
					 QString("edit.behaviourParameter"));
		TEST_COMPARE(code(QStringLiteral("definition.setParameters"), { { "definition", part }, { "parameters", QVariantList{ QVariantMap{ { "key", "power" }, { "default", "much" } } } } }),
					 QString("edit.behaviourParameter"));
		// Symbols: a rule on a signal the behaviour does not set, a repeated text key; part-only commands on a block.
		const QVariantMap badRule{ { "type", "circle" }, { "center", "0,0" }, { "radius", 1 },
								   { "rules", QVariantList{ QVariantMap{ { "kind", "proportional" }, { "target", "opacity" }, { "signal", "speed" }, { "base", 0 }, { "factor", 1 } } } } };
		const CommandResult rule = session.run(QStringLiteral("definition.setSymbol"),
											   { { "definition", part }, { "symbol", QVariantMap{ { "bounds", QVariantMap{ { "x", 0 }, { "y", 0 }, { "width", 1 }, { "height", 1 } } },
																								  { "shapes", QVariantList{ badRule } } } } });
		TEST_COMPARE(firstCode(rule), QString("edit.badSymbol"));
		TEST_COMPARE(rule.diagnostics.empty() ? QString() : rule.diagnostics.front().arguments.value(0), QString("/shapes/0/rules/0/signal"));
		const QVariantMap tag{ { "key", "tag" }, { "text", "{tag}" }, { "at", "1,0" } };
		TEST_COMPARE(code(QStringLiteral("definition.setSymbol"), { { "definition", part },
																   { "symbol", QVariantMap{ { "bounds", QVariantMap{ { "x", 0 }, { "y", 0 }, { "width", 1 }, { "height", 1 } } },
																							{ "texts", QVariantList{ tag, tag } } } } }),
					 QString("edit.badSymbol"));
		TEST_COMPARE(code(QStringLiteral("definition.setSymbol"), { { "definition", part }, { "symbol", QVariantMap{ { "shapes", QVariantList() } } } }), QString("edit.badSymbol"));
		TEST_COMPARE(code(QStringLiteral("definition.setSymbol"), { { "definition", part } }), QString("edit.badSymbol"));	// a part keeps its IEC symbol
		TEST_COMPARE(code(QStringLiteral("part.setPins"), { { "definition", root }, { "pins", QVariantList() } }), QString("edit.notPart"));
		TEST_COMPARE(code(QStringLiteral("definition.setActions"), { { "definition", root }, { "actions", QVariantList() } }), QString("edit.notPart"));
		// Actions and drives.
		TEST_COMPARE(code(QStringLiteral("definition.setActions"), { { "definition", contact }, { "actions", QVariantList{ QVariantMap{ { "key", "fly" } } } } }),
					 QString("edit.behaviourAction"));
		TEST_COMPARE(code(QStringLiteral("definition.setActions"), { { "definition", part }, { "actions", QVariantList{ QVariantMap{ { "key", "switch" } } } } }),
					 QString("edit.behaviourAction"));
		TEST_COMPARE(code(QStringLiteral("definition.setInfo"), { { "definition", part }, { "drives", "nothing" } }), QString("edit.badDrives"));
		TEST_COMPARE(code(QStringLiteral("definition.setInfo"), { { "definition", "No such" }, { "tagLetter", "A" } }), QString("edit.unknownDefinition"));
		TEST_ASSERT(bytesOf(session) == before);
	}

	// query.behaviours lists the behaviours with their pin rules; Port is listed but not authorable.
	TEST_FUNCTION(behaviourCatalogue)
	{
		TEST_START;
		using namespace PartAuthoringTestHelpers;

		ProjectSession session;
		const CommandResult listed = session.run(QStringLiteral("query.behaviours"));
		TEST_ASSERT(listed.ok);
		QVariantMap byKey;
		for (const QVariant& entry : listed.data.toList())
			byKey.insert(entry.toMap().value(QStringLiteral("key")).toString(), entry);
		for (const char* key : { "Source", "Earth", "Transformer", "Contact", "Coil", "Load", "Motor3", "Port" })
			TEST_ASSERT_M(byKey.contains(QLatin1String(key)), key);
		TEST_COMPARE(byKey.value("Load").toMap().value("pins").toString(), QString("2"));
		TEST_COMPARE(byKey.value("Contact").toMap().value("pins").toString(), QString("even, at least 2"));
		TEST_ASSERT(byKey.value("Load").toMap().value("signals").toStringList().contains(QString("on")));
		TEST_ASSERT(!byKey.value("Port").toMap().value("authorable").toBool());
		TEST_ASSERT(byKey.value("Coil").toMap().value("authorable").toBool());

		// behaviourPinRule as the commands check it.
		Definition contact(Definition::Kind::Part);
		contact.behaviour = QStringLiteral("Contact");
		const std::optional<PinRule> rule = behaviourPinRule(contact);
		TEST_ASSERT(rule && rule->allows(2) && rule->allows(4) && !rule->allows(3) && !rule->allows(0));
		Definition motor(Definition::Kind::Part);
		motor.behaviour = QStringLiteral("Motor3");
		const std::optional<PinRule> motorRule = behaviourPinRule(motor);
		TEST_ASSERT(motorRule && motorRule->allows(3) && motorRule->allows(4) && motorRule->allows(7) && !motorRule->allows(6));
	}

	// T-119: part.new {category} files the new part under that category in the same undo step; an empty one is refused.
	TEST_FUNCTION(newPartCategory)
	{
		TEST_START;
		using namespace PartAuthoringTestHelpers;
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const int steps = session.undoStack().count();
		const CommandResult made = session.run(QStringLiteral("part.new"), { { "name", "Horn" }, { "behaviour", "Load" }, { "category", "signalling" } });
		TEST_ASSERT(made.ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const Definition* part = session.context().project.definition(QUuid::fromString(made.data.toString()));
		TEST_ASSERT(part && part->category == QStringLiteral("signalling"));
		TEST_ASSERT(!session.run(QStringLiteral("part.new"), { { "name", "Bell" }, { "behaviour", "Load" }, { "category", " " } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.context().project.definition(QUuid::fromString(made.data.toString())) == nullptr);
	}
};

TEST_INSTANTIATE(TST_partAuthoring);
