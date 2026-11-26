// @file TST_analogAuthoring.h
// @brief Part authoring for analog actions (T-192): definition.setActions authors an analog action's range, step,
// unit and key pair (keyDown), definition.setParameters the tunable flag; each edit is one undo step; the refusals
// edit.badAnalogRange, edit.badAnalogStep, edit.badKeyPair, edit.notAnalogAction and edit.actionType change nothing; a
// part authored only through the commands round-trips byte for byte, compiles with Component::analog and
// Component::tunable, and is operated while simulating (adjust steps the value, the tunable resistance changes the lamp
// current); a record without the new fields keeps them and writes as before. edit.setAnalogValue (T-193) sets an
// instance's start value in one undo step, saved as its "analog" key; out of range it is refused with
// edit.analogOutOfRange, a boolean action with edit.notAnalogAction; the simulation starts from the value.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_partAuthoring.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <functional>
#include <iostream>

namespace AnalogAuthoringTestHelpers
{
	using namespace CircuitSimulator;
	using namespace PartAuthoringTestHelpers;

	const QString kPosition = QStringLiteral("position");

	inline const Definition* partOf(const ProjectSession& session, const QString& part)
	{
		return session.context().project.definition(QUuid::fromString(part));
	}

	inline const ActionDecl* positionOf(const ProjectSession& session, const QString& part)
	{
		const Definition* definition = partOf(session, part);
		if (!definition)
			return nullptr;
		for (const ActionDecl& decl : definition->actions)
			if (decl.key == kPosition)
				return &decl;
		return nullptr;
	}

	inline QVariantMap source(const char* kind, const char* key = nullptr, const char* keyDown = nullptr)
	{
		QVariantMap made{ { "kind", kind } };
		if (key)
			made.insert(QStringLiteral("key"), key);
		if (keyDown)
			made.insert(QStringLiteral("keyDown"), keyDown);
		return made;
	}

	// definition.setActions with one record for `position`.
	inline CommandResult setPosition(ProjectSession& session, const QString& part, const QVariantMap& fields)
	{
		QVariantMap record = fields;
		record.insert(QStringLiteral("key"), kPosition);
		return session.run(QStringLiteral("definition.setActions"), { { "definition", part }, { "actions", QVariantList{ record } } });
	}

	// definition.setParameters keeping every declared parameter, with `key` tunable.
	inline CommandResult setTunable(ProjectSession& session, const QString& part, const QString& key, bool tunable)
	{
		QVariantList records;
		for (const ParameterDecl& decl : partOf(session, part)->parameters)
		{
			QVariantMap record{ { "key", decl.key } };
			if (decl.key == key)
				record.insert(QStringLiteral("tunable"), tunable);
			records.append(record);
		}
		return session.run(QStringLiteral("definition.setParameters"), { { "definition", part }, { "parameters", records } });
	}

	// The definition record of `part` in the written project.
	inline QJsonObject storedRecord(const QByteArray& written, const QString& part)
	{
		for (const QJsonValue& value : QJsonDocument::fromJson(written).object()["definitions"].toArray())
			if (value.toObject()["id"].toString() == part)
				return value.toObject();
		return QJsonObject();
	}

	// A new project with the standard library and the part "Dimmer" (behaviour Passive) authored through the commands:
	// `position` analog 10..60 % in steps of 2.5, the mouse wheel and the key pair PgUp/PgDown; `resistance` tunable.
	inline QString authorDimmer(ProjectSession& session)
	{
		session.addLibrary(standardLibrary());
		if (!session.run(QStringLiteral("file.new")).ok
			|| !session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(session.context().sheet) }, { "format", "none" } }).ok)
			return QString();
		const QString part = session.run(QStringLiteral("part.new"), { { "name", "Dimmer" }, { "behaviour", "Passive" } }).data.toString();
		if (part.isEmpty())
			return QString();
		const QVariantMap fields{ { "type", "analog" }, { "min", 10 },	{ "max", 60 }, { "step", 2.5 },	 { "unit", "%" },
								  { "label", QVariantMap{ { "en", "Dimmer" }, { "de", "Dimmer" } } },
								  { "default", QVariantList{ source("mouse"), source("key", "PgUp", "PgDown") } } };
		if (!setPosition(session, part, fields).ok || !setTunable(session, part, QStringLiteral("resistance"), true).ok)
			return QString();
		return part;
	}
}

