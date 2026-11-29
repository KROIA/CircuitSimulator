// @file TST_blockFromSelection.h
// @brief Tests of create block from selection and dissolve instance (T-076): the latch made into a block keeps its
// K1.on sequence, dissolving it gives back an equivalent netlist, one undo each restores the bytes before, a split
// device is refused, dissolving renumbers a clashing tag, copying a block instance carries its definitions and pasting
// it into a block it contains is refused. I-014: labels and graphics (with their images) go into the new block and
// come back on dissolve; a label whose name a staying label uses becomes a port. I-023: a potential that would join a
// net label of the parent is refused on dissolve, a lone unselected same-name label stays outside, a selection of
// graphics alone is placed at their corner. I-024: a potential whose parent net label joins it through the ports
// anyway is dissolved. I-033: the content sits in the middle of the new block's sheet, created in one undo step. I-031,
// I-030: S1 and S2 of the latch become a block that covers no part and no wire, with its ports on the sides the wires
// leave by, its title clear of the port names and each port's name clear of the port symbols inside.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockCommands.h"
#include "tests/TST_blockCompile.h"
#include "tests/TST_portEdit.h"
#include "tests/TST_sheetContent.h"
#include "tests/TST_simulation.h"
#include <QFile>
#include <QTemporaryDir>
#include <set>

namespace BlockFromSelectionTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	// Pins of one net as "<tag>:<pin name>" (an instance without a device: "#<id>:<pin name>").
	using Netlist = std::set<std::set<QString>>;

	inline Netlist netlistOf(const Project& project, const QUuid& block)
	{
		Netlist netlist;
		const Definition* definition = project.definition(block);
		if (!definition)
			return netlist;
		for (const Net& net : definition->nets(project))
		{
			std::set<QString> pins;
			for (const PinRef& ref : net.pins)
			{
				const Instance* instance = definition->instance(ref.instance);
				const Definition* placed = instance ? project.definition(instance->definition) : nullptr;
				const std::optional<PinDecl> pin = placed ? pinOf(project, *placed, ref.pin) : std::nullopt;
				const Device* device = instance ? definition->device(instance->device()) : nullptr;
				pins.insert((device ? device->tag : QStringLiteral("#") + QString::number(ref.instance)) + QLatin1Char(':') + (pin ? pin->name : QString()));
			}
			if (!pins.empty())
				netlist.insert(pins);
		}
		return netlist;
	}

	// The latch with the library, everything but the supply G1 and its rails (wires 20 to 23) as one list.
	inline bool openLatch(ProjectSession& session, std::vector<Id>& selection)
	{
		session.addLibrary(LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath));
		if (!session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kLatchPath } }).ok)
			return false;
		const Definition& root = *session.context().project.definition(session.context().project.root);
		selection.clear();
		for (const Instance& instance : root.sheets().front().instances())
			if (instance.id() != 2)	// G1
				selection.push_back(instance.id());
		for (const Wire& wire : root.sheets().front().wires())
			if (wire.id() < 20 || wire.id() > 23)
				selection.push_back(wire.id());
		return true;
	}

	inline QVariantList idList(const std::vector<Id>& ids)
	{
		QVariantList list;
		for (Id id : ids)
			list.append(qulonglong(id));
		return list;
	}

	// K1.on and H1.on every 10 ms of the latch script (S2 pressed at 50 ms, S1 at 4 s) under `prefix` (e.g. "A1/").
	inline std::vector<int> latchSequence(const Project& project, const QString& prefix)
	{
		using namespace SimulationTestHelpers;
		Simulation simulation(compiled(project));
		const QByteArray s1 = (prefix + QStringLiteral("S1.closed")).toLatin1();
		const QByteArray s2 = (prefix + QStringLiteral("S2.closed")).toLatin1();
		const QByteArray k1 = (prefix + QStringLiteral("K1.on")).toLatin1();
		const QByteArray h1 = (prefix + QStringLiteral("H1.on")).toLatin1();
		std::vector<int> sequence;
		for (int step = 0; step < 460; ++step)
		{
			if (step == 5 || step == 10)
				post(simulation, project, s2.constData(), Keys::kSwitchManual, Stimulus::Kind::SetInput, step == 5);
			if (step == 400 || step == 405)
				post(simulation, project, s1.constData(), Keys::kSwitchManual, Stimulus::Kind::SetInput, step == 400);
			simulation.advance(0.010);
			sequence.push_back((flag(simulation, project, k1.constData()) ? 1 : 0) + (flag(simulation, project, h1.constData()) ? 2 : 0));
		}
		return sequence;
	}

	inline int countCode(const CommandResult& result, const char* code)
	{
		return int(std::count_if(result.diagnostics.begin(), result.diagnostics.end(), [code](const Diagnostic& d) { return d.code == QLatin1String(code); }));
	}

	// Writes `project` to `dir` and opens it in `session` (with the library).
	inline bool openProject(ProjectSession& session, const Project& project, const QTemporaryDir& dir, const QString& name)
	{
		const QString path = dir.filePath(name);
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly) || file.write(writeProject(project)) < 0)
			return false;
		file.close();
		session.addLibrary(LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath));
		return session.run(QStringLiteral("file.open"), { { "path", path } }).ok;
	}

	// The labels of a sheet as "<name>@x,y".
	inline std::multiset<QString> labelsOf(const Sheet& sheet)
	{
		std::multiset<QString> names;
		for (const Label& label : sheet.labels())
			names.insert(QStringLiteral("%1@%2,%3").arg(label.name).arg(label.position.x()).arg(label.position.y()));
		return names;
	}

	inline std::string joined(const std::multiset<QString>& texts)
	{
		return QStringList(texts.begin(), texts.end()).join(' ').toStdString();
	}

	inline QString resourceData(const Definition& definition, const QString& id)
	{
		for (const Resource& resource : definition.resources)
			if (resource.id == id)
				return QString::fromLatin1(resource.data);
		return QString();
	}

	// Every wire of every sheet is one straight segment with a length (T-129).
	inline bool segmentForm(const Definition& definition)
	{
		for (const Sheet& sheet : definition.sheets())
			for (const Wire& wire : sheet.wires())
				if (wire.points.size() != 2 || wire.points[0] == wire.points[1])
					return false;
		return true;
	}

	// The latch plus labels and graphics (I-014). On the main sheet: net labels RAIL at 30,4 (top rail, selected) and
	// at 2,6 (G1's lead, stays), X at 10,10 (an inner net, selected; its partner is alone on sheet 2), IN at 18,12 (an
	// inner net, selected); a rect and images of the resources image1 ("AAA") and pic ("BBB"), selected; another image
	// of pic that stays. `selection` gets everything but G1, its rails, the RAIL at 2,6 and the staying image.
	struct LabelledLatch
	{
		Project project;
		std::vector<Id> selection;
		Id two = 0;	// sheet 2
	};

	inline bool labelledLatch(LabelledLatch& latch)
	{
		using namespace SheetContentTestHelpers;
		ProjectSession opened;
		if (!openLatch(opened, latch.selection))
			return false;
		latch.project = opened.context().project;
		Definition& root = *latch.project.definition(latch.project.root);
		const Id main = root.sheets().front().id();
		latch.two = root.addSheet(QStringLiteral("Two"));
		root.resources.push_back(png("AAA", QStringLiteral("image1")));
		root.resources.push_back(png("BBB", QStringLiteral("pic")));
		latch.selection.push_back(root.addLabel(main, label(QStringLiteral("RAIL"), QPoint(30, 4))));
		root.addLabel(main, label(QStringLiteral("RAIL"), QPoint(2, 6)));
		latch.selection.push_back(root.addLabel(main, label(QStringLiteral("X"), QPoint(10, 10))));
		root.addLabel(latch.two, label(QStringLiteral("X"), QPoint(0, 0)));
		latch.selection.push_back(root.addLabel(main, label(QStringLiteral("IN"), QPoint(18, 12))));
		latch.selection.push_back(root.addGraphic(main, graphicOf(rect({ 40, 0 }, { 44, 2 }))));
		latch.selection.push_back(root.addGraphic(main, graphicOf(image({ 40, 4 }, { 44, 8 }, QStringLiteral("image1")))));
		latch.selection.push_back(root.addGraphic(main, graphicOf(image({ 40, 10 }, { 44, 14 }, QStringLiteral("pic")))));
		root.addGraphic(main, graphicOf(image({ 40, 30 }, { 44, 34 }, QStringLiteral("pic"))));
		return true;
	}
}

