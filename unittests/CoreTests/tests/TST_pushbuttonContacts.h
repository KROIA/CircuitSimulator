// @file TST_pushbuttonContacts.h
// @brief Pushbutton and switch contacts (T-162, D-058): the contact variants of the library (variantOf, 1 to 4 poles,
// terminals 1-2/3-4 in order for NO and NC alike, T-216); edit.setContacts swaps a pushbutton to its 2-contact variant (embedded from
// the library, undoable) and both poles switch together; a wired pole that would go and a count without a variant are
// refused; separate NO and NC contacts linked to a pushbutton follow it and edit.unlinkContacts unlinks them in one
// undo step; variantOf survives save and load; an old file (revision 2 with a read-only normallyOpen and article
// contacts at the pushbutton's device) loads and saves losslessly, the project check ignores those article contacts
// and the library offers revision 3.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockFromSelection.h"
#include "tests/TST_docSlice.h"
#include "tests/TST_fullErc.h"
#include "tests/TST_library.h"
#include <QTemporaryDir>

namespace PushbuttonContactsTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	// The supply G1 at (2, 10); the pushbutton S1 (`button`) at (8, 4); the lamps H1 at (8, 10) and H2 at (10, 10).
	// L+ runs to S1's first pole (8, 2) and on to (10, 2), where a second pole lands; (8, 6) feeds H1 and (10, 6) H2.
	inline Project twoLamps(const Project& library, const char* button)
	{
		return buildCircuit(library, { { "supply", 2, 10, "G1" }, { button, 8, 4, "S1" }, { "lamp", 8, 10, "H1" }, { "lamp", 10, 10, "H2" } },
							{ { 2, 8, 2, 2 }, { 2, 2, 10, 2 }, { 8, 6, 8, 8 }, { 10, 6, 10, 8 }, { 2, 12, 10, 12 } });
	}

	// The instance with device `tag` in the session's block; nullptr when none.
	inline const Instance* tagged(const ProjectSession& session, const QString& tag)
	{
		const Definition& block = SheetContentTestHelpers::currentBlock(session);
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
				if (const Device* device = block.device(instance.device()); device && device->tag == tag)
					return &instance;
		return nullptr;
	}

	inline const Definition* partOf(const ProjectSession& session, const QString& tag)
	{
		const Instance* instance = tagged(session, tag);
		return instance ? session.context().project.definition(instance->definition) : nullptr;
	}

	// The terminals of the instance tagged `tag`, in pin order.
	inline QStringList terminalsOf(const ProjectSession& session, const QString& tag)
	{
		QStringList terminals;
		const Instance* instance = tagged(session, tag);
		const Definition* part = partOf(session, tag);
		if (instance && part)
			for (const PinDecl& pin : part->pins())
				terminals << SheetContentTestHelpers::currentBlock(session).terminal(session.context().project, { instance->id(), pin.id() });
		return terminals;
	}

	// The instance at grid point `at` in the session's block; 0 when none.
	inline Id instanceAt(const ProjectSession& session, const QPoint& at)
	{
		for (const Sheet& sheet : SheetContentTestHelpers::currentBlock(session).sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.position == at)
					return instance.id();
		return 0;
	}

	inline bool press(ProjectSession& session, bool down)
	{
		return session.run(QStringLiteral("sim.input"), { { "target", "S1.switchManual" }, { "kind", "set" }, { "value", down } }).ok
			&& session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok;
	}
}