class TST_analogAuthoring : public UnitTest::Test
{
	TEST_CLASS(TST_analogAuthoring)
public:
	TST_analogAuthoring()
		: Test("TST_analogAuthoring")
	{
		ADD_TEST(TST_analogAuthoring::authorAnalogAction);
		ADD_TEST(TST_analogAuthoring::oneUndoStepEach);
		ADD_TEST(TST_analogAuthoring::refusals);
		ADD_TEST(TST_analogAuthoring::roundTripAndCompile);
		ADD_TEST(TST_analogAuthoring::operableWhileSimulating);
		ADD_TEST(TST_analogAuthoring::untouchedFieldsStay);
		ADD_TEST(TST_analogAuthoring::startValue);
	}

private:
	// The authored fields reach the model; unset clears min/max/step (null) and the unit (empty).
	TEST_FUNCTION(authorAnalogAction)
	{
		TEST_START;
		using namespace AnalogAuthoringTestHelpers;

		ProjectSession session;
		const QString part = authorDimmer(session);
		TEST_ASSERT(!part.isEmpty());
		const ActionDecl* position = positionOf(session, part);
		TEST_ASSERT(position != nullptr);
		if (!position)
			return;
		TEST_ASSERT(position->type == ActionType::Analog);
		TEST_ASSERT(position->minimum && *position->minimum == 10.0);
		TEST_ASSERT(position->maximum && *position->maximum == 60.0);
		TEST_ASSERT(position->step && *position->step == 2.5);
		TEST_COMPARE(position->unit, QString("%"));
		TEST_COMPARE(localized(position->label, "de"), QString("Dimmer"));
		TEST_COMPARE(int(position->defaultBinding.size()), 2);
		if (position->defaultBinding.size() == 2)
		{
			TEST_ASSERT(position->defaultBinding[0].kind == ActionSource::Kind::Mouse);
			TEST_ASSERT(position->defaultBinding[1].kind == ActionSource::Kind::Key);
			TEST_COMPARE(position->defaultBinding[1].key, QString("PgUp"));
			TEST_COMPARE(position->defaultBinding[1].keyDown, QString("PgDown"));
		}
		const ParameterDecl* resistance = partOf(session, part)->parameter(QStringLiteral("resistance"));
		TEST_ASSERT(resistance && resistance->tunable);

		// null clears the step, an empty unit clears the unit; the file drops both keys.
		TEST_ASSERT(setPosition(session, part, { { "step", QVariant::fromValue(nullptr) }, { "unit", "" } }).ok);
		position = positionOf(session, part);
		TEST_ASSERT(position && !position->step && position->unit.isEmpty() && position->maximum && *position->maximum == 60.0);
		QJsonObject action;
		for (const QJsonValue& value : storedRecord(bytesOf(session), part)["actions"].toArray())
			if (value.toObject()["key"].toString() == kPosition)
				action = value.toObject();
		TEST_ASSERT(!action.contains("step") && !action.contains("unit") && action["max"].toDouble() == 60.0 && action["type"].toString() == "analog");
		const QJsonArray sources = action["default"].toArray();
		TEST_ASSERT(sources.size() == 2 && sources[1].toObject()["keyDown"].toString() == "PgDown");
	}