class TST_blockFromSelection : public UnitTest::Test
{
	TEST_CLASS(TST_blockFromSelection)
public:
	TST_blockFromSelection()
		: Test("TST_blockFromSelection")
	{
		ADD_TEST(TST_blockFromSelection::latchKeepsSequence);
		ADD_TEST(TST_blockFromSelection::dissolveRestoresNetlist);
		ADD_TEST(TST_blockFromSelection::oneUndoEach);
		ADD_TEST(TST_blockFromSelection::splitDeviceRefused);
		ADD_TEST(TST_blockFromSelection::otherRefusals);
		ADD_TEST(TST_blockFromSelection::dissolveRenumbersClashingTag);
		ADD_TEST(TST_blockFromSelection::copyCarriesDefinitions);
		ADD_TEST(TST_blockFromSelection::recursivePasteRefused);
		ADD_TEST(TST_blockFromSelection::labelsAndGraphicsGoIntoBlock);
		ADD_TEST(TST_blockFromSelection::dissolveCarriesLabelsAndGraphics);
		ADD_TEST(TST_blockFromSelection::potentialMeetsNetLabelRefused);
		ADD_TEST(TST_blockFromSelection::potentialMeetsJoinedNetLabel);
		ADD_TEST(TST_blockFromSelection::loneLabelStaysOutside);
		ADD_TEST(TST_blockFromSelection::graphicsOnlyPlacement);
		ADD_TEST(TST_blockFromSelection::contentCentredOneStep);
		ADD_TEST(TST_blockFromSelection::blockClearOfTheRest);
	}

private:
	// The latch without its supply becomes block A1 with ports G1_L+ (top) and G1_M (bottom); simulated, A1/K1.on and
	// A1/H1.on follow the same sequence as K1.on and H1.on before. No wire end is left loose.
	TEST_FUNCTION(latchKeepsSequence)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;

		ProjectSession session;
		std::vector<Id> selection;
		TEST_ASSERT(openLatch(session, selection));
		const std::vector<int> before = latchSequence(session.context().project, QString());
		TEST_ASSERT(std::count(before.begin(), before.end(), 1) > 0 && std::count(before.begin(), before.end(), 3) > 0
					&& std::count(before.begin(), before.end(), 0) > 0);

		const CommandResult result = session.run(QStringLiteral("block.fromSelection"), { { "elements", idList(selection) }, { "name", "Latch" } });
		TEST_ASSERT_M(result.ok, firstCode(result).toStdString());
		if (!result.ok)
			return;
		const Project& project = session.context().project;
		const QUuid block = QUuid::fromString(result.data.toMap().value("definition").toString());
		const Id instance = Id(result.data.toMap().value("instance").toULongLong());
		TEST_ASSERT(session.context().selection == std::vector<Id>{ instance });
		const Definition* latch = project.definition(block);
		TEST_ASSERT(latch && localized(latch->name, "en") == "Latch" && latch->tagLetter == "A");
		if (!latch)
			return;
		const Definition& root = *project.definition(project.root);
		TEST_COMPARE(root.sheets().front().instances().size(), std::size_t(2));	// G1 and A1
		TEST_COMPARE(root.instance(instance)->position, QPoint(8, 4));			// the selection's top-left corner
		TEST_COMPARE(root.device(root.instance(instance)->device())->tag, QString("A1"));

		// Two ports, named after the supply's terminals, on the sides facing the rails.
		const std::vector<PinDecl> pins = pinsOf(project, *latch);
		TEST_COMPARE(pins.size(), std::size_t(2));
		const std::map<Id, PinPlacement> placements = pinPlacements(project, *latch);
		for (const PinDecl& pin : pins)
		{
			TEST_ASSERT_M(pin.name == "G1_L+" || pin.name == "G1_M", pin.name.toStdString());
			TEST_ASSERT(placements.at(pin.id()).side == (pin.name == "G1_L+" ? PinSide::Top : PinSide::Bottom));
		}
		TEST_ASSERT((netlistOf(project, project.root) == Netlist{ { "G1:L+", "A1:G1_L+" }, { "G1:M", "A1:G1_M" } }));

		const std::vector<int> after = latchSequence(project, QStringLiteral("A1/"));
		TEST_ASSERT(after == before);

