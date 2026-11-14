// @file TST_busTypes.h
// @brief Tests of bus types and fan-out parts (T-079): 3P+N+PE gives a fan-out with 1 + 5 pins, editing the members
// regenerates it (instances keep their id, a removed member's wire end dangles), undo of define, edit and delete,
// delete refused while used, refusals of bad arguments, the file layout (golden round trip, refusals), and a Port's
// busType giving the block pin its bus.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockInterface.h"
#include "tests/TST_commands.h"
#include "tests/TST_file.h"

namespace BusTypesTestHelpers
{
	using namespace CircuitSimulator;

	inline QByteArray bytesOf(const ProjectSession& session)
	{
		return writeProject(session.context().project);
	}

	inline QVariantList members(const QStringList& names, const QString& domain = {})
	{
		QVariantList list;
		for (const QString& name : names)
		{
			QVariantMap member{ { "name", name } };
			if (!domain.isEmpty())
				member.insert("domain", domain);
			list.append(member);
		}
		return list;
	}

	inline QVariantList threePhase()
	{
		return members({ "L1", "L2", "L3", "N", "PE" });
	}

	inline QStringList pinNames(const Definition& part)
	{
		QStringList names;
		for (const PinDecl& pin : part.pins())
			names.append(pin.name);
		return names;
	}

	inline int countOf(const CompileResult& result, const QString& code)
	{
		return int(std::count_if(result.diagnostics.begin(), result.diagnostics.end(), [&code](const Diagnostic& d) { return d.code == code; }));
	}

	inline const QUuid kBus = QUuid("00000000-0000-0000-0000-0000000000b1");
	inline const QUuid kRoot = QUuid("00000000-0000-0000-0000-000000000001");

	// A root block with one empty sheet, the bus type 3P+N+PE (id kBus) and its fan-out part.
	inline Project busProject()
	{
		Project project;
		Definition root(Definition::Kind::Block, kRoot);
		root.name = { { "en", "Main" } };
		root.addSheet("Main");
		project.addDefinition(root);
		project.root = kRoot;
		BusType bus;
		bus.id = kBus;
		bus.name = QStringLiteral("3P+N+PE");
		for (const char* name : { "L1", "L2", "L3", "N", "PE" })
			bus.members.push_back({ QString::fromLatin1(name), Keys::kElectrical, {} });
		project.busTypes.push_back(bus);
		project.addDefinition(fanOutDefinition(bus));
		return project;
	}

	// The written form of busProject(). "writtenBy" is replaced by the running version before comparing.
	inline QByteArray busGolden()
	{
		static const char text[] = R"GOLDEN({
    "busTypes": [
        {
            "id": "00000000-0000-0000-0000-0000000000b1",
            "members": [
                {
                    "name": "L1"
                },
                {
                    "name": "L2"
                },
                {
                    "name": "L3"
                },
                {
                    "name": "N"
                },
                {
                    "name": "PE"
                }
            ],
            "name": "3P+N+PE"
        }
    ],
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
            "nextId": 2,
            "parameters": [
            ],
            "sheets": [
                {
                    "id": 1,
                    "instances": [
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
            "behaviour": "FanOut",
            "category": "buses",
            "categoryName": {
                "de": "Busse",
                "en": "Buses"
            },
            "description": {
                "de": "Teilt den Bus 3P+N+PE in seine Leiter auf.",
                "en": "Breaks the bus 3P+N+PE out into its members."
            },
            "drives": "",
            "id": "01f09623-851d-54e6-a78d-a17bf88ecff7",
            "kind": "part",
            "name": {
                "de": "Busabzweig 3P+N+PE",
                "en": "Fan-out 3P+N+PE"
            },
            "nextId": 7,
            "parameters": [
            ],
            "pins": [
                {
                    "busType": "00000000-0000-0000-0000-0000000000b1",
                    "designation": "",
                    "id": 1,
                    "name": "bus",
                    "x": -2,
                    "y": 0
                },
                {
                    "designation": "",
                    "id": 2,
                    "name": "L1",
                    "x": 2,
                    "y": 0
                },
                {
                    "designation": "",
                    "id": 3,
                    "name": "L2",
                    "x": 2,
                    "y": 2
                },
                {
                    "designation": "",
                    "id": 4,
                    "name": "L3",
                    "x": 2,
                    "y": 4
                },
                {
                    "designation": "",
                    "id": 5,
                    "name": "N",
                    "x": 2,
                    "y": 6
                },
                {
                    "designation": "",
                    "id": 6,
                    "name": "PE",
                    "x": 2,
                    "y": 8
                }
            ],
            "tagLetter": ""
        }
    ],
    "format": "CircuitSimulator",
    "formatVersion": 2,
    "root": "00000000-0000-0000-0000-000000000001",
    "writtenBy": "0.0.0"
}
)GOLDEN";
		return QByteArray(text);
	}
}

