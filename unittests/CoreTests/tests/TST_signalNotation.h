// @file TST_signalNotation.h
// @brief Tests of the signal notation: text to ids and back, lookup order, unknown and ambiguous names, block levels.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_model.h"

class TST_signalNotation : public UnitTest::Test
{
	TEST_CLASS(TST_signalNotation)
public:
	TST_signalNotation()
		: Test("TST_signalNotation")
	{
		ADD_TEST(TST_signalNotation::textToIdsAndBack);
		ADD_TEST(TST_signalNotation::lookupOrder);
		ADD_TEST(TST_signalNotation::unknownAndAmbiguous);
		ADD_TEST(TST_signalNotation::blockLevels);
		ADD_TEST(TST_signalNotation::caseAndPrefix);
	}

private:
	// Parts and their pin ids, shared by the tests.
	struct Parts
	{
		CircuitSimulator::Project project;
		QUuid coil, no, nc, lamp, button;
		std::vector<CircuitSimulator::Id> coilPins, noPins, ncPins, lampPins, buttonPins;
	};

	static void addParts(Parts& parts)
	{
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;
		const ParameterDecl normallyOpen{ "normallyOpen", true };
		const ParameterDecl normallyClosed{ "normallyOpen", false };
		parts.coil = addPart(parts.project, "Coil", { pinAt("A1", 0, -2, "A1"), pinAt("A2", 0, 2, "A2") }, {}, &parts.coilPins);
		parts.no = addPart(parts.project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, { normallyOpen }, &parts.noPins);
		parts.nc = addPart(parts.project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, { normallyClosed }, &parts.ncPins);
		parts.lamp = addPart(parts.project, "Load", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, {}, &parts.lampPins);
		parts.button = addPart(parts.project, "Contact", { pinAt("1", 0, -2), pinAt("2", 0, 2) }, { normallyOpen }, &parts.buttonPins);
		ActionDecl manual;
		manual.key = "switchManual";
		parts.project.definition(parts.button)->actions.push_back(manual);
	}

	static CircuitSimulator::Id place(CircuitSimulator::Definition& block, CircuitSimulator::Id sheet, const QUuid& definition,
									   CircuitSimulator::Id device, CircuitSimulator::Id id = 0)
	{
		const CircuitSimulator::Id placed = block.addInstance(sheet, ModelTestHelpers::instanceOf(definition, 0, 0), id);
		block.setDevice(placed, device);
		return placed;
	}

	static CircuitSimulator::SignalRef ref(CircuitSimulator::SignalRef::Kind kind, CircuitSimulator::Id device, CircuitSimulator::Id instance,
										   CircuitSimulator::Id pin, const QString& name, std::vector<CircuitSimulator::Id> path = {})
	{
		CircuitSimulator::SignalRef result;
		result.path = std::move(path);
		result.kind = kind;
		result.device = device;
		result.instance = instance;
		result.pin = pin;
		result.name = name;
		return result;
	}

	TEST_FUNCTION(textToIdsAndBack)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using Kind = SignalRef::Kind;

		// Q1: coil A1-A2, NO contact 13-14, NC contact 21-22. Lamp #17 without a tag.
		Parts parts;
		addParts(parts);
		Definition root(Definition::Kind::Block);
		const Id sheet = root.addSheet("Main");
		const Id q1 = root.addDevice("Q1");
		const Id coil = place(root, sheet, parts.coil, q1);
		const Id no = place(root, sheet, parts.no, q1);
		const Id nc = place(root, sheet, parts.nc, q1);
		const Id lamp = place(root, sheet, parts.lamp, 0, 17);
		TEST_COMPARE(lamp, Id(17));
		parts.project.addDefinition(root);
		parts.project.root = root.id();
		const Project& project = parts.project;