		const CommandResult erc = session.run(QStringLiteral("erc.run"));
		QStringList lines;
		for (const Diagnostic& diagnostic : erc.diagnostics)
			lines << diagnosticLine(diagnostic);
		TEST_ASSERT_M(countCode(erc, "erc.danglingWireEnd") == 0, lines.join(" | ").toStdString());
	}

	// Dissolving the new block gives the latch's netlist back (same tags, nets compared by pins) and the same sequence.
	TEST_FUNCTION(dissolveRestoresNetlist)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;

		ProjectSession session;
		std::vector<Id> selection;
		TEST_ASSERT(openLatch(session, selection));
		const Netlist original = netlistOf(session.context().project, session.context().project.root);
		const std::vector<int> before = latchSequence(session.context().project, QString());
		const CommandResult created = session.run(QStringLiteral("block.fromSelection"), { { "elements", idList(selection) } });
		TEST_ASSERT_M(created.ok, firstCode(created).toStdString());
		TEST_COMPARE(localized(session.context().project.definition(QUuid::fromString(created.data.toMap().value("definition").toString()))->name, "en"),
					 QString("Block 1"));

		const CommandResult dissolved = session.run(QStringLiteral("block.dissolve"), { { "instance", "A1" } });
		TEST_ASSERT_M(dissolved.ok, firstCode(dissolved).toStdString());
		const Project& project = session.context().project;
		const Definition& root = *project.definition(project.root);
		TEST_COMPARE(root.sheets().front().instances().size(), std::size_t(11));
		TEST_ASSERT(std::none_of(root.devices().begin(), root.devices().end(), [](const Device& d) { return d.tag == "A1"; }));
		TEST_ASSERT(netlistOf(project, project.root) == original);
		TEST_ASSERT(latchSequence(project, QString()) == before);
		TEST_COMPARE(session.context().selection.size(), std::size_t(dissolved.data.toList().size()));

		// A part is no block.
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.dissolve"), { { "instance", "G1" } })), QString("edit.notBlock"));
	}

	// One undo restores the bytes before block.fromSelection, and one undo the bytes before block.dissolve.
	TEST_FUNCTION(oneUndoEach)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;
		using BlockCommandsTestHelpers::bytesOf;

		ProjectSession session;
		std::vector<Id> selection;
		TEST_ASSERT(openLatch(session, selection));
		const QByteArray opened = bytesOf(session);
		const int steps = session.undoStack().count();
		TEST_ASSERT(session.run(QStringLiteral("block.fromSelection"), { { "elements", idList(selection) } }).ok);
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const QByteArray created = bytesOf(session);
		TEST_ASSERT(created != opened);

		TEST_ASSERT(session.run(QStringLiteral("block.dissolve")).ok);	// the new instance is the selection
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		const QByteArray dissolved = bytesOf(session);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == created);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == opened);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == created);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == dissolved);
	}

	// D-042 Q5: the coil K1 without its contacts, or with only some of them, is refused naming the tags; nothing changes.
	TEST_FUNCTION(splitDeviceRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;
		using BlockCommandsTestHelpers::bytesOf;

		ProjectSession session;
		std::vector<Id> selection;
		TEST_ASSERT(openLatch(session, selection));
		const QByteArray opened = bytesOf(session);
		const int steps = session.undoStack().count();
		const CommandResult coil = session.run(QStringLiteral("block.fromSelection"), { { "elements", QVariantList{ 8 } } });
		TEST_COMPARE(firstCode(coil), QString("edit.deviceSplit"));
		TEST_ASSERT(!coil.diagnostics.empty() && coil.diagnostics.front().arguments == QStringList{ "K1" });
		const CommandResult two = session.run(QStringLiteral("block.fromSelection"), { { "elements", QVariantList{ 8, 10, 11, 15 } } });
		TEST_COMPARE(firstCode(two), QString("edit.deviceSplit"));
		TEST_ASSERT(!two.diagnostics.empty() && two.diagnostics.front().arguments == (QStringList{ "K1", "T1" }));
		TEST_ASSERT(bytesOf(session) == opened);
		TEST_COMPARE(session.undoStack().count(), steps);
		// The coil with all its contacts is fine.
		TEST_ASSERT(session.run(QStringLiteral("block.fromSelection"), { { "elements", QVariantList{ 8, 10, 11, 14 } } }).ok);
	}

	TEST_FUNCTION(otherRefusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;

		ProjectSession session;
		std::vector<Id> selection;
		TEST_ASSERT(openLatch(session, selection));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.fromSelection"))), QString("edit.noElements"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.fromSelection"), { { "elements", QVariantList{ 999 } } })), QString("edit.notMovable"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.fromSelection"), { { "elements", QVariantList{ 4 } }, { "name", " " } })),
					 QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.dissolve"))), QString("command.badArgument"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("block.dissolve"), { { "instance", 999 } })), QString("edit.unknownElement"));

		// A port inside a block is not moved into another one.
		PortEditTestHelpers::Session s;
		TEST_ASSERT(PortEditTestHelpers::open(s));
		const Id port = PortEditTestHelpers::placePort(s, "port_in", 12, 12);
		TEST_ASSERT(port != 0);
		TEST_COMPARE(firstCode(s.session.run(QStringLiteral("block.fromSelection"), { { "elements", QVariantList{ qulonglong(port) } } })),
					 QString("edit.portSelected"));
	}

	// The fed Light A1 and the open Light A2 dissolved: the lamps H1 and H2 (renumbered) on the root, H1 lit by G1.
	TEST_FUNCTION(dissolveRenumbersClashingTag)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;

		BlockCompileTestHelpers::TwoLights f = BlockCompileTestHelpers::twoLights();
		Transaction first(f.project, QStringLiteral("dissolve"));
		const std::vector<Id> a1 = dissolveInstance(first, f.project.root, f.a1);
		TEST_ASSERT_M(!a1.empty(), first.refusal() ? first.refusal()->code.toStdString() : std::string());
		TEST_ASSERT(first.commit().errors.empty());
		Transaction second(f.project, QStringLiteral("dissolve"));
		TEST_ASSERT(!dissolveInstance(second, f.project.root, f.a2).empty());
		TEST_ASSERT(second.commit().errors.empty());

		const Definition& root = *f.project.definition(f.project.root);
		std::set<QString> tags;
		for (const Device& device : root.devices())
			tags.insert(device.tag);
		TEST_ASSERT((tags == std::set<QString>{ "G1", "H1", "H2" }));
		const Netlist netlist = netlistOf(f.project, f.project.root);
		bool fed = false;
		for (const std::set<QString>& net : netlist)
			fed = fed || (net.count("G1:L+") && net.size() == 2 && (*net.begin()).startsWith("H1:") != (*net.rbegin()).startsWith("H1:"));
		TEST_ASSERT(fed);
		TEST_ASSERT(std::none_of(netlist.begin(), netlist.end(), [](const std::set<QString>& net) {
			return std::any_of(net.begin(), net.end(), [](const QString& pin) { return pin.startsWith("H2:"); }) && net.size() > 1;
		}));

		using namespace SimulationTestHelpers;
		Simulation simulation(compiled(f.project));
		simulation.advance(0.05);
		TEST_ASSERT(flag(simulation, f.project, "H1.on"));
		TEST_ASSERT(!flag(simulation, f.project, "H2.on"));
	}

	// Copying a block instance carries its definition and the definitions inside it.
	TEST_FUNCTION(copyCarriesDefinitions)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCommandsTestHelpers;

		ProjectSession session;
		Nested nested;
		TEST_ASSERT(buildNested(session, nested));
		const CommandResult copied = session.run(QStringLiteral("edit.copy"), { { "elements", QVariantList{ nested.a1 } } });
		TEST_ASSERT(copied.ok);
		Project fragment;
		Diagnostic problem;
		TEST_ASSERT(readFragment(copied.data.toString().toUtf8(), fragment, problem));
		TEST_ASSERT(fragment.definition(QUuid::fromString(nested.a)) != nullptr);
		TEST_ASSERT(fragment.definition(QUuid::fromString(nested.b)) != nullptr);
	}

	// Pasting a block instance into a block it contains, or into its own block, is refused; nothing changes.
	TEST_FUNCTION(recursivePasteRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockCommandsTestHelpers;

		ProjectSession session;
		Nested nested;
		TEST_ASSERT(buildNested(session, nested));
		TEST_ASSERT(session.run(QStringLiteral("edit.copy"), { { "elements", QVariantList{ nested.a1 } } }).ok);
		const int steps = session.undoStack().count();
		const QByteArray before = bytesOf(session);
		for (const QString& block : { nested.b, nested.a })
		{
			TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", block } }).ok);
			const CommandResult pasted = session.run(QStringLiteral("edit.paste"), { { "at", QVariantList{ 40, 40 } } });
			TEST_COMPARE(firstCode(pasted), QString("edit.recursiveDefinition"));
			TEST_ASSERT(bytesOf(session) == before);
			TEST_COMPARE(session.undoStack().count(), steps);
		}
		// Into the root it pastes.
		TEST_ASSERT(session.run(QStringLiteral("view.open"), { { "definition", session.context().project.root.toString(QUuid::WithoutBraces) } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.paste"), { { "at", QVariantList{ 40, 40 } } }).ok);
	}

	// I-014: the selected labels and graphics go into the new block with the images they show; the image only they
	// showed leaves the root, the shared one stays. RAIL, whose name the staying RAIL uses, names the port of the rail
	// net (cut by wire too); X, whose partner is on sheet 2, cuts its net by name alone: a port X at its point, and a
	// label X on the block pin outside, which joins sheet 2 again. IN stays inside. Same sequence, segment form, no
	// loose wire end; one undo restores the bytes before.
	TEST_FUNCTION(labelsAndGraphicsGoIntoBlock)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;
		using BlockCommandsTestHelpers::bytesOf;

		LabelledLatch latch;
		TEST_ASSERT(labelledLatch(latch));
		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(openProject(session, latch.project, dir, QStringLiteral("labelled.csim")));
		const std::vector<int> before = latchSequence(session.context().project, QString());
		const QByteArray opened = bytesOf(session);

		const CommandResult result =
			session.run(QStringLiteral("block.fromSelection"), { { "elements", idList(latch.selection) }, { "name", "Latch" } });
		TEST_ASSERT_M(result.ok, firstCode(result).toStdString());
		if (!result.ok)
			return;
		const Project& project = session.context().project;
		const Definition* block = project.definition(QUuid::fromString(result.data.toMap().value("definition").toString()));
		const Id instance = Id(result.data.toMap().value("instance").toULongLong());
		const Definition& root = *project.definition(project.root);
		TEST_ASSERT(block != nullptr);
		if (!block)
			return;

		// Inside: the three labels where they were relative to each other (the content is centred on the sheet, I-033),
		// the graphics in their order, both images.
		const Sheet& inside = block->sheets().front();
		QPoint centring;
		for (const Label& l : inside.labels())
			if (l.name == "IN")
				centring = l.position - QPoint(18, 12);
		const auto shifted = [&centring](const char* name, int x, int y) {
			return QStringLiteral("%1@%2,%3").arg(QLatin1String(name)).arg(x + centring.x()).arg(y + centring.y());
		};
		TEST_ASSERT_M((labelsOf(inside) == std::multiset<QString>{ shifted("RAIL", 30, 4), shifted("X", 10, 10), shifted("IN", 18, 12) }),
					  joined(labelsOf(inside)));
		TEST_COMPARE(inside.graphics().size(), std::size_t(3));
		TEST_ASSERT(inside.graphics().size() == 3 && inside.graphics()[0].shape.type == SymbolShape::Type::Rect
					&& inside.graphics()[1].shape.resource == "image1" && inside.graphics()[2].shape.resource == "pic");
		TEST_COMPARE(block->resources.size(), std::size_t(2));
		TEST_COMPARE(resourceData(*block, "image1"), QString("AAA"));
		TEST_COMPARE(resourceData(*block, "pic"), QString("BBB"));

		// Outside: image1 went, pic stays for the staying image.
		TEST_COMPARE(root.resources.size(), std::size_t(1));
		TEST_COMPARE(resourceData(root, "pic"), QString("BBB"));
		TEST_COMPARE(root.sheets().front().graphics().size(), std::size_t(1));

		// Ports RAIL (the rail net), X (by name only) and G1_M; labels RAIL and X on the block pins outside.
		std::map<QString, QPoint> pinAt;
		Id xPin = 0;
		std::multiset<QString> pinNames;
		for (const PinDecl& pin : pinsOf(project, *block))
		{
			pinAt[pin.name] = root.instance(instance)->pinPosition(pin);
			pinNames.insert(pin.name);
			if (pin.name == "X")
				xPin = pin.id();
		}
		TEST_ASSERT_M((pinNames == std::multiset<QString>{ "RAIL", "X", "G1_M" }), joined(pinNames));
		if (pinAt.size() != 3 || xPin == 0)
			return;
		const auto at = [](const QString& name, const QPoint& p) { return QStringLiteral("%1@%2,%3").arg(name).arg(p.x()).arg(p.y()); };
		TEST_ASSERT_M((labelsOf(root.sheets().front()) == std::multiset<QString>{ "RAIL@2,6", at("RAIL", pinAt["RAIL"]), at("X", pinAt["X"]) }),
					  joined(labelsOf(root.sheets().front())));
		TEST_ASSERT((netlistOf(project, project.root) == Netlist{ { "G1:L+", "A1:RAIL" }, { "G1:M", "A1:G1_M" }, { "A1:X" } }));
		bool joinsTwo = false;	// the block pin X is on the net of the X on sheet 2
		for (const Net& net : root.nets(project))
			if (std::count(net.pins.begin(), net.pins.end(), PinRef{ instance, xPin }))
				for (Id id : net.labels)
					joinsTwo = joinsTwo || root.sheetOf(id)->id() == latch.two;
		TEST_ASSERT(joinsTwo);

		TEST_ASSERT(segmentForm(root) && segmentForm(*block));
		TEST_ASSERT(latchSequence(project, QStringLiteral("A1/")) == before);
		TEST_COMPARE(countCode(session.run(QStringLiteral("erc.run")), "erc.danglingWireEnd"), 0);

		const QByteArray created = bytesOf(session);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == opened);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == created);
	}

	// I-014: dissolving the block of labelsAndGraphicsGoIntoBlock brings its labels and graphics back, shifted like its wires.
	// RAIL and X keep their names (their outer namesakes are on the nets they join through the ports anyway); IN is
	// renamed IN1 because the root got an unrelated IN on sheet 2. The image of pic shows the root's pic (same bytes),
	// the image of image1 a copy as image2 (the root's image1 is another picture by then). The latch's netlist and
	// sequence come back, segment form; one undo restores the bytes before.
	TEST_FUNCTION(dissolveCarriesLabelsAndGraphics)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;
		using namespace SheetContentTestHelpers;
		using BlockCommandsTestHelpers::bytesOf;

		LabelledLatch latch;
		TEST_ASSERT(labelledLatch(latch));
		QTemporaryDir dir;
		ProjectSession first;
		TEST_ASSERT(openProject(first, latch.project, dir, QStringLiteral("labelled.csim")));
		const Netlist original = netlistOf(first.context().project, first.context().project.root);
		const std::vector<int> before = latchSequence(first.context().project, QString());
		const CommandResult created = first.run(QStringLiteral("block.fromSelection"), { { "elements", idList(latch.selection) } });
		TEST_ASSERT_M(created.ok, firstCode(created).toStdString());
		if (!created.ok)
			return;

		// The root gets another image1 and an unrelated IN.
		Project changed = first.context().project;
		Definition& outer = *changed.definition(changed.root);
		outer.resources.push_back(png("CCC", QStringLiteral("image1")));
		outer.addGraphic(outer.sheets().front().id(), graphicOf(image({ 50, 0 }, { 54, 4 }, QStringLiteral("image1"))));
		outer.addLabel(latch.two, label(QStringLiteral("IN"), QPoint(0, 10)));
		ProjectSession session;
		TEST_ASSERT(openProject(session, changed, dir, QStringLiteral("changed.csim")));
		const QByteArray opened = bytesOf(session);

		const CommandResult dissolved = session.run(QStringLiteral("block.dissolve"), { { "instance", "A1" } });
		TEST_ASSERT_M(dissolved.ok, firstCode(dissolved).toStdString());
		if (!dissolved.ok)
			return;
		const Project& project = session.context().project;
		const Definition& root = *project.definition(project.root);
		const Sheet& sheet = root.sheets().front();
		TEST_COMPARE(sheet.instances().size(), std::size_t(11));

		// The labels shifted like the wires (by where the placement search put the block), with the RAIL and X that
		// were on the block pins.
		QPoint shift;
		for (const Label& l : sheet.labels())
			if (l.name == "IN1")
				shift = l.position - QPoint(18, 12);
		const auto at = [&shift](const char* name, int x, int y) {
			return QStringLiteral("%1@%2,%3").arg(QLatin1String(name)).arg(x + shift.x()).arg(y + shift.y());
		};
		const std::multiset<QString> labels = labelsOf(sheet);
		TEST_ASSERT_M(labels.size() == 6 && labels.count(at("RAIL", 30, 4)) == 1 && labels.count(at("X", 10, 10)) == 1
						  && labels.count(at("IN1", 18, 12)) == 1 && labels.count("RAIL@2,6") == 1,
					  joined(labels));

		// Graphics: the root's two, then the block's three in their order.
		TEST_COMPARE(sheet.graphics().size(), std::size_t(5));
		if (sheet.graphics().size() == 5)
		{
			TEST_ASSERT(sheet.graphics()[2].shape.type == SymbolShape::Type::Rect);
			TEST_COMPARE(sheet.graphics()[2].shape.points.front(), QPointF(40 + shift.x(), 0 + shift.y()));
			TEST_COMPARE(sheet.graphics()[3].shape.resource, QString("image2"));
			TEST_COMPARE(sheet.graphics()[4].shape.resource, QString("pic"));
		}
		TEST_COMPARE(root.resources.size(), std::size_t(3));
		TEST_COMPARE(resourceData(root, "image1"), QString("CCC"));
		TEST_COMPARE(resourceData(root, "image2"), QString("AAA"));
		TEST_COMPARE(resourceData(root, "pic"), QString("BBB"));

		// The returned ids end with the 3 labels and the 3 graphics.
		const QVariantList ids = dissolved.data.toList();
		TEST_ASSERT(ids.size() >= 6 && root.label(Id(ids[ids.size() - 6].toULongLong())) && root.label(Id(ids[ids.size() - 4].toULongLong()))
					&& root.graphic(Id(ids[ids.size() - 3].toULongLong())) && root.graphic(Id(ids.back().toULongLong())));

		TEST_ASSERT(netlistOf(project, project.root) == original);
		TEST_ASSERT(segmentForm(root));
		TEST_ASSERT(latchSequence(project, QString()) == before);

		const QByteArray result = bytesOf(session);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == opened);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == result);
	}

	// I-023: the block has a potential N; the root uses N only as a net label, on the same sheet (a lone label) or on
	// another sheet. Dissolving would make that local net part of the global potential: refused with
	// edit.labelKindClash (N, root id, root name), nothing changes. With a potential N in the root as well, the root's
	// net label N is global already and the dissolve goes through.
	TEST_FUNCTION(potentialMeetsNetLabelRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;
		using namespace SheetContentTestHelpers;
		using BlockCommandsTestHelpers::bytesOf;

		ProjectSession first;
		std::vector<Id> selection;
		TEST_ASSERT(openLatch(first, selection));
		Project latch = first.context().project;
		Definition& latchRoot = *latch.definition(latch.root);
		const Id main = latchRoot.sheets().front().id();
		const Id two = latchRoot.addSheet(QStringLiteral("Two"));
		selection.push_back(latchRoot.addLabel(main, label(QStringLiteral("N"), QPoint(10, 10), Label::Kind::Potential)));
		QTemporaryDir dir;
		ProjectSession made;
		TEST_ASSERT(openProject(made, latch, dir, QStringLiteral("potential.csim")));
		const CommandResult created = made.run(QStringLiteral("block.fromSelection"), { { "elements", idList(selection) } });
		TEST_ASSERT_M(created.ok, firstCode(created).toStdString());
		if (!created.ok)
			return;
		const Project withBlock = made.context().project;

		struct Case
		{
			const char* file;
			Id sheet;
			QPoint at;
			bool potentialToo;
		};
		for (const Case& c : { Case{ "same.csim", main, QPoint(60, 60), false }, Case{ "other.csim", two, QPoint(0, 0), false },
							   Case{ "global.csim", two, QPoint(0, 0), true } })
		{
			Project changed = withBlock;
			Definition& root = *changed.definition(changed.root);
			root.addLabel(c.sheet, label(QStringLiteral("N"), c.at));
			if (c.potentialToo)
				root.addLabel(two, label(QStringLiteral("N"), QPoint(0, 10), Label::Kind::Potential));
			ProjectSession session;
			TEST_ASSERT(openProject(session, changed, dir, QString::fromLatin1(c.file)));
			const QByteArray opened = bytesOf(session);
			const int steps = session.undoStack().count();
			const CommandResult dissolved = session.run(QStringLiteral("block.dissolve"), { { "instance", "A1" } });
			if (c.potentialToo)
			{
				TEST_ASSERT_M(dissolved.ok, firstCode(dissolved).toStdString());
				TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
				TEST_ASSERT(bytesOf(session) == opened);
				continue;
			}
			TEST_COMPARE(firstCode(dissolved), QString("edit.labelKindClash"));
			const QString rootId = changed.root.toString(QUuid::WithoutBraces);
			const QString rootName = localized(root.name, QStringLiteral("en"));
			TEST_ASSERT(!dissolved.diagnostics.empty()
						&& dissolved.diagnostics.front().arguments == (QStringList{ "N", rootId, rootName.isEmpty() ? rootId : rootName }));
			TEST_ASSERT(bytesOf(session) == opened);
			TEST_COMPARE(session.undoStack().count(), steps);
		}
	}

	// I-024: the block has a potential N on its rail net (at 30,4); the root uses N only as a net label, at 2,6 on the
	// rail outside, so that net joins the potential through the port anyway. The dissolve goes through, both labels
	// keep the name N and their kinds, the latch's netlist comes back; one undo restores the bytes before.
	TEST_FUNCTION(potentialMeetsJoinedNetLabel)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;
		using namespace SheetContentTestHelpers;
		using BlockCommandsTestHelpers::bytesOf;

		ProjectSession first;
		std::vector<Id> selection;
		TEST_ASSERT(openLatch(first, selection));
		const Netlist original = netlistOf(first.context().project, first.context().project.root);
		Project latch = first.context().project;
		Definition& latchRoot = *latch.definition(latch.root);
		const Id main = latchRoot.sheets().front().id();
		selection.push_back(latchRoot.addLabel(main, label(QStringLiteral("N"), QPoint(30, 4), Label::Kind::Potential)));
		QTemporaryDir dir;
		ProjectSession made;
		TEST_ASSERT(openProject(made, latch, dir, QStringLiteral("potential.csim")));
		const CommandResult created = made.run(QStringLiteral("block.fromSelection"), { { "elements", idList(selection) } });
		TEST_ASSERT_M(created.ok, firstCode(created).toStdString());
		if (!created.ok)
			return;

		Project changed = made.context().project;
		changed.definition(changed.root)->addLabel(main, label(QStringLiteral("N"), QPoint(2, 6)));
		ProjectSession session;
		TEST_ASSERT(openProject(session, changed, dir, QStringLiteral("joined.csim")));
		const QByteArray opened = bytesOf(session);
		const CommandResult dissolved = session.run(QStringLiteral("block.dissolve"), { { "instance", "A1" } });
		TEST_ASSERT_M(dissolved.ok, firstCode(dissolved).toStdString());
		if (!dissolved.ok)
			return;

		const Project& project = session.context().project;
		const Definition& root = *project.definition(project.root);
		std::multiset<QString> kinds;
		for (const Label& l : root.sheets().front().labels())
			kinds.insert(l.name + (l.kind == Label::Kind::Potential ? QStringLiteral(":potential") : QStringLiteral(":net")));
		TEST_ASSERT_M((kinds == std::multiset<QString>{ "N:net", "N:potential" }), joined(kinds));
		TEST_ASSERT(netlistOf(project, project.root) == original);

		const QByteArray result = bytesOf(session);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == opened);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == result);
	}

	// I-023: a label Y at 10,10 is selected, another Y far off on the same sheet is not. The lone Y stays outside (the
	// user did not select it) and joins through a port Y by name: a label Y on the block pin. The netlist keeps its
	// pins and the sequence stays; one undo restores the bytes before, and dissolving gives the latch's netlist back.
	TEST_FUNCTION(loneLabelStaysOutside)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;
		using namespace SheetContentTestHelpers;
		using BlockCommandsTestHelpers::bytesOf;

		ProjectSession first;
		std::vector<Id> selection;
		TEST_ASSERT(openLatch(first, selection));
		Project latch = first.context().project;
		Definition& latchRoot = *latch.definition(latch.root);
		const Id main = latchRoot.sheets().front().id();
		selection.push_back(latchRoot.addLabel(main, label(QStringLiteral("Y"), QPoint(10, 10))));
		latchRoot.addLabel(main, label(QStringLiteral("Y"), QPoint(60, 60)));
		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(openProject(session, latch, dir, QStringLiteral("lone.csim")));
		const Netlist original = netlistOf(session.context().project, session.context().project.root);
		const std::vector<int> before = latchSequence(session.context().project, QString());
		const QByteArray opened = bytesOf(session);

		const CommandResult result = session.run(QStringLiteral("block.fromSelection"), { { "elements", idList(selection) } });
		TEST_ASSERT_M(result.ok, firstCode(result).toStdString());
		if (!result.ok)
			return;
		const Project& project = session.context().project;
		const Definition* block = project.definition(QUuid::fromString(result.data.toMap().value("definition").toString()));
		const Id instance = Id(result.data.toMap().value("instance").toULongLong());
		const Definition& root = *project.definition(project.root);
		TEST_ASSERT(block != nullptr);
		if (!block)
			return;
		// The label Y inside, shifted like the parts (the content is centred on the sheet, I-033).
		const Sheet& inside = block->sheets().front();
		TEST_ASSERT_M(inside.labels().size() == 1 && inside.labels().front().name == "Y", joined(labelsOf(inside)));
		if (inside.labels().size() != 1)
			return;
		const QPoint centring = inside.labels().front().position - QPoint(10, 10);
		std::set<QPoint, bool (*)(const QPoint&, const QPoint&)> placed([](const QPoint& a, const QPoint& b) {
			return std::make_pair(a.x(), a.y()) < std::make_pair(b.x(), b.y());
		});
		for (const Instance& part : inside.instances())
			placed.insert(part.position);
		for (Id id : selection)
			if (const Instance* part = latchRoot.instance(id))
				TEST_ASSERT(placed.count(part->position + centring) == 1);
		std::map<QString, QPoint> pinAt;
		for (const PinDecl& pin : pinsOf(project, *block))
			pinAt[pin.name] = root.instance(instance)->pinPosition(pin);
		TEST_ASSERT(pinAt.count("Y") == 1 && pinAt.size() == 3);
		const QString onPin = QStringLiteral("Y@%1,%2").arg(pinAt["Y"].x()).arg(pinAt["Y"].y());
		TEST_ASSERT_M((labelsOf(root.sheets().front()) == std::multiset<QString>{ "Y@60,60", onPin }), joined(labelsOf(root.sheets().front())));
		TEST_ASSERT((netlistOf(project, project.root) == Netlist{ { "G1:L+", "A1:G1_L+" }, { "G1:M", "A1:G1_M" }, { "A1:Y" } }));
		TEST_ASSERT(segmentForm(root) && segmentForm(*block));
		TEST_ASSERT(latchSequence(project, QStringLiteral("A1/")) == before);

		const QByteArray created = bytesOf(session);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == opened);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == created);

		const CommandResult dissolved = session.run(QStringLiteral("block.dissolve"), { { "instance", "A1" } });
		TEST_ASSERT_M(dissolved.ok, firstCode(dissolved).toStdString());
		TEST_ASSERT(netlistOf(session.context().project, session.context().project.root) == original);
	}

	// I-023: a selection of graphics alone puts the block at the graphics' top-left corner (not near 0,0); dissolving
	// it puts them back where they were. One undo each restores the bytes before.
	TEST_FUNCTION(graphicsOnlyPlacement)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;
		using namespace SheetContentTestHelpers;
		using BlockCommandsTestHelpers::bytesOf;

		ProjectSession first;
		std::vector<Id> unused;
		TEST_ASSERT(openLatch(first, unused));
		Project latch = first.context().project;
		Definition& latchRoot = *latch.definition(latch.root);
		const Id main = latchRoot.sheets().front().id();
		SymbolShape circle;
		circle.type = SymbolShape::Type::Circle;
		circle.position = QPointF(52, 26);
		circle.radius = 2;
		const std::vector<Id> selection{ latchRoot.addGraphic(main, graphicOf(rect({ 41, 22 }, { 45, 24 }))), latchRoot.addGraphic(main, graphicOf(circle)) };
		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(openProject(session, latch, dir, QStringLiteral("graphics.csim")));
		const Netlist original = netlistOf(session.context().project, session.context().project.root);
		const QByteArray opened = bytesOf(session);

		const CommandResult result = session.run(QStringLiteral("block.fromSelection"), { { "elements", idList(selection) } });
		TEST_ASSERT_M(result.ok, firstCode(result).toStdString());
		if (!result.ok)
			return;
		const Project& project = session.context().project;
		const Id instance = Id(result.data.toMap().value("instance").toULongLong());
		TEST_COMPARE(project.definition(project.root)->instance(instance)->position, QPoint(41, 22));
		const QByteArray created = bytesOf(session);

		const CommandResult dissolved = session.run(QStringLiteral("block.dissolve"), { { "instance", "A1" } });
		TEST_ASSERT_M(dissolved.ok, firstCode(dissolved).toStdString());
		const Sheet& sheet = project.definition(project.root)->sheets().front();
		TEST_COMPARE(sheet.graphics().size(), std::size_t(2));
		if (sheet.graphics().size() == 2)
		{
			TEST_COMPARE(sheet.graphics()[0].shape.points.front(), QPointF(41, 22));
			TEST_COMPARE(sheet.graphics()[1].shape.position, QPointF(52, 26));
		}
		TEST_ASSERT(netlistOf(project, project.root) == original);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == created);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == opened);
	}

	// I-033: the latch without its supply: the centre of the new block's content (its frame points) lies within one
	// grid step of the centre of the A3 sheet's drawing area above the title block, on the grid, all of it inside. One
	// undo step gives the bytes before back, redo the same bytes as the creation.
	TEST_FUNCTION(contentCentredOneStep)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;
		using BlockCommandsTestHelpers::bytesOf;

		ProjectSession session;
		std::vector<Id> selection;
		TEST_ASSERT(openLatch(session, selection));
		const QByteArray opened = bytesOf(session);
		const int steps = session.undoStack().count();
		const CommandResult result = session.run(QStringLiteral("block.fromSelection"), { { "elements", idList(selection) }, { "name", "Latch" } });
		TEST_ASSERT_M(result.ok, firstCode(result).toStdString());
		if (!result.ok)
			return;
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		const QByteArray created = bytesOf(session);
		const Project& project = session.context().project;
		const Definition* inner = project.definition(QUuid::fromString(result.data.toMap().value("definition").toString()));
		TEST_ASSERT(inner && inner->sheets().size() == 1);
		if (!inner || inner->sheets().empty())
			return;
		const Sheet& sheet = inner->sheets().front();
		std::vector<Id> elements;
		for (const Instance& instance : sheet.instances())
			elements.push_back(instance.id());
		for (const Wire& wire : sheet.wires())
			elements.push_back(wire.id());
		const std::optional<QRectF> box = framePointBounds(project, sheet, elements);
		const SheetLayout layout = sheetLayout(project, sheet);	// T-218: with the project's title block layout
		const std::optional<QRectF> area = areaAboveTitleBlock(layout);
		TEST_ASSERT(box && area && layout.hasPaper());
		if (!box || !area)
			return;
		TEST_MESSAGE(QStringLiteral("content centre %1,%2, area centre %3,%4")
						 .arg(box->center().x()).arg(box->center().y()).arg(area->center().x()).arg(area->center().y()).toStdString());
		TEST_ASSERT(std::abs(box->center().x() - area->center().x()) <= 1.0);
		TEST_ASSERT(std::abs(box->center().y() - area->center().y()) <= 1.0);
		TEST_ASSERT(area->contains(*box));
		TEST_ASSERT(segmentForm(*inner));

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == opened);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(bytesOf(session) == created);
	}

	// I-031, I-030: S1 and S2 of the latch (a selection one part wide; the holding contact sits beside S2) become block
	// "Start/stop": its body overlaps no part that stays and none of their texts, no wire meets the body, the ports sit top (the
	// rail), right (towards the holding contact) and bottom (the coil), no wire end is loose, and dissolving it gives
	// the netlist back. The title of its symbol clears the port names; inside, each port's name clears every port.
	TEST_FUNCTION(blockClearOfTheRest)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockFromSelectionTestHelpers;

		ProjectSession session;
		std::vector<Id> unused;
		TEST_ASSERT(openLatch(session, unused));
		const Netlist original = netlistOf(session.context().project, session.context().project.root);
		const std::vector<Id> selection{ 4, 6, 25 };	// S1, S2 and the wire between them
		const CommandResult result = session.run(QStringLiteral("block.fromSelection"), { { "elements", idList(selection) }, { "name", "Start/stop" } });
		TEST_ASSERT_M(result.ok, firstCode(result).toStdString());
		if (!result.ok)
			return;
		const Project& project = session.context().project;
		const Definition& root = *project.definition(project.root);
		const Id block = Id(result.data.toMap().value("instance").toULongLong());
		const Instance* placed = root.instance(block);
		const Definition* inner = project.definition(QUuid::fromString(result.data.toMap().value("definition").toString()));
		TEST_ASSERT(placed && inner);
		if (!placed || !inner)
			return;
		const QRectF body(QPointF(placed->position), QSizeF(blockSize(project, *inner)));
		TEST_MESSAGE(QStringLiteral("block at %1,%2 size %3 x %4").arg(placed->position.x()).arg(placed->position.y()).arg(body.width()).arg(body.height()).toStdString());
		for (const Instance& instance : root.sheets().front().instances())
			if (instance.id() != block)
				TEST_ASSERT_M(!instanceBounds(project, instance).intersects(body), std::to_string(instance.id()));
		for (const InstanceLabel& text : instanceLabels(project, root, root.sheets().front().id()))
			if (text.instance != block)
				TEST_ASSERT_M(!text.box.intersects(body), std::to_string(text.instance) + " " + text.key.toStdString());
		for (const Wire& wire : root.sheets().front().wires())
			for (std::size_t k = 1; k < wire.points.size(); ++k)
			{
				const QRectF segment = QRectF(QPointF(wire.points[k - 1]), QPointF(wire.points[k])).normalized();
				const bool meets = segment.right() >= body.left() && segment.left() <= body.right() && segment.bottom() >= body.top()
					&& segment.top() <= body.bottom();
				TEST_ASSERT_M(!meets, std::to_string(wire.id()));
			}

		// The ports' sides.
		std::map<QString, PinSide> sides;
		const std::map<Id, PinPlacement> placements = pinPlacements(project, *inner);
		for (const PinDecl& pin : pinsOf(project, *inner))
			sides[pin.name] = placements.at(pin.id()).side;
		TEST_COMPARE(sides.size(), std::size_t(3));
		int top = 0;
		int right = 0;
		int bottom = 0;
		for (const auto& [name, side] : sides)
		{
			TEST_MESSAGE(name.toStdString() + " side " + std::to_string(int(side)));
			top += side == PinSide::Top ? 1 : 0;
			right += side == PinSide::Right ? 1 : 0;
			bottom += side == PinSide::Bottom ? 1 : 0;
		}
		TEST_ASSERT(top == 1 && right == 1 && bottom == 1);

		const CommandResult erc = session.run(QStringLiteral("erc.run"));
		TEST_ASSERT(countCode(erc, "erc.danglingWireEnd") == 0);

		// The symbol's title clears the port names.
		const std::vector<std::pair<QString, QRectF>> texts = blockSymbolTexts(project, *inner);
		TEST_COMPARE(texts.size(), std::size_t(4));
		for (const auto& [text, box] : texts)
			if (text == QLatin1String("Start/stop"))
				for (const auto& [other, otherBox] : texts)
					if (other != text)
						TEST_ASSERT_M(!box.intersects(otherBox), other.toStdString());

		// Inside: each port's name (the movable text "name") clears every port's drawing.
		const Sheet& content = inner->sheets().front();
		int names = 0;
		for (const Instance& port : content.instances())
		{
			const Definition* definition = project.definition(port.definition);
			if (!definition || definition->behaviour != Keys::kPort)
				continue;
			for (const InstanceLabel& label : instanceLabels(project, *inner, content.id(), QStringLiteral("IEC"), port.id()))
			{
				if (label.key != QLatin1String("name"))
					continue;
				++names;
				for (const Instance& other : content.instances())
					if (const Definition* d = project.definition(other.definition); d && d->behaviour == Keys::kPort)
						TEST_ASSERT_M(!label.box.intersects(drawingBounds(project, other)), std::to_string(port.id()) + " / " + std::to_string(other.id()));
			}
		}
		TEST_COMPARE(names, 3);

		TEST_ASSERT(session.run(QStringLiteral("block.dissolve"), { { "instance", "A1" } }).ok);
		TEST_ASSERT(netlistOf(session.context().project, session.context().project.root) == original);
	}
};

TEST_INSTANTIATE(TST_blockFromSelection);