class TST_pushbuttonContacts : public UnitTest::Test
{
	TEST_CLASS(TST_pushbuttonContacts)
public:
	TST_pushbuttonContacts()
		: Test("TST_pushbuttonContacts")
	{
		ADD_TEST(TST_pushbuttonContacts::libraryVariants);
		ADD_TEST(TST_pushbuttonContacts::twoContactsSwitchTogether);
		ADD_TEST(TST_pushbuttonContacts::setContactsRefusals);
		ADD_TEST(TST_pushbuttonContacts::linkedContactsFollow);
		ADD_TEST(TST_pushbuttonContacts::variantRoundTrip);
		ADD_TEST(TST_pushbuttonContacts::oldFileLoads);
	}

private:
	// Every pushbutton and switch family has 1 to 4 contacts; the variants name their base, have 2N pins two grid
	// apart and keep normallyOpen hidden; the main switch has no variants.
	TEST_FUNCTION(libraryVariants)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project empty;
		const std::vector<Project> libraries{ library };
		for (const char* base : { "pb_no", "pb_nc", "sw_no", "sw_nc" })
		{
			const Definition* part = library.definition(stableId(base));
			TEST_ASSERT(part != nullptr);
			if (!part)
				continue;
			TEST_ASSERT(part->variantOf.isNull());
			// Pushbutton operator to SN EN 60617 (T-189), the tag left of the symbol (T-216), the mirror below left (T-224);
			// the NC parts one more for the blade crossing the fixed contact (T-230).
			TEST_COMPARE(part->revision, (QByteArray(base).startsWith("pb_") ? 6 : 5) + (QByteArray(base).endsWith("_nc") ? 1 : 0));
			for (const ParameterDecl& parameter : part->parameters)
				TEST_ASSERT_M(parameter.key != Keys::kNormallyOpen || parameter.exposure == Exposure::Hidden, base);
			const std::vector<ContactVariant> variants = contactVariants(empty, libraries, *part);
			TEST_COMPARE(variants.size(), std::size_t(4));
			for (std::size_t k = 0; k < variants.size(); ++k)
			{
				const Definition& variant = *variants[k].definition;
				TEST_COMPARE(variants[k].contacts, int(k + 1));
				TEST_COMPARE(variant.pins().size(), 2 * (k + 1));
				if (k > 0)
				{
					TEST_ASSERT(variant.variantOf == part->id());
					TEST_ASSERT(variant.behaviour == part->behaviour && variant.drives == part->drives);
					TEST_ASSERT(variant.pins().back().position == QPoint(2 * int(k), 2));
				}
			}
		}
		const Definition* mainSwitch = library.definition(stableId("sw3"));
		TEST_ASSERT(mainSwitch && contactVariants(empty, libraries, *mainSwitch).empty());
		TEST_COMPARE(mainSwitch ? mainSwitch->revision : 0, 6);	// disconnector mark (T-189), tag left (T-216), mirror below left (T-224)
	}

	// edit.setContacts gives S1 two contacts (1-2, 3-4) from the library; pressing S1 lights both lamps, releasing
	// it puts both out; undo returns to one contact.
	TEST_FUNCTION(twoContactsSwitchTogether)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PushbuttonContactsTestHelpers;
		using DocSliceTestHelpers::flag;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, twoLamps(loadOrEmpty(kLibraryPath), "pb_no"), dir, QStringLiteral("two.csim")));
		TEST_COMPARE(terminalsOf(session, "S1"), (QStringList{ "1", "2" }));
		const CommandResult set = session.run(QStringLiteral("edit.setContacts"), { { "instance", "S1" }, { "contacts", 2 } });
		TEST_ASSERT_M(set.ok, set.diagnostics.empty() ? std::string() : set.diagnostics.front().code.toStdString());
		const Definition* part = partOf(session, "S1");
		TEST_ASSERT(part && part->variantOf == stableId("pb_no") && part->pins().size() == 4);
		TEST_COMPARE(terminalsOf(session, "S1"), (QStringList{ "1", "2", "3", "4" }));

		const CommandResult start = session.run(QStringLiteral("sim.start"));
		TEST_ASSERT_M(start.ok, start.diagnostics.empty() ? std::string() : diagnosticLine(start.diagnostics.front()).toStdString());
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(!flag(session, "H1.on") && !flag(session, "H2.on"));
		TEST_ASSERT(press(session, true));
		TEST_ASSERT(flag(session, "S1.closed"));
		TEST_ASSERT(flag(session, "H1.on"));
		TEST_ASSERT(flag(session, "H2.on"));
		TEST_ASSERT(press(session, false));
		TEST_ASSERT(!flag(session, "H1.on") && !flag(session, "H2.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		part = partOf(session, "S1");
		TEST_ASSERT(part && part->id() == stableId("pb_no"));
		TEST_COMPARE(terminalsOf(session, "S1"), (QStringList{ "1", "2" }));
	}

	// A pole with wires is not removed; a count without a variant and a part without variants are refused; an unwired
	// pole goes. A refusal changes nothing.
	TEST_FUNCTION(setContactsRefusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PushbuttonContactsTestHelpers;
		using CommandTestHelpers::firstCode;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, twoLamps(loadOrEmpty(kLibraryPath), "pb_nc_2"), dir, QStringLiteral("wired.csim")));
		TEST_COMPARE(terminalsOf(session, "S1"), (QStringList{ "1", "2", "3", "4" }));
		const CommandResult wired = session.run(QStringLiteral("edit.setContacts"), { { "instance", "S1" }, { "contacts", 1 } });
		TEST_COMPARE(firstCode(wired), QString("edit.contactWired"));
		TEST_ASSERT(!wired.diagnostics.empty() && wired.diagnostics.front().arguments == (QStringList{ "S1", "3" }));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setContacts"), { { "instance", "S1" }, { "contacts", 5 } })), QString("edit.noContactVariant"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setContacts"), { { "instance", "H1" }, { "contacts", 2 } })), QString("edit.noContactVariant"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setContacts"), { { "instance", "S1" }, { "contacts", 1.5 } })), QString("command.badArgument"));
		TEST_ASSERT(partOf(session, "S1") && partOf(session, "S1")->id() == stableId("pb_nc_2"));

		// Up to 4 and back to 3: the fourth pole has no wires.
		TEST_ASSERT(session.run(QStringLiteral("edit.setContacts"), { { "instance", "S1" }, { "contacts", 4 } }).ok);
		TEST_COMPARE(terminalsOf(session, "S1"), (QStringList{ "1", "2", "3", "4", "5", "6", "7", "8" }));
		TEST_ASSERT(session.run(QStringLiteral("edit.setContacts"), { { "instance", "S1" }, { "contacts", 3 } }).ok);
		TEST_ASSERT(partOf(session, "S1") && partOf(session, "S1")->id() == stableId("pb_nc_3"));
	}

	// An aux NO K1 and an aux NC linked to S1 (the bind command) follow the pushbutton: H1 lights while S1 is pressed,
	// H2 while it is not. edit.unlinkContacts unlinks both in one undo step.
	TEST_FUNCTION(linkedContactsFollow)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PushbuttonContactsTestHelpers;
		using CommandTestHelpers::firstCode;
		using DocSliceTestHelpers::flag;

		// S1 at (30, 4) is not wired; the aux NO at (8, 4) feeds H1 and the aux NC at (10, 4) feeds H2.
		const Project circuit = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "supply", 2, 10, "G1" }, { "no", 8, 4, "" }, { "nc", 10, 4, "" }, { "lamp", 8, 10, "H1" }, { "lamp", 10, 10, "H2" }, { "pb_no", 30, 4, "S1" } },
			{ { 2, 8, 2, 2 }, { 2, 2, 10, 2 }, { 8, 6, 8, 8 }, { 10, 6, 10, 8 }, { 2, 12, 10, 12 } });
		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, circuit, dir, QStringLiteral("linked.csim")));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.unlinkContacts"), { { "instance", "S1" } })), QString("edit.noLinkedContacts"));
		const Instance* button = tagged(session, "S1");
		TEST_ASSERT(button != nullptr);
		if (!button)
			return;
		const Id buttonId = button->id();
		const Id device = button->device();
		const Id auxNo = instanceAt(session, { 8, 4 });
		const Id auxNc = instanceAt(session, { 10, 4 });
		TEST_ASSERT(auxNo != 0 && auxNc != 0);
		TEST_ASSERT(session.run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(auxNo) }, { "device", "S1" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(auxNc) }, { "device", "S1" } }).ok);
		const Definition& block = SheetContentTestHelpers::currentBlock(session);
		TEST_COMPARE(linkedInstances(session.context().project, block, buttonId).size(), std::size_t(2));

		const CommandResult start = session.run(QStringLiteral("sim.start"));
		TEST_ASSERT_M(start.ok, start.diagnostics.empty() ? std::string() : diagnosticLine(start.diagnostics.front()).toStdString());
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(!flag(session, "H1.on") && flag(session, "H2.on"));
		TEST_ASSERT(press(session, true));
		TEST_ASSERT(flag(session, "H1.on") && !flag(session, "H2.on"));
		TEST_ASSERT(press(session, false));
		TEST_ASSERT(!flag(session, "H1.on") && flag(session, "H2.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);

		TEST_ASSERT(session.run(QStringLiteral("edit.unlinkContacts"), { { "instance", qulonglong(buttonId) } }).ok);
		const Definition& unlinked = SheetContentTestHelpers::currentBlock(session);
		TEST_ASSERT(unlinked.instance(auxNo) && unlinked.instance(auxNo)->device() == 0);
		TEST_ASSERT(unlinked.instance(auxNc) && unlinked.instance(auxNc)->device() == 0);
		TEST_ASSERT(unlinked.instance(buttonId) && unlinked.instance(buttonId)->device() == device);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(linkedInstances(session.context().project, SheetContentTestHelpers::currentBlock(session), buttonId).size(), std::size_t(2));
	}

	// variantOf is written as a UUID text and read back; a new part made from a variant is no variant.
	TEST_FUNCTION(variantRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PushbuttonContactsTestHelpers;

		const Project project = twoLamps(loadOrEmpty(kLibraryPath), "sw_no_3");
		const QByteArray written = writeProject(project);
		TEST_ASSERT(written.contains(("\"variantOf\": \"" + stableId("sw_no").toString(QUuid::WithoutBraces) + "\"").toUtf8()));
		Project again;
		Diagnostic error;
		TEST_ASSERT(readProject(written, again, error));
		const Definition* variant = again.definition(stableId("sw_no_3"));
		TEST_ASSERT(variant && variant->variantOf == stableId("sw_no") && variant->pins().size() == 6);
		TEST_ASSERT(writeProject(again) == written);
	}

	// A project saved before T-162: S1 is pb_no at revision 2 with a read-only normallyOpen, its device states 1 NO
	// contact although S1 and two linked aux NO contacts make 3. It loads and saves unchanged, the check finds no
	// tooManyContacts, and the library offers revision 5 (3 hid it, 4 is the T-189 symbol, 5 the tag on the left, T-216), after which normallyOpen is hidden and the article stays.
	TEST_FUNCTION(oldFileLoads)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace PushbuttonContactsTestHelpers;
		using FullErcTestHelpers::withCode;

		const Project library = loadOrEmpty(kLibraryPath);
		Project old = buildCircuit(library, { { "supply", 2, 10, "G1" }, { "pb_no", 8, 10, "S1" }, { "no", 14, 10, "S1" }, { "no", 20, 10, "S1" } },
								   { { 2, 8, 20, 8 }, { 2, 12, 20, 12 } });
		Definition* button = old.definition(stableId("pb_no"));
		TEST_ASSERT(button != nullptr);
		if (!button)
			return;
		button->revision = 2;
		button->origin = DefinitionOrigin{ library.id, library.properties.title, 2, {} };	// placed from the library
		button->changeNotes.erase(std::remove_if(button->changeNotes.begin(), button->changeNotes.end(), [](const ChangeNote& note) { return note.revision > 2; }),
								  button->changeNotes.end());
		for (ParameterDecl& parameter : button->parameters)
			if (parameter.key == Keys::kNormallyOpen)
				parameter.exposure = Exposure::ReadOnly;
		Definition& root = FullErcTestHelpers::rootOf(old);
		Device* device = root.device(DocSliceTestHelpers::deviceTagged(root, "S1"));
		TEST_ASSERT(device != nullptr);
		if (!device)
			return;
		device->article.contacts.no = 1;
		const QByteArray bytes = writeProject(old);

		Project loaded;
		Diagnostic error;
		TEST_ASSERT(readProject(bytes, loaded, error));
		TEST_ASSERT(writeProject(loaded) == bytes);
		const CompileResult checked = compile(loaded, loaded.root);
		TEST_COMPARE(withCode(checked.diagnostics, "erc.tooManyContacts").size(), std::size_t(0));

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, loaded, dir, QStringLiteral("old.csim")));
		const QVariantList outdated = session.run(QStringLiteral("query.outdatedDefinitions")).data.toList();
		bool offered = false;
		for (const QVariant& entry : outdated)
			offered = offered || (entry.toMap().value(QStringLiteral("offered")).toInt() == 6 && entry.toMap().value(QStringLiteral("revision")).toInt() == 2);
		TEST_ASSERT(offered);
		TEST_ASSERT(session.run(QStringLiteral("library.update")).ok);
		const Definition* updated = session.context().project.definition(stableId("pb_no"));
		TEST_ASSERT(updated && (updated->origin.revision > 0 ? updated->origin.revision : updated->revision) == 6);
		if (updated)
			for (const ParameterDecl& parameter : updated->parameters)
				TEST_ASSERT(parameter.key != Keys::kNormallyOpen || parameter.exposure == Exposure::Hidden);
		const Definition& block = SheetContentTestHelpers::currentBlock(session);
		const Device* kept = block.device(DocSliceTestHelpers::deviceTagged(block, "S1"));
		TEST_ASSERT(kept && kept->article.contacts.no == 1);
	}
};

TEST_INSTANTIATE(TST_pushbuttonContacts);
