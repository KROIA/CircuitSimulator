// @file TST_fragment.h
// @brief The clipboard fragment and commands (T-055, B8): copy -> paste round trip with unknown keys, tag
// renumbering (D-039 Q9), missing definitions added, cut, duplicate, undo, refusals, and the SVG of copy as image.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <QJsonDocument>
#include <QJsonObject>

namespace FragmentTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CommandTestHelpers;

	// Latch ids: coil K1 = instance 8 at (8, 17), its contact = 10 at (12, 12), wire 28 = 8,14 12,14,
	// lamp H1 = 18, contact of K1 = 11, timer T1 = 15.
	constexpr Id kCoil = 8;
	constexpr Id kContact = 10;
	constexpr Id kWire = 28;
	constexpr Id kLamp = 18;

	inline const Definition& rootOf(const CommandContext& context)
	{
		return *context.project.definition(context.project.root);
	}

	inline QString tagOf(const CommandContext& context, Id instance)
	{
		const Definition& block = rootOf(context);
		const Instance* found = block.instance(instance);
		const Device* device = found ? block.device(found->device()) : nullptr;
		return device ? device->tag : QString();
	}

	inline std::vector<Id> idsOf(const CommandResult& result)
	{
		std::vector<Id> ids;
		for (const QVariant& id : result.data.toList())
			ids.push_back(Id(id.toULongLong()));
		return ids;
	}

	inline QVariantList list(std::initializer_list<Id> ids)
	{
		QVariantList items;
		for (Id id : ids)
			items.append(qulonglong(id));
		return items;
	}
}

class TST_fragment : public UnitTest::Test
{
	TEST_CLASS(TST_fragment)
public:
	TST_fragment()
		: Test("TST_fragment")
	{
		ADD_TEST(TST_fragment::copyPasteRoundTrip);
		ADD_TEST(TST_fragment::tagRenumbering);
		ADD_TEST(TST_fragment::missingDefinitionsAdded);
		ADD_TEST(TST_fragment::undoCutDuplicate);
		ADD_TEST(TST_fragment::refusals);
		ADD_TEST(TST_fragment::sheetImages);
	}

private:
	TEST_FUNCTION(copyPasteRoundTrip)
	{
		TEST_START;
		using namespace FragmentTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		// An unknown key of a newer version travels with the copy (T-022).
		context.project.definition(context.project.root)->instance(kCoil)->extra.insert(QStringLiteral("futureKey"), 42);

		context.selection = { kCoil, kContact, kWire };
		const CommandResult copied = registry.run(QStringLiteral("edit.copy"), context);
		TEST_ASSERT(copied.ok && copied.changes.empty());
		const QString json = copied.data.toString();
		TEST_COMPARE(context.clipboard, json.toUtf8());

		// The fragment: one sheet with the three elements (ids kept), device K1, the two part definitions.
		Project fragment;
		Diagnostic problem;
		TEST_ASSERT(readFragment(json.toUtf8(), fragment, problem));
		const Sheet* sheet = fragmentSheet(fragment);
		TEST_ASSERT(sheet && sheet->instances().size() == 2 && sheet->wires().size() == 1);
		TEST_COMPARE(int(fragment.definitions().size()), 3);	// root block, coil, aux contact
		TEST_ASSERT(fragment.root != context.project.root && fragment.id.isNull());
		const Definition& fragmentRoot = *fragment.definition(fragment.root);
		TEST_ASSERT(fragmentRoot.devices().size() == 1 && fragmentRoot.devices().front().tag == "K1");
		TEST_ASSERT(fragmentRoot.instance(kCoil) && fragmentRoot.instance(kCoil)->extra.value("futureKey").toInt() == 42);
		TEST_COMPARE(fragmentAnchor(fragment).value_or(QPoint()), QPoint(8, 12));
		// Written again it gives the same text (the project file writer).
		TEST_COMPARE(QString::fromUtf8(writeProject(fragment)), json);

		// Paste at (40, 30): new ids, the anchor lands there, K1 is taken so the device is K2, the contact stays
		// bound to it, the unknown key is kept, and the pasted elements are the selection.
		const std::size_t devicesBefore = rootOf(context).devices().size();
		const CommandResult pasted = registry.run(QStringLiteral("edit.paste"), context, { { "fragment", json }, { "at", QVariantList{ 40, 30 } } });
		TEST_ASSERT(pasted.ok);
		const std::vector<Id> ids = idsOf(pasted);
		TEST_COMPARE(int(ids.size()), 3);
		TEST_ASSERT(context.selection == ids);
		TEST_ASSERT(std::none_of(ids.begin(), ids.end(), [](Id id) { return id == kCoil || id == kContact || id == kWire; }));
		const Definition& root = rootOf(context);
		const Instance* coil = root.instance(ids[0]);
		const Instance* contact = root.instance(ids[1]);
		const Wire* wire = root.wire(ids[2]);
		TEST_ASSERT(coil && contact && wire);
		if (!coil || !contact || !wire)
			return;
		TEST_COMPARE(coil->position, QPoint(40, 35));
		TEST_COMPARE(contact->position, QPoint(44, 30));
		TEST_ASSERT(wire->points == (std::vector<QPoint>{ QPoint(40, 32), QPoint(44, 32) }));
		TEST_COMPARE(tagOf(context, ids[0]), QString("K2"));
		TEST_COMPARE(contact->device(), coil->device());
		TEST_COMPARE(root.devices().size(), devicesBefore + 1);
		TEST_COMPARE(coil->extra.value("futureKey").toInt(), 42);
		TEST_ASSERT(coil->definition == root.instance(kCoil)->definition);

		// Without `fragment` and `at`: the last copy, at the cursor.
		context.cursor = QPoint(60, 40);
		const CommandResult again = registry.run(QStringLiteral("edit.paste"), context);
		TEST_ASSERT(again.ok);
		TEST_COMPARE(root.instance(idsOf(again)[0])->position, QPoint(60, 45));
		TEST_COMPARE(tagOf(context, idsOf(again)[0]), QString("K3"));

		// The pasted circuit still compiles.
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
	}