	// Each authoring command is one undo step labelled with its id; undo gives the bytes before.
	TEST_FUNCTION(oneUndoStepEach)
	{
		TEST_START;
		using namespace AnalogAuthoringTestHelpers;

		ProjectSession session;
		const QString part = authorDimmer(session);
		TEST_ASSERT(!part.isEmpty());
		const auto oneStep = [&](const QString& command, const std::function<CommandResult()>& run) {
			const QByteArray before = bytesOf(session);
			const int index = session.undoStack().index();
			const bool ok = run().ok;
			const bool one = session.undoStack().index() == index + 1 && session.undoStack().text(index) == command;
			const bool changed = bytesOf(session) != before;
			const bool undone = session.run(QStringLiteral("edit.undo")).ok && bytesOf(session) == before;
			return ok && one && changed && undone;
		};
		TEST_ASSERT(oneStep(QStringLiteral("definition.setActions"), [&]() { return setPosition(session, part, { { "min", 0 }, { "max", 100 }, { "step", 5 } }); }));
		TEST_ASSERT(oneStep(QStringLiteral("definition.setActions"),
							[&]() { return setPosition(session, part, { { "default", QVariantList{ source("key", "Up", "Down") } } }); }));
		TEST_ASSERT(oneStep(QStringLiteral("definition.setParameters"), [&]() { return setTunable(session, part, QStringLiteral("resistance"), false); }));
		TEST_ASSERT(oneStep(QStringLiteral("definition.setParameters"), [&]() { return setTunable(session, part, QStringLiteral("capacitance"), true); }));
	}

	// Every refusal names its code, adds no undo step and leaves the bytes.
	TEST_FUNCTION(refusals)
	{
		TEST_START;
		using namespace AnalogAuthoringTestHelpers;
		using CommandTestHelpers::firstCode;

		ProjectSession session;
		const QString part = authorDimmer(session);
		TEST_ASSERT(!part.isEmpty());
		const QString contact = session.run(QStringLiteral("part.new"), { { "name", "Key contact" }, { "behaviour", "Contact" } }).data.toString();
		TEST_ASSERT(!contact.isEmpty());
		const QByteArray before = bytesOf(session);
		const int steps = session.undoStack().index();
		const auto refused = [&](const CommandResult& result, const QString& code, const QStringList& arguments = {}) {
			const bool same = bytesOf(session) == before && session.undoStack().index() == steps;
			const bool named = !result.ok && firstCode(result) == code;
			const bool args = arguments.isEmpty() || (!result.diagnostics.empty() && result.diagnostics.front().arguments == arguments);
			if (!(same && named && args))
				std::cout << "  " << code.toStdString() << ": got " << firstCode(result).toStdString() << " "
						  << (result.diagnostics.empty() ? std::string() : result.diagnostics.front().arguments.join(' ').toStdString()) << "\n";
			return same && named && args;
		};
		TEST_ASSERT(refused(setPosition(session, part, { { "min", 5 }, { "max", 5 } }), "edit.badAnalogRange", { "position", "5", "5" }));
		TEST_ASSERT(refused(setPosition(session, part, { { "min", 70 } }), "edit.badAnalogRange", { "position", "70", "60" }));
		TEST_ASSERT(refused(setPosition(session, part, { { "max", QVariant::fromValue(nullptr) }, { "min", 2 } }), "edit.badAnalogRange", { "position", "2", "2" }));
		TEST_ASSERT(refused(setPosition(session, part, { { "step", 0 } }), "edit.badAnalogStep", { "position", "0", "50" }));
		TEST_ASSERT(refused(setPosition(session, part, { { "step", -1 } }), "edit.badAnalogStep"));
		TEST_ASSERT(refused(setPosition(session, part, { { "step", 50.5 } }), "edit.badAnalogStep", { "position", "50.5", "50" }));
		TEST_ASSERT(refused(setPosition(session, part, { { "default", QVariantList{ source("key", "F7", "F7") } } }), "edit.badKeyPair", { "position", "F7" }));
		TEST_ASSERT(refused(setPosition(session, part, { { "type", "boolean" } }), "edit.actionType", { "position", "Passive", "boolean" }));
		TEST_ASSERT(refused(setPosition(session, part, { { "min", "ten" } }), "command.badArgument"));
		TEST_ASSERT(refused(setPosition(session, part, { { "type", "dial" } }), "command.badArgument"));
		TEST_ASSERT(refused(setPosition(session, part, { { "default", QVariantList{ source("mouse", nullptr, "Down") } } }), "command.badArgument"));
		const auto contactAction = [&](const QVariantMap& fields) {
			QVariantMap record = fields;
			record.insert(QStringLiteral("key"), QStringLiteral("switchManual"));
			return session.run(QStringLiteral("definition.setActions"), { { "definition", contact }, { "actions", QVariantList{ record } } });
		};
		TEST_ASSERT(refused(contactAction({ { "unit", "V" } }), "edit.notAnalogAction", { "switchManual" }));
		TEST_ASSERT(refused(contactAction({ { "max", 10 } }), "edit.notAnalogAction"));
		TEST_ASSERT(refused(contactAction({ { "default", QVariantList{ source("key", "F5", "F6") } } }), "edit.notAnalogAction"));
		TEST_ASSERT(refused(contactAction({ { "type", "analog" } }), "edit.actionType", { "switchManual", "Contact", "analog" }));
		// The boolean action keeps working as before: type boolean (its own) and a plain key are taken.
		TEST_ASSERT(contactAction({ { "type", "boolean" }, { "default", QVariantList{ source("key", "F5") } } }).ok);
	}