		// Text -> ids -> canonical text.
		struct Case
		{
			const char* text;
			SignalRef expected;
			const char* canonical;
		};
		const std::vector<Case> cases = {
			{ "Q1.13", ref(Kind::Potential, 0, no, parts.noPins[0], {}), "Q1.13" },
			{ "Q1.13.u", ref(Kind::Potential, 0, no, parts.noPins[0], {}), "Q1.13" },
			{ "Q1.13.i", ref(Kind::Current, 0, no, parts.noPins[0], {}), "Q1.13.i" },
			{ "Q1.A2", ref(Kind::Potential, 0, coil, parts.coilPins[1], {}), "Q1.A2" },
			{ "Q1.on", ref(Kind::Signal, 0, coil, 0, "on"), "Q1.on" },
			{ "Q1.progress", ref(Kind::Signal, 0, coil, 0, "progress"), "Q1.progress" },
			{ "Q1.actuated", ref(Kind::Command, q1, 0, 0, "actuated"), "Q1.actuated" },
			{ "Q1.13.closed", ref(Kind::Signal, 0, no, 0, "closed"), "Q1.13.closed" },
			{ "Q1.14.closed", ref(Kind::Signal, 0, no, 0, "closed"), "Q1.13.closed" },	// any terminal of the part
			{ "Q1.22.closed", ref(Kind::Signal, 0, nc, 0, "closed"), "Q1.21.closed" },
			{ "Q1.A1.on", ref(Kind::Signal, 0, coil, 0, "on"), "Q1.on" },
			{ "#17.on", ref(Kind::Signal, 0, lamp, 0, "on"), "#17.on" },
			{ "#4.closed", ref(Kind::Signal, 0, no, 0, "closed"), "Q1.13.closed" },		// a tagged part by number
		};
		TEST_COMPARE(no, Id(4));
		for (const Case& c : cases)
		{
			const SignalLookup found = signalFromText(project, root.id(), c.text);
			TEST_ASSERT_M(found.ok(), c.text);
			TEST_ASSERT_M(found.ref == c.expected, c.text);
			TEST_COMPARE(signalToText(project, root.id(), found.ref), QString(c.canonical));
		}

		// Bindings store ids: renaming the device changes only the text.
		const SignalRef terminal = signalFromText(project, root.id(), "Q1.13").ref;
		parts.project.definition(root.id())->device(q1)->tag = "Q5";
		TEST_COMPARE(signalToText(project, root.id(), terminal), QString("Q5.13"));
		TEST_ASSERT(!signalFromText(project, root.id(), "Q1.13").ok());