class TST_busTypes : public UnitTest::Test
{
	TEST_CLASS(TST_busTypes)
public:
	TST_busTypes()
		: Test("TST_busTypes")
	{
		ADD_TEST(TST_busTypes::defineGivesFanOut);
		ADD_TEST(TST_busTypes::editRegeneratesFanOut);
		ADD_TEST(TST_busTypes::undoDefineAndDelete);
		ADD_TEST(TST_busTypes::deleteRefusedWhileUsed);
		ADD_TEST(TST_busTypes::refusals);
		ADD_TEST(TST_busTypes::goldenRoundTrip);
		ADD_TEST(TST_busTypes::fileRefusals);
		ADD_TEST(TST_busTypes::portBusTypeGivesBlockPinBus);
	}

private:
	// 3P+N+PE (L1 L2 L3 N PE) gives a fan-out part with 1 + 5 pins: the bus pin with the bus type, the member pins with
	// their domain.
	TEST_FUNCTION(defineGivesFanOut)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusTypesTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const CommandResult defined = session.run(QStringLiteral("bus.define"), { { "name", " 3P+N+PE " }, { "members", threePhase() } });
		TEST_ASSERT(defined.ok);
		const QString id = defined.data.toMap().value("id").toString();
		const QUuid fanOut = QUuid::fromString(defined.data.toMap().value("fanOut").toString());
		const Project& project = session.context().project;
		TEST_COMPARE(project.busTypes.size(), std::size_t(1));
		const BusType* bus = project.busType(QUuid::fromString(id));
		TEST_ASSERT(bus && bus->name == "3P+N+PE" && bus->members.size() == 5);
		TEST_ASSERT(fanOut == fanOutId(QUuid::fromString(id)));
		TEST_COMPARE(session.undoStack().count(), 1);

		const Definition* part = project.definition(fanOut);
		TEST_ASSERT(part && part->kind() == Definition::Kind::Part && part->behaviour == Keys::kFanOut && part->tagLetter.isEmpty());
		if (!part)
			return;
		TEST_COMPARE(part->pins().size(), std::size_t(1 + 5));
		TEST_COMPARE(pinNames(*part).join(' '), QString("bus L1 L2 L3 N PE"));
		const PinDecl& busPin = part->pins().front();
		TEST_ASSERT(busPin.id() == 1 && busPin.busType == id && busPin.position == QPoint(-2, 0));
		for (std::size_t k = 1; k < part->pins().size(); ++k)
		{
			const PinDecl& pin = part->pins()[k];
			TEST_ASSERT(pin.busType.isEmpty() && pin.domain == Keys::kElectrical && pin.position == QPoint(2, 2 * int(k - 1)));
		}
		TEST_COMPARE(localized(part->name, "en"), QString("Fan-out 3P+N+PE"));