	// D-039 Q9: a pasted device whose tag is used gets the next free number; contacts pasted alone stay bound to the
	// device of their tag (web app), and get a new one in a project without it.
	TEST_FUNCTION(tagRenumbering)
	{
		TEST_START;
		using namespace FragmentTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);

		const QString lamp = registry.run(QStringLiteral("edit.copy"), context, { { "elements", list({ kLamp }) } }).data.toString();
		TEST_ASSERT(!lamp.isEmpty());
		const CommandResult first = registry.run(QStringLiteral("edit.paste"), context, { { "fragment", lamp }, { "at", QVariantList{ 40, 10 } } });
		const CommandResult second = registry.run(QStringLiteral("edit.paste"), context, { { "fragment", lamp }, { "at", QVariantList{ 44, 10 } } });
		TEST_ASSERT(first.ok && second.ok);
		TEST_COMPARE(tagOf(context, idsOf(first)[0]), QString("H2"));
		TEST_COMPARE(tagOf(context, idsOf(second)[0]), QString("H3"));

		// Coil and timer together: K1 -> K2, T1 -> T2 (each by its own letters).
		const QString pair = registry.run(QStringLiteral("edit.copy"), context, { { "elements", list({ kCoil, 15 }) } }).data.toString();
		const CommandResult both = registry.run(QStringLiteral("edit.paste"), context, { { "fragment", pair }, { "at", QVariantList{ 50, 10 } } });
		TEST_ASSERT(both.ok);
		TEST_COMPARE(tagOf(context, idsOf(both)[0]), QString("K2"));
		TEST_COMPARE(tagOf(context, idsOf(both)[1]), QString("T2"));

		// A contact alone stays bound to K1.
		const QString contact = registry.run(QStringLiteral("edit.copy"), context, { { "elements", list({ kContact }) } }).data.toString();
		const CommandResult bound = registry.run(QStringLiteral("edit.paste"), context, { { "fragment", contact }, { "at", QVariantList{ 60, 10 } } });
		TEST_ASSERT(bound.ok);
		TEST_COMPARE(rootOf(context).instance(idsOf(bound)[0])->device(), rootOf(context).instance(kCoil)->device());