		// Ids the notation cannot name give empty text: a pin without a designation, unknown ids.
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Potential, 0, lamp, parts.lampPins[0], {})), QString());
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Signal, 0, 99, 0, "on")), QString());
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Command, 99, 0, 0, "actuated")), QString());
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Signal, 0, lamp, 0, "closed")), QString());
		TEST_COMPARE(signalToText(project, QUuid::createUuid(), terminal), QString());
	}

	// D-037: names match case-insensitively, a leading `-` is ignored, ids to text print the stored spelling.
	TEST_FUNCTION(caseAndPrefix)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using Kind = SignalRef::Kind;

		Parts parts;
		addParts(parts);
		Definition root(Definition::Kind::Block);
		const Id sheet = root.addSheet("Main");
		const Id q1 = root.addDevice("Q1");
		const Id coil = place(root, sheet, parts.coil, q1);
		const Id no = place(root, sheet, parts.no, q1);
		const Id button = place(root, sheet, parts.button, root.addDevice("S1"));
		const Id upper = place(root, sheet, parts.coil, root.addDevice("K1"));
		const Id lower = place(root, sheet, parts.coil, root.addDevice("k1"));
		parts.project.addDefinition(root);
		parts.project.root = root.id();
		const Project& project = parts.project;

		const std::vector<std::pair<const char*, SignalRef>> cases = {
			{ "q1.13", ref(Kind::Potential, 0, no, parts.noPins[0], {}) },
			{ "-Q1.13", ref(Kind::Potential, 0, no, parts.noPins[0], {}) },
			{ "-q1.a2", ref(Kind::Potential, 0, coil, parts.coilPins[1], {}) },
			{ "Q1.13.I", ref(Kind::Current, 0, no, parts.noPins[0], {}) },
			{ "Q1.ON", ref(Kind::Signal, 0, coil, 0, "on") },
			{ "q1.ACTUATED", ref(Kind::Command, q1, 0, 0, "actuated") },
			{ "s1.SWITCHMANUAL", ref(Kind::Signal, 0, button, 0, "switchManual") },
		};
		for (const auto& [text, expected] : cases)
		{
			const SignalLookup found = signalFromText(project, root.id(), text);
			TEST_ASSERT_M(found.ok() && found.ref == expected, text);
		}
		TEST_COMPARE(signalToText(project, root.id(), cases[2].second), QString("Q1.A2"));
		TEST_COMPARE(signalToText(project, root.id(), cases[6].second), QString("S1.switchManual"));

		// K1 and k1 are the same name: ambiguous (and an ERC duplicate), so ids to text fall back to the number.
		const SignalLookup both = signalFromText(project, root.id(), "K1.on");
		TEST_ASSERT(!both.ok() && both.diagnostics.front().code == "notation.ambiguousName");
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Signal, 0, lower, 0, "on")), "#" + QString::number(lower) + ".on");
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Signal, 0, upper, 0, "on")), "#" + QString::number(upper) + ".on");
	}

	TEST_FUNCTION(lookupOrder)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using Kind = SignalRef::Kind;

		// K1: a coil whose terminals are overridden to `actuated` and `on`; S1: a pushbutton with the action `switchManual`.
		Parts parts;
		addParts(parts);
		Definition root(Definition::Kind::Block);
		const Id sheet = root.addSheet("Main");
		const Id k1 = root.addDevice("K1");
		const Id s1 = root.addDevice("S1");
		const Id coil = place(root, sheet, parts.coil, k1);
		const Id button = place(root, sheet, parts.button, s1);
		const Id contact = place(root, sheet, parts.no, s1);
		parts.project.addDefinition(root);
		Definition& stored = *parts.project.definition(root.id());
		const Project& project = parts.project;

		// Terminal before device command before part signal.
		TEST_ASSERT(signalFromText(project, root.id(), "K1.actuated").ref == ref(Kind::Command, k1, 0, 0, "actuated"));
		TEST_ASSERT(signalFromText(project, root.id(), "K1.on").ref == ref(Kind::Signal, 0, coil, 0, "on"));
		TEST_ASSERT(stored.setTerminalOverride(project, { coil, parts.coilPins[0] }, "actuated"));
		TEST_ASSERT(stored.setTerminalOverride(project, { coil, parts.coilPins[1] }, "on"));
		TEST_ASSERT(signalFromText(project, root.id(), "K1.actuated").ref == ref(Kind::Potential, 0, coil, parts.coilPins[0], {}));
		TEST_ASSERT(signalFromText(project, root.id(), "K1.on").ref == ref(Kind::Potential, 0, coil, parts.coilPins[1], {}));
		// The shadowed signal is still reachable through the terminal; the command is not.
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Signal, 0, coil, 0, "on")), QString("K1.actuated.on"));
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Command, k1, 0, 0, "actuated")), QString());

		// Action values are signals of the part: the pushbutton's `switchManual`, both contacts' `closed`.
		TEST_ASSERT(signalFromText(project, root.id(), "S1.switchManual").ref == ref(Kind::Signal, 0, button, 0, "switchManual"));
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Signal, 0, contact, 0, "closed")), QString("S1.23.closed"));
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Signal, 0, button, 0, "closed")), QString("S1.13.closed"));
	}

	TEST_FUNCTION(unknownAndAmbiguous)
	{
		TEST_START;
		using namespace CircuitSimulator;

		Parts parts;
		addParts(parts);
		Definition root(Definition::Kind::Block);
		const Id sheet = root.addSheet("Main");
		const Id q1 = root.addDevice("Q1");
		const Id first = place(root, sheet, parts.no, q1);
		const Id second = place(root, sheet, parts.nc, q1);
		const Id k5a = root.addDevice("K5");
		const Id k5b = root.addDevice("K5");	// duplicate tag (an ERC finding, kept by the model)
		place(root, sheet, parts.lamp, 0, 17);
		const Id clash = place(root, sheet, parts.no, 0);
		parts.project.addDefinition(root);
		Definition& stored = *parts.project.definition(root.id());
		const Project& project = parts.project;

		// Code and the name that failed; empty when the lookup did not fail with exactly one error.
		auto failure = [&](const char* text) -> std::pair<QString, QString>
		{
			const SignalLookup found = signalFromText(project, root.id(), text);
			if (found.diagnostics.size() != 1 || !(found.ref == SignalRef()))
				return {};
			const Diagnostic& d = found.diagnostics.front();
			if (d.severity != Diagnostic::Severity::Error || d.arguments.size() != 2 || d.arguments[0] != text)
				return {};
			return { d.code, d.arguments[1] };
		};
		const QString unknown = "notation.unknownName";
		const QString ambiguous = "notation.ambiguousName";

		TEST_ASSERT(failure("Q9.13") == std::make_pair(unknown, QString("Q9")));
		TEST_ASSERT(failure("Q1.99") == std::make_pair(unknown, QString("99")));
		TEST_ASSERT(failure("Q1.13.speed") == std::make_pair(unknown, QString("speed")));
		TEST_ASSERT(failure("Q1.99.closed") == std::make_pair(unknown, QString("99")));
		TEST_ASSERT(failure("Q1.on") == std::make_pair(unknown, QString("on")));
		TEST_ASSERT(failure("#99.on") == std::make_pair(unknown, QString("#99")));
		TEST_ASSERT(failure("#x.on") == std::make_pair(unknown, QString("#x")));
		TEST_ASSERT(failure("#17.closed") == std::make_pair(unknown, QString("closed")));
		TEST_ASSERT(failure("#17.actuated") == std::make_pair(unknown, QString("actuated")));	// no device
		TEST_ASSERT(failure("Q1") == std::make_pair(unknown, QString("Q1")));
		TEST_ASSERT(failure("") == std::make_pair(unknown, QString()));
		TEST_ASSERT(failure("Q1.13.closed.x") == std::make_pair(unknown, QString("Q1.13.closed.x")));
		TEST_ASSERT(failure("A1/Q1.13") == std::make_pair(unknown, QString("A1")));
		TEST_ASSERT(failure("Q1/Q1.13") == std::make_pair(unknown, QString("Q1")));	// a part is not a block level

		// Two parts with the same signal, two devices with the same tag, two pins with the same terminal.
		TEST_ASSERT(failure("Q1.closed") == std::make_pair(ambiguous, QString("closed")));
		TEST_ASSERT(failure("K5.actuated") == std::make_pair(ambiguous, QString("K5")));
		TEST_ASSERT(stored.setTerminalOverride(project, { first, parts.noPins[0] }, "13"));
		TEST_ASSERT(stored.setTerminalOverride(project, { clash, parts.noPins[0] }, "13"));
		TEST_ASSERT(stored.setDevice(clash, q1));
		TEST_ASSERT(failure("Q1.13") == std::make_pair(ambiguous, QString("13")));

		// The ambiguous error points at every candidate.
		const SignalLookup found = signalFromText(project, root.id(), "Q1.closed");
		TEST_COMPARE(found.diagnostics.front().locations.size(), std::size_t(3));
		TEST_COMPARE(found.diagnostics.front().locations[0].definition, root.id());
		TEST_COMPARE(found.diagnostics.front().locations[0].element, first);
		TEST_COMPARE(found.diagnostics.front().locations[1].element, second);
		TEST_COMPARE(found.diagnostics.front().locations[2].element, clash);
		const SignalLookup tags = signalFromText(project, root.id(), "K5.actuated");
		TEST_COMPARE(tags.diagnostics.front().locations[0].element, k5a);
		TEST_COMPARE(tags.diagnostics.front().locations[1].element, k5b);

		// Unknown root definition.
		TEST_ASSERT(!signalFromText(project, QUuid::createUuid(), "Q1.actuated").ok());
	}

	TEST_FUNCTION(blockLevels)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using Kind = SignalRef::Kind;

		// Block "starter": Q2 with a coil and a NO contact 13-14, and a nested block "control" placed as A2 (K1 coil).
		// Root: the starter placed twice, as A1 and A3, and once without a tag.
		Parts parts;
		addParts(parts);
		Definition control(Definition::Kind::Block);
		const Id controlSheet = control.addSheet("Main");
		const Id k1 = control.addDevice("K1");
		const Id controlCoil = place(control, controlSheet, parts.coil, k1);
		parts.project.addDefinition(control);

		Definition starter(Definition::Kind::Block);
		const Id starterSheet = starter.addSheet("Main");
		const Id q2 = starter.addDevice("Q2");
		const Id a2 = starter.addDevice("A2");
		place(starter, starterSheet, parts.coil, q2);
		const Id contact = place(starter, starterSheet, parts.no, q2);
		const Id nested = place(starter, starterSheet, control.id(), a2);
		parts.project.addDefinition(starter);

		Definition root(Definition::Kind::Block);
		const Id sheet = root.addSheet("Main");
		const Id a1 = root.addDevice("A1");
		const Id a3 = root.addDevice("A3");
		const Id first = place(root, sheet, starter.id(), a1);
		const Id second = place(root, sheet, starter.id(), a3);
		const Id untagged = place(root, sheet, starter.id(), 0);
		parts.project.addDefinition(root);
		const Project& project = parts.project;

		const SignalLookup terminal = signalFromText(project, root.id(), "A1/Q2.13");
		TEST_ASSERT(terminal.ok());
		TEST_ASSERT(terminal.ref == ref(Kind::Potential, 0, contact, parts.noPins[0], {}, { first }));
		TEST_COMPARE(signalToText(project, root.id(), terminal.ref), QString("A1/Q2.13"));

		// The same definition placed again: same ids inside, another path.
		const SignalLookup again = signalFromText(project, root.id(), "A3/Q2.13.i");
		TEST_ASSERT(again.ref == ref(Kind::Current, 0, contact, parts.noPins[0], {}, { second }));
		TEST_COMPARE(signalToText(project, root.id(), again.ref), QString("A3/Q2.13.i"));

		// A block instance without a tag is named by its number; a tagged one by number resolves to its tag.
		const QString byNumber = QString("#%1/Q2.actuated").arg(untagged);
		const SignalLookup command = signalFromText(project, root.id(), byNumber);
		TEST_ASSERT(command.ref == ref(Kind::Command, q2, 0, 0, "actuated", { untagged }));
		TEST_COMPARE(signalToText(project, root.id(), command.ref), byNumber);
		TEST_COMPARE(signalToText(project, root.id(), signalFromText(project, root.id(), QString("#%1/Q2.13").arg(first)).ref), QString("A1/Q2.13"));

		// Blocks inside blocks: two levels.
		const SignalLookup deep = signalFromText(project, root.id(), "A1/A2/K1.on");
		TEST_ASSERT(deep.ref == ref(Kind::Signal, 0, controlCoil, 0, "on", { first, nested }));
		TEST_COMPARE(signalToText(project, root.id(), deep.ref), QString("A1/A2/K1.on"));

		// A failing level is named; the device is looked up only in its own block (rule 6).
		TEST_COMPARE(signalFromText(project, root.id(), "A1/A9/K1.on").diagnostics.front().arguments[1], QString("A9"));
		TEST_COMPARE(signalFromText(project, root.id(), "A1/K1.on").diagnostics.front().arguments[1], QString("K1"));
		TEST_COMPARE(signalFromText(project, root.id(), "Q2.13").diagnostics.front().arguments[1], QString("Q2"));
		TEST_COMPARE(signalToText(project, root.id(), ref(Kind::Signal, 0, controlCoil, 0, "on", { first, 99 })), QString());
	}
};

TEST_INSTANTIATE(TST_signalNotation);