		// Member pins carry the member domain.
		const CommandResult data = session.run(QStringLiteral("bus.define"), { { "name", "DATA2" }, { "members", members({ "D0", "D1" }, "logic") } });
		TEST_ASSERT(data.ok);
		const Definition* dataPart = project.definition(QUuid::fromString(data.data.toMap().value("fanOut").toString()));
		TEST_ASSERT(dataPart && dataPart->pins().size() == 3 && dataPart->pins()[1].domain == "logic" && dataPart->pins()[2].domain == "logic");
		TEST_ASSERT(bytesOf(session).contains("\"domain\": \"logic\""));
	}

	// Editing the members regenerates the fan-out: placed instances keep their id, kept members keep their pin id, a new
	// member takes a new number, and a wire on a removed member's pin dangles. Undo gives the bytes back.
	TEST_FUNCTION(editRegeneratesFanOut)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusTypesTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const CommandResult defined = session.run(QStringLiteral("bus.define"), { { "name", "3P+N+PE" }, { "members", threePhase() } });
		TEST_ASSERT(defined.ok);
		const QString id = defined.data.toMap().value("id").toString();
		const QString fanOutText = defined.data.toMap().value("fanOut").toString();
		const QUuid fanOut = QUuid::fromString(fanOutText);
		const qulonglong x1 = session.run(QStringLiteral("edit.place"), { { "definition", fanOutText }, { "x", 10 }, { "y", 10 } }).data.toULongLong();
		const qulonglong x2 = session.run(QStringLiteral("edit.place"), { { "definition", fanOutText }, { "x", 20 }, { "y", 10 } }).data.toULongLong();
		TEST_ASSERT(x1 != 0 && x2 != 0);
		// PE of x1 (12, 18) to PE of x2 (22, 18).
		TEST_ASSERT(session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QPoint(12, 18), QPoint(22, 18) } } }).ok);
		const Project& project = session.context().project;
		TEST_COMPARE(countOf(compile(project, project.root), "erc.danglingWireEnd"), 0);
		const QByteArray before = bytesOf(session);
		const Id l1 = project.definition(fanOut)->pins()[1].id();

		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("bus.edit"), { { "id", "3p+n+pe" }, { "members", members({ "L1", "L2", "L3", "N" }) } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const Definition* part = project.definition(fanOut);
		TEST_ASSERT(part && part->pins().size() == 1 + 4);
		TEST_COMPARE(pinNames(*part).join(' '), QString("bus L1 L2 L3 N"));
		TEST_ASSERT(part->pins()[1].id() == l1);
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root->instance(Id(x1)) && root->instance(Id(x1))->definition == fanOut && root->instance(Id(x2)));
		TEST_COMPARE(project.busType(QUuid::fromString(id))->members.size(), std::size_t(4));
		TEST_COMPARE(countOf(compile(project, project.root), "erc.danglingWireEnd"), 2);
		const QByteArray after = bytesOf(session);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_COMPARE(project.definition(fanOut)->pins().size(), std::size_t(1 + 5));
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == after);

		// A renamed member takes a new number (numbers are never reused); a rename renames the fan-out.
		TEST_ASSERT(session.run(QStringLiteral("bus.edit"), { { "id", id }, { "name", "3P+N" }, { "members", members({ "L1", "L2", "L3", "PEN" }) } }).ok);
		part = project.definition(fanOut);
		TEST_ASSERT(part && part->pins().size() == 5 && part->pins()[1].id() == l1 && part->pins()[4].name == "PEN" && part->pins()[4].id() == 7);
		TEST_COMPARE(localized(part->name, "en"), QString("Fan-out 3P+N"));
		TEST_COMPARE(project.busTypes.front().name, QString("3P+N"));

		// An edit that changes nothing is no undo step.
		const int count = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("bus.edit"), { { "id", id }, { "name", "3P+N" } }).ok);
		TEST_COMPARE(session.undoStack().count(), count);
	}

	// Undo of bus.define and bus.delete gives the bytes back; delete removes the fan-out part with the bus type.
	TEST_FUNCTION(undoDefineAndDelete)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusTypesTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QByteArray empty = bytesOf(session);
		TEST_ASSERT(!empty.contains("busTypes"));
		const CommandResult defined = session.run(QStringLiteral("bus.define"), { { "name", "3P+N+PE" }, { "members", threePhase() } });
		TEST_ASSERT(defined.ok);
		const QUuid fanOut = QUuid::fromString(defined.data.toMap().value("fanOut").toString());
		const QByteArray withBus = bytesOf(session);
		TEST_ASSERT(withBus.contains("\"busTypes\"") && withBus.contains("FanOut"));

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == empty);
		TEST_ASSERT(session.context().project.busTypes.empty() && !session.context().project.definition(fanOut));
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == withBus);

		TEST_ASSERT(session.run(QStringLiteral("bus.delete"), { { "id", "3P+N+PE" } }).ok);
		TEST_ASSERT(session.context().project.busTypes.empty() && !session.context().project.definition(fanOut));
		TEST_ASSERT(bytesOf(session) == empty);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == withBus);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == empty);
	}

	// bus.delete is refused while a fan-out of the bus type is placed or a block port has the bus type.
	TEST_FUNCTION(deleteRefusedWhileUsed)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusTypesTestHelpers;
		using namespace CommandTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const CommandResult defined = session.run(QStringLiteral("bus.define"), { { "name", "3P+N+PE" }, { "members", threePhase() } });
		const QString id = defined.data.toMap().value("id").toString();
		const QString fanOut = defined.data.toMap().value("fanOut").toString();
		const qulonglong placed = session.run(QStringLiteral("edit.place"), { { "definition", fanOut }, { "x", 10 }, { "y", 10 } }).data.toULongLong();
		TEST_ASSERT(placed != 0);
		const CommandResult refused = session.run(QStringLiteral("bus.delete"), { { "id", id } });
		TEST_ASSERT(!refused.ok && firstCode(refused) == "edit.busTypeInUse" && refused.diagnostics.front().source == Diagnostic::Source::Edit);
		TEST_ASSERT(refused.diagnostics.front().arguments == QStringList({ id, "1" }));
		TEST_ASSERT(session.run(QStringLiteral("edit.delete"), { { "element", placed } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("bus.delete"), { { "id", id } }).ok);

		// A block port with the bus type.
		BlockInterfaceTestHelpers::BlockFixture f = BlockInterfaceTestHelpers::blockFixture();
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		context.project = f.project;
		context.block = f.project.root;
		const CommandResult second = registry.run(QStringLiteral("bus.define"), context, { { "name", "3P+N+PE" }, { "members", threePhase() } });
		TEST_ASSERT(second.ok);
		const QString busId = second.data.toMap().value("id").toString();
		context.project.definition(f.block)->instance(f.portIn)->parameters[Keys::kBusType] = busId;
		TEST_COMPARE(busTypeUses(context.project, QUuid::fromString(busId)), 1);
		const CommandResult portUse = registry.run(QStringLiteral("bus.delete"), context, { { "id", busId } });
		TEST_ASSERT(!portUse.ok && firstCode(portUse) == "edit.busTypeInUse" && portUse.diagnostics.front().arguments.value(1) == "1");
		TEST_ASSERT(context.project.busTypes.size() == 1);
	}

	// Bad names and members are command.badArgument; a taken name and an unknown bus type are refused by the edit.
	TEST_FUNCTION(refusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusTypesTestHelpers;
		using namespace CommandTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QString define = QStringLiteral("bus.define");
		TEST_COMPARE(firstCode(session.run(define, { { "name", "  " }, { "members", threePhase() } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(define, { { "name", "A\nB" }, { "members", threePhase() } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(define, { { "name", "X" }, { "members", QVariantList() } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(define, { { "name", "X" }, { "members", members({ "L1", "l1" }) } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(define, { { "name", "X" }, { "members", members({ "L1", " " }) } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(define, { { "name", "X" }, { "members", members({ "L1" }, "plasma") } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(define, { { "name", "X" }, { "members", QVariantList{ QVariantMap{ { "name", "L1" }, { "colour", "red" } } } } })),
					 QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(define, { { "name", "X" }, { "members", QVariantList{ "L1" } } })), QString("command.badArgument"));
		TEST_COMPARE(session.undoStack().count(), 0);

		TEST_ASSERT(session.run(define, { { "name", "3P+N+PE" }, { "members", threePhase() } }).ok);
		TEST_ASSERT(session.run(define, { { "name", "DATA2" }, { "members", members({ "D0", "D1" }, "logic") } }).ok);
		TEST_COMPARE(firstCode(session.run(define, { { "name", "3p+n+pe" }, { "members", threePhase() } })), QString("edit.busTypeNameTaken"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("bus.edit"), { { "id", "DATA2" }, { "name", "3P+N+PE" } })), QString("edit.busTypeNameTaken"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("bus.edit"), { { "id", "DATA2" }, { "members", QVariantList() } })), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("bus.edit"), { { "id", "NOPE" }, { "name", "Y" } })), QString("edit.unknownBusType"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("bus.delete"), { { "id", "NOPE" } })), QString("edit.unknownBusType"));
		TEST_COMPARE(session.undoStack().count(), 2);
		// Renaming to its own name in another case is allowed.
		TEST_ASSERT(session.run(QStringLiteral("bus.edit"), { { "id", "DATA2" }, { "name", "data2" } }).ok);
	}

	// A project with a bus type and its fan-out writes the golden text; reading it gives the same bus types and bytes.
	// A project without bus types writes no busTypes key.
	TEST_FUNCTION(goldenRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusTypesTestHelpers;
		using namespace FileTestHelpers;

		const Project built = busProject();
		const QByteArray expected = withCurrentVersion(busGolden());
		const QByteArray written = writeProject(built);
		TEST_ASSERT_M(written == expected, firstDifference(written, expected));
		Project read;
		Diagnostic error;
		TEST_ASSERT_M(readProject(expected, read, error), error.code.toStdString() + " " + error.arguments.join(' ').toStdString());
		TEST_ASSERT(read.busTypes == built.busTypes);
		TEST_ASSERT(read.definition(fanOutId(kBus)) && *read.definition(fanOutId(kBus)) == *built.definition(fanOutId(kBus)));
		const QByteArray again = writeProject(read);
		TEST_ASSERT_M(again == expected, firstDifference(again, expected));

		// Unknown keys of a bus type and a member survive; a member domain other than electrical is written.
		Project extended = built;
		extended.busTypes.front().extra = QJsonObject{ { "colour", "brown" } };
		extended.busTypes.front().members.back().extra = QJsonObject{ { "colour", "green-yellow" } };
		extended.busTypes.front().members.front().domain = QStringLiteral("logic");
		Project reread;
		TEST_ASSERT(readProject(writeProject(extended), reread, error));
		TEST_ASSERT(reread.busTypes == extended.busTypes);

		TEST_ASSERT(!writeProject(sampleProject()).contains("busTypes"));
	}

	// Damaged bus types refuse the file with file.invalid and the position.
	TEST_FUNCTION(fileRefusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BusTypesTestHelpers;
		using namespace FileTestHelpers;

		const QString valid = QString::fromUtf8(busGolden());
		const auto damaged = [&valid](const QString& from, const QString& to) { return QString(valid).replace(from, to).toUtf8(); };
		Diagnostic error = refusal(damaged("\"name\": \"PE\"", "\"name\": \"l1\""));
		TEST_ASSERT(error.code == "file.invalid" && error.arguments.value(0) == "/busTypes/0/members/4/name");
		error = refusal(damaged("\"name\": \"3P+N+PE\"\n", "\"name\": \"\"\n"));
		TEST_ASSERT(error.code == "file.invalid" && error.arguments.value(0) == "/busTypes/0/name");
		error = refusal(damaged("\"name\": \"N\"", "\"domain\": \"\", \"name\": \"N\""));
		TEST_ASSERT(error.code == "file.invalid" && error.arguments.value(0) == "/busTypes/0/members/3/domain");
		error = refusal(damaged("\"name\": \"3P+N+PE\"\n        }", "\"name\": \"3P+N+PE\"\n        },\n        { \"id\": \"00000000-0000-0000-0000-0000000000b1\", \"members\": [], \"name\": \"Other\" }"));
		TEST_ASSERT(error.code == "file.invalid" && error.arguments.value(0) == "/busTypes/1/id");
		error = refusal(damaged("\"members\": [", "\"members\": 5, \"x\": ["));
		TEST_ASSERT(error.code == "file.invalid" && error.arguments.value(0) == "/busTypes/0/members");
	}

	// The Port parameter busType gives the derived block pin its bus.
	TEST_FUNCTION(portBusTypeGivesBlockPinBus)
	{
		TEST_START;
		using namespace CircuitSimulator;

		BlockInterfaceTestHelpers::BlockFixture f = BlockInterfaceTestHelpers::blockFixture();
		const QString bus = QStringLiteral("00000000-0000-0000-0000-0000000000b1");
		f.project.definition(f.block)->instance(f.portIn)->parameters[Keys::kBusType] = bus;
		const std::vector<PinDecl> pins = pinsOf(f.project, *f.project.definition(f.block));
		TEST_ASSERT(pins.size() == 2 && pins[0].id() == f.portIn && pins[0].busType == bus && pins[1].busType.isEmpty());
		const std::optional<PinDecl> pin = pinOf(f.project, *f.project.definition(f.block), f.portIn);
		TEST_ASSERT(pin && pin->busType == bus);
	}
};

TEST_INSTANTIATE(TST_busTypes);
