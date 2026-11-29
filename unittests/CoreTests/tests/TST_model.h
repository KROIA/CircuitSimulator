// @file TST_model.h
// @brief Tests of the model: ids and hard invariants, placeholders, connectivity, terminal designations (the
// sequential numbering of manual devices, T-216).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"

namespace ModelTestHelpers
{
	using namespace CircuitSimulator;

	inline PinDecl pinAt(const QString& name, int x, int y, const QString& designation = {})
	{
		PinDecl pin;
		pin.name = name;
		pin.position = QPoint(x, y);
		pin.designation = designation;
		return pin;
	}

	// Adds a part to the project; `pinIds` receives the ids of its pins.
	inline QUuid addPart(Project& project, const QString& behaviour, const std::vector<PinDecl>& pins,
						 const std::vector<ParameterDecl>& parameters, std::vector<Id>* pinIds = nullptr)
	{
		Definition part(Definition::Kind::Part);
		part.behaviour = behaviour;
		part.parameters = parameters;
		for (const PinDecl& pin : pins)
		{
			const Id id = part.addPin(pin);
			if (pinIds)
				pinIds->push_back(id);
		}
		project.addDefinition(part);
		return part.id();
	}

	inline Instance instanceOf(const QUuid& definition, int x, int y, int rotation = 0, bool mirrored = false)
	{
		Instance instance;
		instance.definition = definition;
		instance.position = QPoint(x, y);
		instance.rotation = rotation;
		instance.mirrored = mirrored;
		return instance;
	}

	inline Wire wireThrough(const std::vector<QPoint>& points)
	{
		Wire wire;
		wire.points = points;
		return wire;
	}

	// Index of the net that holds the pin or the wire; -1 when none.
	inline int netOf(const std::vector<Net>& nets, PinRef pin)
	{
		for (std::size_t n = 0; n < nets.size(); ++n)
			for (const PinRef& p : nets[n].pins)
				if (p == pin)
					return int(n);
		return -1;
	}

	inline int netOfWire(const std::vector<Net>& nets, Id wire)
	{
		for (std::size_t n = 0; n < nets.size(); ++n)
			for (Id w : nets[n].wires)
				if (w == wire)
					return int(n);
		return -1;
	}
}

class TST_model : public UnitTest::Test
{
	TEST_CLASS(TST_model)
public:
	TST_model()
		: Test("TST_model")
	{
		ADD_TEST(TST_model::idsFromOneCounter);
		ADD_TEST(TST_model::hardInvariantsRefused);
		ADD_TEST(TST_model::missingDefinitionKeptAsPlaceholder);
		ADD_TEST(TST_model::pinPositionFollowsRotationAndMirror);
		ADD_TEST(TST_model::connectivity);
		ADD_TEST(TST_model::automaticTerminals);
		ADD_TEST(TST_model::manualTerminals);
		ADD_TEST(TST_model::terminalOverrides);
	}

private:
	TEST_FUNCTION(idsFromOneCounter)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;

		Definition block(Definition::Kind::Block);
		const Id sheet = block.addSheet("Main");
		const Id device = block.addDevice("K1");
		const Id instance = block.addInstance(sheet, instanceOf(QUuid::createUuid(), 0, 0));
		const Id wire = block.addWire(sheet, wireThrough({ QPoint(0, 0), QPoint(1, 0) }));
		TEST_COMPARE(sheet, Id(1));
		TEST_COMPARE(device, Id(2));
		TEST_COMPARE(instance, Id(3));
		TEST_COMPARE(wire, Id(4));
		TEST_COMPARE(block.nextId(), Id(5));

		// An explicit unused id is taken and raises the counter.
		TEST_COMPARE(block.addDevice("K2", 10), Id(10));
		TEST_COMPARE(block.nextId(), Id(11));

		// Numbers are never reused.
		TEST_ASSERT(block.remove(wire));
		TEST_ASSERT(block.wire(wire) == nullptr);
		TEST_COMPARE(block.addWire(sheet, wireThrough({ QPoint(2, 0) })), Id(11));