	// Saved and read back the authored project writes the same bytes; it compiles with the range, the starting value
	// (the minimum) and the tunable keys.
	TEST_FUNCTION(roundTripAndCompile)
	{
		TEST_START;
		using namespace AnalogAuthoringTestHelpers;

		ProjectSession session;
		const QString part = authorDimmer(session);
		TEST_ASSERT(!part.isEmpty());
		const Id placed = session.run(QStringLiteral("edit.place"), { { "definition", part }, { "x", 10 }, { "y", 10 } }).data.toULongLong();
		TEST_ASSERT(placed != 0);
		const QByteArray written = bytesOf(session);
		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, read, error), error.code.toStdString());
		TEST_ASSERT(writeProject(read) == written);
		const QJsonObject stored = storedRecord(written, part);
		QJsonObject resistance;
		for (const QJsonValue& value : stored["parameters"].toArray())
			if (value.toObject()["key"].toString() == "resistance")
				resistance = value.toObject();
		TEST_ASSERT(resistance["tunable"].toBool());
		int tunableKeys = 0;
		for (const QJsonValue& value : stored["parameters"].toArray())
			tunableKeys += value.toObject().contains("tunable") ? 1 : 0;
		TEST_COMPARE(tunableKeys, 1);	// only the one set

		const std::shared_ptr<const RuntimeModel> model = compile(read, read.root).model;
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		const RuntimeModel::Component* dimmer = nullptr;
		for (const RuntimeModel::Component& component : model->components)
			if (!component.path.empty() && component.path.back() == placed)
				dimmer = &component;
		TEST_ASSERT(dimmer != nullptr);
		if (!dimmer)
			return;
		TEST_ASSERT(dimmer->analog.count(kPosition) == 1);
		if (dimmer->analog.count(kPosition))
		{
			TEST_COMPARE_F(dimmer->analog.at(kPosition).range.minimum, 10.0, 0);
			TEST_COMPARE_F(dimmer->analog.at(kPosition).range.maximum, 60.0, 0);
			TEST_COMPARE_F(dimmer->analog.at(kPosition).range.step, 2.5, 0);
			TEST_COMPARE_F(dimmer->analog.at(kPosition).initial, 10.0, 0);
		}
		TEST_ASSERT(dimmer->tunable == std::vector<QString>{ QStringLiteral("resistance") });
	}

	// Dimmer R1 in series with the lamp P1 on a DC supply: adjust steps `position` by 2.5 within 10..60; the tunable
	// resistance changes the lamp current at once; before it was tunable sim.setParameter refused it.
	TEST_FUNCTION(operableWhileSimulating)
	{
		TEST_START;
		using namespace AnalogAuthoringTestHelpers;

		ProjectSession session;
		const QString part = authorDimmer(session);
		TEST_ASSERT(!part.isEmpty());
		const auto place = [&session](const QString& definition, int x, int y) {
			return Id(session.run(QStringLiteral("edit.place"), { { "definition", definition }, { "x", x }, { "y", y } }).data.toULongLong());
		};
		const auto wire = [&session](const std::vector<QPoint>& points) { return session.run(QStringLiteral("edit.addWire"), { { "points", pointList(points) } }).ok; };
		const Id supply = place(libraryPart("supply"), 0, 10);
		const Id dimmer = place(part, 10, 10);
		const Id lamp = place(libraryPart("lamp"), 20, 10);
		TEST_ASSERT(supply && dimmer && lamp);
		TEST_ASSERT(wire({ { 0, 8 }, { 10, 8 } }));
		TEST_ASSERT(wire({ { 10, 12 }, { 15, 12 }, { 15, 8 }, { 20, 8 } }));
		TEST_ASSERT(wire({ { 20, 12 }, { 20, 16 }, { 0, 16 }, { 0, 12 } }));
		const QString r = tagOf(session, dimmer);
		const QString p = tagOf(session, lamp);
		TEST_ASSERT_M(r.startsWith(QLatin1Char('R')), r.toStdString());
		const auto value = [&](const QString& signal) { return signalOf(session, signal).toDouble(); };
		const auto advance = [&]() { return session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok; };

		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(advance());
		TEST_COMPARE_F(value(r + QStringLiteral(".position")), 10.0, 0);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", r + QStringLiteral(".position") }, { "kind", "adjust" }, { "steps", 3 } }).ok);
		TEST_ASSERT(advance());
		TEST_COMPARE_F(value(r + QStringLiteral(".position")), 17.5, 1e-12);
		TEST_ASSERT(session.run(QStringLiteral("sim.input"), { { "target", r + QStringLiteral(".position") }, { "kind", "adjust" }, { "steps", 100 } }).ok);
		TEST_ASSERT(advance());
		TEST_COMPARE_F(value(r + QStringLiteral(".position")), 60.0, 0);
		const double before = value(p + QStringLiteral(".X1.i"));
		TEST_ASSERT_M(std::abs(before) > 1e-9, std::to_string(before));
		TEST_ASSERT(session.run(QStringLiteral("sim.setParameter"), { { "target", r }, { "key", "resistance" }, { "value", 1000.0 } }).ok);
		TEST_ASSERT(advance());
		const double after = value(p + QStringLiteral(".X1.i"));
		TEST_ASSERT_M(std::abs(after) < std::abs(before) - 1e-9, std::to_string(before) + " -> " + std::to_string(after));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);

		// Not tunable: refused while running.
		TEST_ASSERT(setTunable(session, part, QStringLiteral("resistance"), false).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_COMPARE(CommandTestHelpers::firstCode(session.run(QStringLiteral("sim.setParameter"), { { "target", r }, { "key", "resistance" }, { "value", 10.0 } })),
					 QString("sim.notTunable"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// A record without the new fields (as the editor's label edit sends) keeps them; a part whose analog fields are
	// never set writes no new keys.
	TEST_FUNCTION(untouchedFieldsStay)
	{
		TEST_START;
		using namespace AnalogAuthoringTestHelpers;

		ProjectSession session;
		const QString part = authorDimmer(session);
		TEST_ASSERT(!part.isEmpty());
		const QJsonObject authored = storedRecord(bytesOf(session), part);
		TEST_ASSERT(setPosition(session, part, { { "label", QVariantMap{ { "en", "Brightness" } } } }).ok);
		QJsonObject relabelled = storedRecord(bytesOf(session), part);
		const auto positionRecord = [](const QJsonObject& record) {
			for (const QJsonValue& value : record["actions"].toArray())
				if (value.toObject()["key"].toString() == "position")
					return value.toObject();
			return QJsonObject();
		};
		QJsonObject action = positionRecord(relabelled);
		TEST_COMPARE(action["label"].toObject()["en"].toString(), QString("Brightness"));
		action.remove("label");
		QJsonObject original = positionRecord(authored);
		original.remove("label");
		TEST_ASSERT(action == original);

		// A Load part has no analog action: no analog key in its record.
		const QString load = session.run(QStringLiteral("part.new"), { { "name", "Plain load" }, { "behaviour", "Load" } }).data.toString();
		const QByteArray text = QJsonDocument(storedRecord(bytesOf(session), load)).toJson();
		for (const char* key : { "\"keyDown\"", "\"step\"", "\"analog\"" })
			TEST_ASSERT_M(!text.contains(key), key);
	}

	// edit.setAnalogValue: one undo step; the value is saved ("analog") and read back; compile and the simulation start
	// from it; out of range, a boolean action and an unknown key are refused without a change; without value the
	// instance starts at the minimum again and writes no "analog" key.
	TEST_FUNCTION(startValue)
	{
		TEST_START;
		using namespace AnalogAuthoringTestHelpers;
		using CommandTestHelpers::firstCode;

		ProjectSession session;
		const QString part = authorDimmer(session);
		TEST_ASSERT(!part.isEmpty());
		const Id dimmer = Id(session.run(QStringLiteral("edit.place"), { { "definition", part }, { "x", 10 }, { "y", 10 } }).data.toULongLong());
		const Id contact = Id(session.run(QStringLiteral("edit.place"), { { "definition", libraryPart("pb_no") }, { "x", 30 }, { "y", 10 } }).data.toULongLong());
		TEST_ASSERT(dimmer && contact);
		const QString r = tagOf(session, dimmer);
		const QByteArray plain = bytesOf(session);
		TEST_ASSERT(!plain.contains("\"analog\": {"));
		const auto set = [&](Id instance, const QString& key, const QVariant& value) {
			QVariantMap args{ { "instance", qulonglong(instance) }, { "key", key } };
			if (value.isValid())
				args.insert(QStringLiteral("value"), value);
			return session.run(QStringLiteral("edit.setAnalogValue"), args);
		};

		const int index = session.undoStack().index();
		TEST_ASSERT(set(dimmer, kPosition, 35.0).ok);
		TEST_COMPARE(session.undoStack().index(), index + 1);
		TEST_COMPARE(session.undoStack().text(index), QString("edit.setAnalogValue"));
		const Instance* instance = session.context().project.definition(session.context().block)->instance(dimmer);
		TEST_ASSERT(instance && instance->analogValues.count(kPosition) && instance->analogValues.at(kPosition) == 35.0);
		const QByteArray written = bytesOf(session);
		TEST_ASSERT(written.contains("\"analog\": {"));
		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, read, error), error.code.toStdString());
		TEST_ASSERT(writeProject(read) == written);

		// Refusals change nothing.
		const auto refused = [&](const CommandResult& result, const QString& code, const QStringList& arguments = {}) {
			const bool same = bytesOf(session) == written && session.undoStack().index() == index + 1;
			const bool named = code.isEmpty() ? !result.ok : (!result.ok && firstCode(result) == code);
			const bool args = arguments.isEmpty() || (!result.diagnostics.empty() && result.diagnostics.front().arguments == arguments);
			if (!(same && named && args))
				std::cout << "  " << code.toStdString() << ": got " << firstCode(result).toStdString() << " "
						  << (result.diagnostics.empty() ? std::string() : result.diagnostics.front().arguments.join(' ').toStdString()) << "\n";
			return same && named && args;
		};
		TEST_ASSERT(refused(set(dimmer, kPosition, 70.0), "edit.analogOutOfRange", { "position", "70", "10", "60" }));
		TEST_ASSERT(refused(set(dimmer, kPosition, 5.0), "edit.analogOutOfRange", { "position", "5", "10", "60" }));
		TEST_ASSERT(refused(set(contact, QStringLiteral("switchManual"), 1.0), "edit.notAnalogAction", { "switchManual" }));
		TEST_ASSERT(refused(set(dimmer, QStringLiteral("nope"), 20.0), QString()));
		// Both at once: the contact refuses, the dimmer keeps its value.
		TEST_ASSERT(refused(session.run(QStringLiteral("edit.setAnalogValue"), { { "instance", QVariantList{ qulonglong(dimmer), qulonglong(contact) } }, { "key", kPosition }, { "value", 20.0 } }), QString()));

		// The simulation starts from the value.
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok);
		TEST_COMPARE_F(signalOf(session, r + QStringLiteral(".position")).toDouble(), 35.0, 0);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);

		// Without value: the minimum again, no "analog" key.
		TEST_ASSERT(set(dimmer, kPosition, QVariant()).ok);
		TEST_ASSERT(bytesOf(session) == plain);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == written);
	}
};

TEST_INSTANTIATE(TST_analogAuthoring);