		// In a new project there is no K1: the contact gets a device K1 of its own.
		TEST_ASSERT(registry.run(QStringLiteral("file.new"), context).ok);
		const CommandResult alone = registry.run(QStringLiteral("edit.paste"), context, { { "fragment", contact }, { "at", QVariantList{ 10, 10 } } });
		TEST_ASSERT(alone.ok);
		TEST_COMPARE(tagOf(context, idsOf(alone)[0]), QString("K1"));
	}

	// Pasting into another project (another app instance) adds the definitions it lacks; undo removes them again.
	TEST_FUNCTION(missingDefinitionsAdded)
	{
		TEST_START;
		using namespace FragmentTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext source;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), source, { { "path", kLatchPath } }).ok);
		source.selection = { kCoil, kContact, kWire, kLamp };
		const QString json = registry.run(QStringLiteral("edit.copy"), source).data.toString();

		ProjectSession target;
		TEST_ASSERT(target.run(QStringLiteral("file.new")).ok);
		const QByteArray empty = writeProject(target.context().project);
		TEST_COMPARE(int(target.context().project.definitions().size()), 1);
		const CommandResult pasted = target.run(QStringLiteral("edit.paste"), { { "fragment", json }, { "at", QVariantList{ 14, 14 } } });
		TEST_ASSERT(pasted.ok);
		const Project& project = target.context().project;
		TEST_COMPARE(int(project.definitions().size()), 4);	// root, coil, aux contact, lamp; not the fragment's root block
		Project fragment;
		Diagnostic problem;
		TEST_ASSERT(readFragment(json.toUtf8(), fragment, problem));
		TEST_ASSERT(project.definition(fragment.root) == nullptr);
		for (Id id : idsOf(pasted))
			if (const Instance* instance = project.definition(project.root)->instance(id))
				TEST_ASSERT(project.definition(instance->definition) != nullptr);
		TEST_COMPARE(target.undoStack().count(), 1);
		TEST_COMPARE(int(target.context().selection.size()), 4);

		TEST_ASSERT(target.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(writeProject(target.context().project), empty);
		TEST_ASSERT(target.context().selection.empty());
		TEST_ASSERT(target.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(int(target.context().project.definitions().size()), 4);
	}

	TEST_FUNCTION(undoCutDuplicate)
	{
		TEST_START;
		using namespace FragmentTestHelpers;

		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QByteArray original = writeProject(session.context().project);

		// Cut is one step: the elements go, the fragment is returned; undo brings them back.
		session.setSelection({ kLamp, 37 });
		const CommandResult cut = session.run(QStringLiteral("edit.cut"));
		TEST_ASSERT(cut.ok && !cut.data.toString().isEmpty());
		TEST_ASSERT(rootOf(session.context()).instance(kLamp) == nullptr && rootOf(session.context()).wire(37) == nullptr);
		TEST_ASSERT(session.context().selection.empty());
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(writeProject(session.context().project), original);

		// Paste of the cut lamp: one step, undone exactly.
		TEST_ASSERT(session.run(QStringLiteral("edit.paste"), { { "at", QVariantList{ 40, 10 } } }).ok);
		TEST_COMPARE(session.undoStack().count(), 1);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(writeProject(session.context().project), original);

		// Duplicate (Ctrl+D): 2 grid right and down, the copy is the selection; one step.
		session.setSelection({ kCoil });
		const CommandResult duplicated = session.run(QStringLiteral("edit.duplicate"));
		TEST_ASSERT(duplicated.ok);
		const std::vector<Id> ids = idsOf(duplicated);
		TEST_ASSERT(ids.size() == 1 && session.context().selection == ids);
		TEST_COMPARE(rootOf(session.context()).instance(ids[0])->position, QPoint(10, 19));
		TEST_COMPARE(tagOf(session.context(), ids[0]), QString("K2"));
		TEST_COMPARE(session.registry().info(QStringLiteral("edit.duplicate"))->defaultShortcut, QKeySequence(Qt::CTRL | Qt::Key_D));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(writeProject(session.context().project), original);
	}

	TEST_FUNCTION(refusals)
	{
		TEST_START;
		using namespace FragmentTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.copy"), context)), QString("edit.noElements"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.duplicate"), context)), QString("edit.noElements"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.paste"), context)), QString("edit.emptyClipboard"));
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.paste"), context, { { "fragment", "{ not json" } })), QString("file.notJson"));
		// A project file without sheets in its root block is no fragment.
		Project noSheet;
		Definition block(Definition::Kind::Block);
		noSheet.root = block.id();
		noSheet.addDefinition(block);
		const CommandResult invalid = registry.run(QStringLiteral("edit.paste"), context, { { "fragment", QString::fromUtf8(writeProject(noSheet)) } });
		TEST_ASSERT(firstCode(invalid) == "file.invalid" && invalid.diagnostics.front().arguments == QStringList{ "/root" });
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.paste"), context, { { "fragment", "x" }, { "at", 5 } })), QString("command.badArgument"));
		// Copy works while simulating; paste does not.
		context.selection = { kLamp };
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("edit.copy"), context).ok);
		TEST_COMPARE(firstCode(registry.run(QStringLiteral("edit.paste"), context)), QString("command.disabled"));
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
	}

	// Content bounds (factored out of the sheet view's fit) and the SVG of copy as image.
	TEST_FUNCTION(sheetImages)
	{
		TEST_START;
		using namespace FragmentTestHelpers;

		Project project;
		Diagnostic problem;
		TEST_ASSERT(loadProject(kLatchPath, project, problem));
		const Definition& block = *project.definition(project.root);
		const Id sheet = block.sheets().front().id();
		const QRectF all = contentBounds(project, block, sheet);
		const QRectF lamp = contentBounds(project, block, sheet, { kLamp });
		TEST_ASSERT(!all.isNull() && !lamp.isNull() && all.contains(lamp) && lamp.width() < all.width());
		TEST_ASSERT(contentBounds(project, block, 999).isNull());

		const QByteArray svg = renderSheetSvg(project, block, sheet, all, 20);
		TEST_ASSERT(svg.contains("<svg") && svg.contains("</svg>"));
		TEST_ASSERT(renderSheetSvg(project, block, sheet, QRectF(), 20).isEmpty());
	}
};

TEST_INSTANTIATE(TST_fragment);