		// A restored counter only goes up.
		block.setNextId(3);
		TEST_COMPARE(block.nextId(), Id(12));
		block.setNextId(20);
		TEST_COMPARE(block.addDevice("K3"), Id(20));
	}

	TEST_FUNCTION(hardInvariantsRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;

		Project project;
		const QUuid partId = addPart(project, "Load", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, {});

		Definition block(Definition::Kind::Block);
		const Id sheet = block.addSheet("Main");
		const Id k1 = block.addDevice("K1");
		const Id lamp = block.addInstance(sheet, instanceOf(partId, 0, 0));
		const Id wire = block.addWire(sheet, wireThrough({ QPoint(0, 2), QPoint(0, 5) }));
		const Id next = block.nextId();

		// Unique ids: a used id is refused for every kind of element, and a refusal takes no number.
		TEST_COMPARE(block.addDevice("K2", k1), Id(0));
		TEST_COMPARE(block.addWire(sheet, wireThrough({}), lamp), Id(0));
		TEST_COMPARE(block.addInstance(sheet, instanceOf(partId, 4, 0), sheet), Id(0));
		TEST_COMPARE(block.addSheet("Second", wire), Id(0));
		TEST_COMPARE(block.nextId(), next);

		// Kinds: pins only on parts, sheets and devices only on blocks; elements only on existing sheets.
		Definition part(Definition::Kind::Part);
		TEST_COMPARE(part.addSheet("Main"), Id(0));
		TEST_COMPARE(part.addDevice("K1"), Id(0));
		TEST_COMPARE(block.addPin(pinAt("1", 0, 0)), Id(0));
		TEST_COMPARE(block.addWire(99, wireThrough({})), Id(0));
		TEST_COMPARE(block.addInstance(k1, instanceOf(partId, 0, 0)), Id(0));

		// The device belongs to the same block.
		TEST_ASSERT(block.setDevice(lamp, k1));
		TEST_COMPARE(block.instance(lamp)->device(), k1);
		TEST_ASSERT(!block.setDevice(lamp, 77));		// no such element here
		TEST_ASSERT(!block.setDevice(lamp, wire));	// not a device
		TEST_ASSERT(!block.setDevice(99, k1));		// no such instance
		TEST_COMPARE(block.instance(lamp)->device(), k1);

		Definition other(Definition::Kind::Block);
		const Id otherSheet = other.addSheet("Main");
		const Id foreignDevice = other.addDevice("Q1", 50);
		const Id foreign = other.addInstance(otherSheet, instanceOf(partId, 0, 0));
		TEST_ASSERT(other.setDevice(foreign, foreignDevice));
		TEST_COMPARE(block.addInstance(sheet, *other.instance(foreign)), Id(0));	// pasted with a device of another block

		// A device in use is not removed.
		TEST_ASSERT(!block.remove(k1));
		TEST_ASSERT(block.setDevice(lamp, 0));
		TEST_ASSERT(block.remove(k1));
		TEST_ASSERT(block.device(k1) == nullptr);

		// Definition ids are unique in the project.
		TEST_ASSERT(project.addDefinition(block));
		TEST_ASSERT(!project.addDefinition(block));
		TEST_ASSERT(!project.addDefinition(Definition(Definition::Kind::Block, QUuid())));
		TEST_COMPARE(project.definitions().size(), std::size_t(2));
	}

	TEST_FUNCTION(missingDefinitionKeptAsPlaceholder)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;

		Project project;
		Definition block(Definition::Kind::Block);
		const Id sheet = block.addSheet("Main");
		const Id device = block.addDevice("X1");
		Instance unknown = instanceOf(QUuid::createUuid(), 3, 4, 90);
		unknown.parameters["ratedVoltage"] = 24.0;
		const Id placeholder = block.addInstance(sheet, unknown);
		TEST_ASSERT(placeholder != 0);
		TEST_ASSERT(block.setDevice(placeholder, device));
		TEST_ASSERT(project.definition(unknown.definition) == nullptr);

		// Data untouched.
		const Instance* kept = block.instance(placeholder);
		TEST_ASSERT(kept->definition == unknown.definition);
		TEST_ASSERT(kept->position == QPoint(3, 4));
		TEST_COMPARE(kept->rotation, 90);
		TEST_ASSERT(std::get<double>(kept->parameters.at("ratedVoltage")) == 24.0);

		// It has no pins: connectivity and designations still work around it.
		const Id wire = block.addWire(sheet, wireThrough({ QPoint(3, 4), QPoint(3, 8) }));
		const std::vector<Net> nets = block.nets(project);
		TEST_COMPARE(nets.size(), std::size_t(1));
		TEST_COMPARE(nets[0].pins.size(), std::size_t(0));
		TEST_COMPARE(nets[0].wires.front(), wire);
		TEST_ASSERT(block.terminals(project, device).empty());
		TEST_ASSERT(!block.setTerminalOverride(project, { placeholder, 1 }, "A1"));
	}

	TEST_FUNCTION(pinPositionFollowsRotationAndMirror)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;

		const PinDecl pin = pinAt("1", 1, 2);
		TEST_ASSERT(instanceOf({}, 10, 10).pinPosition(pin) == QPoint(11, 12));
		TEST_ASSERT(instanceOf({}, 10, 10, 90).pinPosition(pin) == QPoint(8, 11));
		TEST_ASSERT(instanceOf({}, 10, 10, 180).pinPosition(pin) == QPoint(9, 8));
		TEST_ASSERT(instanceOf({}, 10, 10, 270).pinPosition(pin) == QPoint(12, 9));
		TEST_ASSERT(instanceOf({}, 10, 10, 0, true).pinPosition(pin) == QPoint(9, 12));
		TEST_ASSERT(instanceOf({}, 10, 10, 90, true).pinPosition(pin) == QPoint(8, 9));
	}

	TEST_FUNCTION(connectivity)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;

		Project project;
		std::vector<Id> pinIds;
		const QUuid twoPin = addPart(project, "Load", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, {}, &pinIds);
		const Id top = pinIds[0];
		const Id bottom = pinIds[1];

		Definition block(Definition::Kind::Block);
		const Id sheet = block.addSheet("Main");
		const Id r1 = block.addInstance(sheet, instanceOf(twoPin, 0, 0));
		const Id r2 = block.addInstance(sheet, instanceOf(twoPin, 10, 0));
		const Id r3 = block.addInstance(sheet, instanceOf(twoPin, 20, 0));
		const Id r4 = block.addInstance(sheet, instanceOf(twoPin, 30, 0));
		const Id r5 = block.addInstance(sheet, instanceOf(twoPin, 30, 4));
		// Polyline with bends from r1.top to r2.top.
		const Id w1 = block.addWire(sheet, wireThrough({ QPoint(0, -2), QPoint(0, -5), QPoint(10, -5), QPoint(10, -2) }));
		const Id w2 = block.addWire(sheet, wireThrough({ QPoint(0, 2), QPoint(10, 2) }));
		// T-junction: its end lies inside a segment of w1.
		const Id w3 = block.addWire(sheet, wireThrough({ QPoint(5, -5), QPoint(5, -10) }));
		// Crossing w2 at (3, 2), which is no point of either wire.
		const Id w4 = block.addWire(sheet, wireThrough({ QPoint(3, 0), QPoint(3, 4) }));
		// Passes through both pins of r3 (a pin inside a segment connects, as in the web app).
		const Id w5 = block.addWire(sheet, wireThrough({ QPoint(20, -4), QPoint(20, 4) }));
		// Same coordinates on another sheet: not connected to the first one.
		const Id sheet2 = block.addSheet("Second");
		const Id w6 = block.addWire(sheet2, wireThrough({ QPoint(0, -2), QPoint(0, -5) }));

		const std::vector<Net> nets = block.nets(project);
		TEST_COMPARE(nets.size(), std::size_t(8));
		const int a = netOf(nets, { r1, top });
		TEST_ASSERT(a >= 0);
		TEST_COMPARE(netOf(nets, { r2, top }), a);
		TEST_COMPARE(netOfWire(nets, w1), a);
		TEST_COMPARE(netOfWire(nets, w3), a);

		const int b = netOf(nets, { r1, bottom });
		TEST_ASSERT(b >= 0 && b != a);
		TEST_COMPARE(netOf(nets, { r2, bottom }), b);
		TEST_COMPARE(netOfWire(nets, w2), b);

		const int crossing = netOfWire(nets, w4);
		TEST_ASSERT(crossing != b && crossing != a);
		TEST_COMPARE(nets[std::size_t(crossing)].pins.size(), std::size_t(0));

		TEST_COMPARE(netOf(nets, { r3, top }), netOfWire(nets, w5));
		TEST_COMPARE(netOf(nets, { r3, bottom }), netOfWire(nets, w5));

		// Two pins on the same grid point.
		TEST_COMPARE(netOf(nets, { r4, bottom }), netOf(nets, { r5, top }));
		TEST_ASSERT(netOf(nets, { r4, top }) != netOf(nets, { r4, bottom }));
		TEST_COMPARE(nets[std::size_t(netOf(nets, { r5, bottom }))].pins.size(), std::size_t(1));

		const int other = netOfWire(nets, w6);
		TEST_ASSERT(other != a);
		TEST_COMPARE(nets[std::size_t(other)].pins.size(), std::size_t(0));
	}

	TEST_FUNCTION(automaticTerminals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;

		Project project;
		const ParameterDecl normallyOpen{ "normallyOpen", true, Exposure::ReadOnly };
		const ParameterDecl normallyClosed{ "normallyOpen", false, Exposure::ReadOnly };
		std::vector<Id> coilPins, contactPins, mainPins;
		const QUuid coil = addPart(project, "Coil", { pinAt("A1", 0, -2, "A1"), pinAt("A2", 0, 2, "A2") },
			{ { "timing", QString("none"), Exposure::Hidden } }, &coilPins);
		const QUuid timer = addPart(project, "Coil", { pinAt("A1", 0, -2, "A1"), pinAt("A2", 0, 2, "A2") },
			{ { "timing", QString("on-delay"), Exposure::Hidden } });
		const QUuid no = addPart(project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, { normallyOpen }, &contactPins);
		const QUuid nc = addPart(project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, { normallyClosed });
		const QUuid main3 = addPart(project, "Contact",
			{ pinAt("1", -2, -2, "1"), pinAt("2", -2, 2, "2"), pinAt("3", 0, -2, "3"),
			  pinAt("4", 0, 2, "4"), pinAt("5", 2, -2, "5"), pinAt("6", 2, 2, "6") }, { normallyOpen }, &mainPins);

		Definition block(Definition::Kind::Block);
		const Id sheet = block.addSheet("Main");
		auto place = [&](const QUuid& part, Id device)
		{
			const Id id = block.addInstance(sheet, instanceOf(part, 0, 0));
			block.setDevice(id, device);
			return id;
		};
		auto shown = [&](Id instance, std::size_t pinIndex)
		{
			return block.terminal(project, { instance, contactPins[pinIndex] });
		};

		// Relay K1: coil keeps its defaults, main contacts keep 1-6, aux contacts are numbered in placement order.
		const Id k1 = block.addDevice("K1");
		const Id k1Coil = place(coil, k1);
		const Id k1No = place(no, k1);
		const Id k1Nc = place(nc, k1);
		const Id k1Main = place(main3, k1);
		const Id k1No2 = place(no, k1);
		TEST_COMPARE(block.terminal(project, { k1Coil, coilPins[0] }), QString("A1"));
		TEST_COMPARE(block.terminal(project, { k1Coil, coilPins[1] }), QString("A2"));
		TEST_COMPARE(shown(k1No, 0), QString("13"));
		TEST_COMPARE(shown(k1No, 1), QString("14"));
		TEST_COMPARE(shown(k1Nc, 0), QString("21"));
		TEST_COMPARE(shown(k1Nc, 1), QString("22"));
		TEST_COMPARE(block.terminal(project, { k1Main, mainPins[5] }), QString("6"));
		TEST_COMPARE(shown(k1No2, 0), QString("33"));
		TEST_COMPARE(shown(k1No2, 1), QString("34"));
		TEST_COMPARE(block.terminals(project, k1).size(), std::size_t(14));

		// A timer drives K2: NO 7-8, NC 5-6.
		const Id k2 = block.addDevice("K2");
		place(timer, k2);
		const Id k2No = place(no, k2);
		const Id k2Nc = place(nc, k2);
		TEST_COMPARE(shown(k2No, 0), QString("17"));
		TEST_COMPARE(shown(k2No, 1), QString("18"));
		TEST_COMPARE(shown(k2Nc, 0), QString("25"));
		TEST_COMPARE(shown(k2Nc, 1), QString("26"));

		// An NC contact alone on a device without a driver shows 11-12, as in the web app (a pushbutton, a manual
		// driver, shows 1-2 since T-216: manualTerminals).
		const Id s1 = block.addDevice("S1");
		const Id button = place(nc, s1);
		TEST_COMPARE(shown(button, 0), QString("11"));
		TEST_COMPARE(shown(button, 1), QString("12"));

		// An unbound contact has no designation.
		const Id unbound = place(no, 0);
		TEST_COMPARE(shown(unbound, 0), QString());
		TEST_COMPARE(shown(unbound, 1), QString());
	}

	TEST_FUNCTION(manualTerminals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;

		// T-216 (Review 3 item 6): a device operated only by hand numbers its poles in order, NO and NC alike;
		// a device with a coil keeps the ordinal scheme (13-14, 21-22).
		Project project;
		const ParameterDecl normallyOpen{ "normallyOpen", true, Exposure::ReadOnly };
		const ParameterDecl normallyClosed{ "normallyOpen", false, Exposure::ReadOnly };
		std::vector<Id> coilPins, contactPins;
		auto driver = [&](const QUuid& id, const QString& drives) { project.definition(id)->drives = drives; };
		const QUuid coil = addPart(project, "Coil", { pinAt("A1", 0, -2, "A1"), pinAt("A2", 0, 2, "A2") },
			{ { "timing", QString("none"), Exposure::Hidden } }, &coilPins);
		driver(coil, "energized");
		const QUuid buttonNo = addPart(project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, { normallyOpen }, &contactPins);
		driver(buttonNo, "switchManual");
		const QUuid buttonNc = addPart(project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, { normallyClosed });
		driver(buttonNc, "switchManual");
		const QUuid no = addPart(project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, { normallyOpen });
		const QUuid nc = addPart(project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, { normallyClosed });

		Definition block(Definition::Kind::Block);
		const Id sheet = block.addSheet("Main");
		auto place = [&](const QUuid& part, Id device)
		{
			const Id id = block.addInstance(sheet, instanceOf(part, 0, 0));
			block.setDevice(id, device);
			return id;
		};
		auto shown = [&](Id instance, std::size_t pinIndex)
		{
			return block.terminal(project, { instance, contactPins[pinIndex] });
		};

		// A pushbutton NO alone: 1-2 (was 13-14).
		const Id s1 = block.addDevice("S1");
		const Id s1No = place(buttonNo, s1);
		TEST_COMPARE(shown(s1No, 0), QString("1"));
		TEST_COMPARE(shown(s1No, 1), QString("2"));

		// A manual NO and NC on one device: 1-2 then 3-4, in placement order; a follower bound to the device continues.
		const Id s2 = block.addDevice("S2");
		const Id s2No = place(buttonNo, s2);
		const Id s2Nc = place(buttonNc, s2);
		const Id s2Follower = place(nc, s2);
		TEST_COMPARE(shown(s2No, 0), QString("1"));
		TEST_COMPARE(shown(s2No, 1), QString("2"));
		TEST_COMPARE(shown(s2Nc, 0), QString("3"));
		TEST_COMPARE(shown(s2Nc, 1), QString("4"));
		TEST_COMPARE(shown(s2Follower, 0), QString("5"));
		TEST_COMPARE(shown(s2Follower, 1), QString("6"));

		// A manual designation is skipped by the sequence (set before the NC joins: a number the device shows is refused).
		const Id s3 = block.addDevice("S3");
		const Id s3No = place(buttonNo, s3);
		TEST_ASSERT(block.setTerminalOverride(project, { s3No, contactPins[1] }, "3"));
		const Id s3Nc = place(buttonNc, s3);
		TEST_COMPARE(shown(s3No, 0), QString("1"));
		TEST_COMPARE(shown(s3No, 1), QString("3"));
		TEST_COMPARE(shown(s3Nc, 0), QString("5"));
		TEST_COMPARE(shown(s3Nc, 1), QString("6"));

		// A coil drives K1: its contacts keep 13-14 and 21-22.
		const Id k1 = block.addDevice("K1");
		place(coil, k1);
		const Id k1No = place(no, k1);
		const Id k1Nc = place(nc, k1);
		TEST_COMPARE(shown(k1No, 0), QString("13"));
		TEST_COMPARE(shown(k1No, 1), QString("14"));
		TEST_COMPARE(shown(k1Nc, 0), QString("21"));
		TEST_COMPARE(shown(k1Nc, 1), QString("22"));

		// A coil and a manual driver on one device: the coil wins, the ordinal scheme stays.
		const Id k2 = block.addDevice("K2");
		place(coil, k2);
		const Id k2Button = place(buttonNo, k2);
		const Id k2Nc = place(nc, k2);
		TEST_COMPARE(shown(k2Button, 0), QString("13"));
		TEST_COMPARE(shown(k2Button, 1), QString("14"));
		TEST_COMPARE(shown(k2Nc, 0), QString("21"));
		TEST_COMPARE(shown(k2Nc, 1), QString("22"));

		// Contacts without any driver keep the ordinal scheme (11-12, as in the web app).
		const Id f1 = block.addDevice("F1");
		const Id f1Nc = place(nc, f1);
		TEST_COMPARE(shown(f1Nc, 0), QString("11"));
		TEST_COMPARE(shown(f1Nc, 1), QString("12"));
	}

	TEST_FUNCTION(terminalOverrides)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;

		Project project;
		std::vector<Id> coilPins, contactPins;
		const QUuid coil = addPart(project, "Coil", { pinAt("A1", 0, -2, "A1"), pinAt("A2", 0, 2, "A2") },
			{ { "timing", QString("none"), Exposure::Hidden } }, &coilPins);
		const QUuid no = addPart(project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) },
			{ { "normallyOpen", true, Exposure::ReadOnly } }, &contactPins);
		const QUuid nc = addPart(project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) },
			{ { "normallyOpen", false, Exposure::ReadOnly } });

		Definition block(Definition::Kind::Block);
		const Id sheet = block.addSheet("Main");
		const Id k1 = block.addDevice("K1");
		auto place = [&](const QUuid& part, Id device)
		{
			const Id id = block.addInstance(sheet, instanceOf(part, 0, 0));
			block.setDevice(id, device);
			return id;
		};
		auto shown = [&](Id instance, std::size_t pinIndex)
		{
			return block.terminal(project, { instance, contactPins[pinIndex] });
		};
		const Id coilId = place(coil, k1);
		const Id first = place(no, k1);
		const Id second = place(nc, k1);

		// A pin of the same device already shows it: refused.
		TEST_ASSERT(!block.setTerminalOverride(project, { first, contactPins[0] }, "21"));
		TEST_ASSERT(!block.setTerminalOverride(project, { first, contactPins[0] }, "A1"));
		TEST_ASSERT(!block.setTerminalOverride(project, { first, 99 }, "43"));	// no such pin
		TEST_COMPARE(shown(first, 0), QString("13"));

		// Accepted override; the other pin of the pole keeps its automatic number.
		TEST_ASSERT(block.setTerminalOverride(project, { first, contactPins[0] }, "43"));
		TEST_COMPARE(shown(first, 0), QString("43"));
		TEST_COMPARE(shown(first, 1), QString("14"));
		TEST_ASSERT(block.setTerminalOverride(project, { coilId, coilPins[0] }, "X1"));
		TEST_COMPARE(block.terminal(project, { coilId, coilPins[0] }), QString("X1"));

		// Empty removes the override.
		TEST_ASSERT(block.setTerminalOverride(project, { first, contactPins[0] }, QString()));
		TEST_COMPARE(shown(first, 0), QString("13"));

		// Automatic numbers skip ordinals that collide with a manual designation.
		const Id manual = place(no, 0);
		TEST_ASSERT(block.setTerminalOverride(project, { manual, contactPins[0] }, "13"));	// unbound: nothing to collide with
		TEST_ASSERT(block.setTerminalOverride(project, { manual, contactPins[1] }, "14"));
		TEST_COMPARE(shown(manual, 0), QString("13"));
		TEST_ASSERT(block.setDevice(manual, k1));
		TEST_COMPARE(shown(manual, 0), QString("13"));
		TEST_COMPARE(shown(manual, 1), QString("14"));
		TEST_COMPARE(shown(first, 0), QString("23"));
		TEST_COMPARE(shown(first, 1), QString("24"));
		TEST_COMPARE(shown(second, 0), QString("31"));
		TEST_COMPARE(shown(second, 1), QString("32"));

		// A collision that arrives by binding is kept (ERC reports it).
		const Id clash = place(no, 0);
		TEST_ASSERT(block.setTerminalOverride(project, { clash, contactPins[0] }, "13"));
		TEST_ASSERT(block.setDevice(clash, k1));
		TEST_COMPARE(shown(clash, 0), QString("13"));
		TEST_COMPARE(shown(manual, 0), QString("13"));
	}
};

TEST_INSTANTIATE(TST_model);
