// @file TST_contactList.h
// @brief Contact lists of pushbuttons and switches (T-221): edit.addContact / edit.removeContact / edit.setContactTypes
// give one placed switch 1 to 8 contacts in its own symbol (no extra tag, no mirror); a new contact copies the last
// one's type; the pins stay on the grid and number 1-2, 3-4, ... (T-216); the symbol grows by 2 per contact; all
// contacts switch together, NO and NC mixed; a wired contact, a 9th contact, the last contact and a part without
// contacts are refused; each step is one undo step; the per-instance key `contacts` round-trips and is not written
// for a switch with its own contacts, so older files keep their bytes.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockFromSelection.h"
#include "tests/TST_docSlice.h"
#include "tests/TST_library.h"
#include "tests/TST_pushbuttonContacts.h"
#include <QTemporaryDir>

namespace ContactListTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	// The part the instance tagged `tag` shows: its definition with the instance's contact list.
	inline const Definition* shownPart(const ProjectSession& session, const QString& tag)
	{
		const Instance* instance = PushbuttonContactsTestHelpers::tagged(session, tag);
		return instance ? session.context().project.definitionOf(*instance) : nullptr;
	}

	// The terminals of the instance tagged `tag` in the pin order of the part it shows.
	inline QStringList shownTerminals(const ProjectSession& session, const QString& tag)
	{
		QStringList terminals;
		const Instance* instance = PushbuttonContactsTestHelpers::tagged(session, tag);
		const Definition* part = shownPart(session, tag);
		if (instance && part)
			for (const PinDecl& pin : part->pins())
				terminals << SheetContentTestHelpers::currentBlock(session).terminal(session.context().project, { instance->id(), pin.id() });
		return terminals;
	}

	// The contact list stored at the instance tagged `tag` (empty: the part's own).
	inline std::vector<bool> storedContacts(const ProjectSession& session, const QString& tag)
	{
		const Instance* instance = PushbuttonContactsTestHelpers::tagged(session, tag);
		return instance ? instance->contacts : std::vector<bool>{ true, true, true, true, true, true, true, true, true };
	}

	inline double symbolWidth(const Definition* part)
	{
		return part && !part->symbols.empty() ? part->symbols.begin()->second.bounds.width() : -1.0;
	}

	// `bytes` without white space, so a key test does not depend on the writer's indentation.
	inline QByteArray compact(QByteArray bytes)
	{
		bytes.replace(' ', "").replace('\n', "").replace('\r', "").replace('\t', "");
		return bytes;
	}

	// Whether some instance in `bytes` has its own contact list (an article's contacts are an object, not a list).
	inline bool hasContactList(const QByteArray& bytes)
	{
		return compact(bytes).contains("\"contacts\":[");
	}

	inline QString code(const CommandResult& result)
	{
		return result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
	}
}

class TST_contactList : public UnitTest::Test
{
	TEST_CLASS(TST_contactList)
public:
	TST_contactList()
		: Test("TST_contactList")
	{
		ADD_TEST(TST_contactList::libraryParts);
		ADD_TEST(TST_contactList::oneToEightContacts);
		ADD_TEST(TST_contactList::allContactsSwitch);
		ADD_TEST(TST_contactList::refusals);
		ADD_TEST(TST_contactList::undoSteps);
		ADD_TEST(TST_contactList::formatRoundTrip);
		ADD_TEST(TST_contactList::oldFilesKeepBytes);
	}

private:
	// Every pushbutton, switch and position switch (and their 2-4 variants) takes a contact list; the main switch,
	// a coil's contact and a lamp do not. Their own list follows normallyOpen.
	TEST_FUNCTION(libraryParts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		for (const char* name : { "pb_no", "pb_nc", "sw_no", "sw_nc", "ps_no", "ps_nc", "pb_nc_2", "sw_no_4" })
		{
			const Definition* part = library.definition(stableId(name));
			TEST_ASSERT_M(part && takesContactList(*part), name);
		}
		for (const char* name : { "sw3", "no", "nc", "lamp", "coil" })
		{
			const Definition* part = library.definition(stableId(name));
			TEST_ASSERT_M(part && !takesContactList(*part), name);
		}
		const Definition* nc2 = library.definition(stableId("pb_nc_2"));
		TEST_ASSERT(nc2 && ownContacts(*nc2) == (std::vector<bool>{ false, false }));
		TEST_COMPARE(contactTypeName(true), QString("no"));
		TEST_COMPARE(contactTypeName(false), QString("nc"));
		TEST_ASSERT(contactTypeOf("nc") == std::optional<bool>(false) && !contactTypeOf("NO").has_value());
	}

	// + seven times takes S1 from 1 to 8 contacts: pins (2k, -2) and (2k, 2), terminals 1-2 ... 15-16, the
	// symbol 2 wider per contact; the definition stays the library's; - seven times returns to the part's own list.
	TEST_FUNCTION(oneToEightContacts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactListTestHelpers;
		using PushbuttonContactsTestHelpers::tagged;

		QTemporaryDir dir;
		ProjectSession session;
		const Project circuit = buildCircuit(loadOrEmpty(kLibraryPath), { { "pb_nc", 8, 4, "S1" } }, {});
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, circuit, dir, QStringLiteral("eight.csim")));
		const double width = symbolWidth(shownPart(session, "S1"));
		TEST_ASSERT(width > 0.0);
		for (int count = 1; count <= kMaxContacts; ++count)
		{
			if (count > 1)
			{
				const CommandResult added = session.run(QStringLiteral("edit.addContact"), { { "instance", "S1" } });
				TEST_ASSERT_M(added.ok, code(added).toStdString());
			}
			const Definition* part = shownPart(session, "S1");
			TEST_ASSERT(part != nullptr);
			if (!part)
				return;
			TEST_ASSERT(tagged(session, "S1")->definition == stableId("pb_nc"));
			TEST_ASSERT(part->id() == stableId("pb_nc"));
			TEST_COMPARE(part->pins().size(), std::size_t(2 * count));
			QStringList expected;
			for (int k = 0; k < count; ++k)
			{
				const PinDecl& top = part->pins()[std::size_t(2 * k)];
				const PinDecl& bottom = part->pins()[std::size_t(2 * k + 1)];
				TEST_ASSERT(top.id() == Id(2 * k + 1) && top.position == QPoint(2 * k, -2));
				TEST_ASSERT(bottom.id() == Id(2 * k + 2) && bottom.position == QPoint(2 * k, 2));
				expected << QString::number(2 * k + 1) << QString::number(2 * k + 2);
			}
			TEST_COMPARE(shownTerminals(session, "S1"), expected);
			TEST_ASSERT(std::abs(symbolWidth(part) - (width + 2.0 * (count - 1))) < 1e-9);
			TEST_COMPARE(contactsOf(*session.context().project.definition(stableId("pb_nc")), *tagged(session, "S1")), std::vector<bool>(std::size_t(count), false));
		}
		TEST_COMPARE(code(session.run(QStringLiteral("edit.addContact"), { { "instance", "S1" } })), QString("edit.contactCount"));
		for (int count = kMaxContacts; count > 1; --count)
			TEST_ASSERT(session.run(QStringLiteral("edit.removeContact"), { { "instance", "S1" } }).ok);
		TEST_ASSERT(storedContacts(session, "S1").empty());
		TEST_COMPARE(shownTerminals(session, "S1"), (QStringList{ "1", "2" }));
	}

	// S1 with "no,nc" (pole 2 at x 10 feeds H2) and with "nc,no": pressing S1 switches both contacts together.
	// S1.closed is the first contact's state.
	TEST_FUNCTION(allContactsSwitch)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactListTestHelpers;
		using DocSliceTestHelpers::flag;
		using PushbuttonContactsTestHelpers::press;

		for (const bool firstOpen : { true, false })
		{
			QTemporaryDir dir;
			ProjectSession session;
			TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, PushbuttonContactsTestHelpers::twoLamps(loadOrEmpty(kLibraryPath), "pb_no"), dir, QStringLiteral("mixed.csim")));
			const CommandResult set = session.run(QStringLiteral("edit.setContactTypes"), { { "instance", "S1" }, { "contacts", firstOpen ? "no, NC" : "nc,no" } });
			TEST_ASSERT_M(set.ok, code(set).toStdString());
			TEST_ASSERT(storedContacts(session, "S1") == (std::vector<bool>{ firstOpen, !firstOpen }));
			TEST_COMPARE(shownTerminals(session, "S1"), (QStringList{ "1", "2", "3", "4" }));
			const CommandResult start = session.run(QStringLiteral("sim.start"));
			TEST_ASSERT_M(start.ok, start.diagnostics.empty() ? std::string() : diagnosticLine(start.diagnostics.front()).toStdString());
			TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
			TEST_ASSERT(flag(session, "H1.on") == !firstOpen);
			TEST_ASSERT(flag(session, "H2.on") == firstOpen);
			TEST_ASSERT(flag(session, "S1.closed") == !firstOpen);
			TEST_ASSERT(press(session, true));
			TEST_ASSERT(flag(session, "H1.on") == firstOpen);
			TEST_ASSERT(flag(session, "H2.on") == !firstOpen);
			TEST_ASSERT(flag(session, "S1.closed") == firstOpen);
			TEST_ASSERT(press(session, false));
			TEST_ASSERT(flag(session, "H1.on") == !firstOpen);
			TEST_ASSERT(flag(session, "H2.on") == firstOpen);
			TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		}
	}

	// A wired second contact is not removed (the message names terminal 3); a 9th contact, removing the last one, a
	// lamp and a bad type text are refused. A refusal changes nothing.
	TEST_FUNCTION(refusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactListTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, PushbuttonContactsTestHelpers::twoLamps(loadOrEmpty(kLibraryPath), "pb_no"), dir, QStringLiteral("wired.csim")));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.removeContact"), { { "instance", "S1" } })), QString("edit.lastContact"));
		TEST_ASSERT(session.run(QStringLiteral("edit.addContact"), { { "instance", "S1" } }).ok);
		TEST_ASSERT(storedContacts(session, "S1") == (std::vector<bool>{ true, true }));
		const CommandResult wired = session.run(QStringLiteral("edit.removeContact"), { { "instance", "S1" } });
		TEST_COMPARE(code(wired), QString("edit.contactWired"));
		TEST_ASSERT(!wired.diagnostics.empty() && wired.diagnostics.front().arguments == (QStringList{ "S1", "3" }));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.setContactTypes"), { { "instance", "S1" }, { "contacts", "nc" } })), QString("edit.contactWired"));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.addContact"), { { "instance", "H1" } })), QString("edit.noContactList"));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.setContactTypes"), { { "instance", "S1" }, { "contacts", "no,xx" } })), QString("command.badArgument"));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.setContactTypes"), { { "instance", "S1" }, { "contacts", "no,no,no,no,no,no,no,no,no" } })), QString("edit.contactCount"));
		TEST_ASSERT(storedContacts(session, "S1") == (std::vector<bool>{ true, true }));
		// The type of a wired contact may change.
		TEST_ASSERT(session.run(QStringLiteral("edit.setContactTypes"), { { "instance", "S1" }, { "contacts", "no,nc" } }).ok);
		TEST_ASSERT(storedContacts(session, "S1") == (std::vector<bool>{ true, false }));
	}

	// + + - is three undo steps; undo walks back to the part's own list and redo forward again.
	TEST_FUNCTION(undoSteps)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactListTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, buildCircuit(loadOrEmpty(kLibraryPath), { { "sw_no", 8, 4, "S1" } }, {}), dir, QStringLiteral("undo.csim")));
		TEST_ASSERT(session.run(QStringLiteral("edit.addContact"), { { "instance", "S1" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.addContact"), { { "instance", "S1" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.removeContact"), { { "instance", "S1" } }).ok);
		TEST_ASSERT(storedContacts(session, "S1") == (std::vector<bool>{ true, true }));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(storedContacts(session, "S1") == (std::vector<bool>{ true, true, true }));
		TEST_COMPARE(shownTerminals(session, "S1").size(), qsizetype(6));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(storedContacts(session, "S1").empty());
		TEST_COMPARE(shownTerminals(session, "S1"), (QStringList{ "1", "2" }));
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_ASSERT(storedContacts(session, "S1") == (std::vector<bool>{ true, true }));
	}

	// The list is written as "contacts": ["no", "nc", ...] and read back; a count outside 1..8 is invalid and an
	// unknown type unsupported.
	TEST_FUNCTION(formatRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactListTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, buildCircuit(loadOrEmpty(kLibraryPath), { { "ps_nc", 8, 4, "B1" } }, {}), dir, QStringLiteral("format.csim")));
		TEST_ASSERT(session.run(QStringLiteral("edit.setContactTypes"), { { "instance", "B1" }, { "contacts", "nc,no,nc" } }).ok);
		const QByteArray written = writeProject(session.context().project);
		TEST_ASSERT(compact(written).contains("\"contacts\":[\"nc\",\"no\",\"nc\"]"));
		const qsizetype at = written.indexOf("\"contacts\"");
		TEST_ASSERT(at >= 0);
		Project again;
		Diagnostic error;
		TEST_ASSERT(readProject(written, again, error));
		bool found = false;
		for (const Sheet& sheet : again.definition(again.root)->sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.definition == stableId("ps_nc"))
				{
					found = true;
					TEST_ASSERT(instance.contacts == (std::vector<bool>{ false, true, false }));
					TEST_ASSERT(again.definitionOf(instance) && again.definitionOf(instance)->pins().size() == 6);
				}
		TEST_ASSERT(found);
		TEST_ASSERT(writeProject(again) == written);

		// An empty list and an unknown type, written into the same file.
		const qsizetype open = written.indexOf('[', at);
		const qsizetype close = written.indexOf(']', at);
		Project broken;
		TEST_ASSERT(!readProject(written.left(open + 1) + written.mid(close), broken, error));
		TEST_COMPARE(error.code, QString("file.invalid"));
		TEST_ASSERT(!readProject(written.left(open + 1) + "\"nx\"" + written.mid(close), broken, error));
		TEST_COMPARE(error.code, QString("file.unsupported"));
	}

	// A file without lists is read and written byte for byte; a switch whose list equals its part's own (set or
	// reached by + then -) writes no key, so the bytes stay those of the file before.
	TEST_FUNCTION(oldFilesKeepBytes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactListTestHelpers;

		const Project circuit = PushbuttonContactsTestHelpers::twoLamps(loadOrEmpty(kLibraryPath), "sw_nc_2");
		const QByteArray bytes = writeProject(circuit);
		TEST_ASSERT(!hasContactList(bytes));
		Project loaded;
		Diagnostic error;
		TEST_ASSERT(readProject(bytes, loaded, error));
		TEST_ASSERT(writeProject(loaded) == bytes);

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, loaded, dir, QStringLiteral("old.csim")));
		const QByteArray before = writeProject(session.context().project);
		TEST_ASSERT(session.run(QStringLiteral("edit.setContactTypes"), { { "instance", "S1" }, { "contacts", "nc,nc" } }).ok);
		TEST_ASSERT(storedContacts(session, "S1").empty());
		TEST_ASSERT(session.run(QStringLiteral("edit.addContact"), { { "instance", "S1" } }).ok);
		TEST_ASSERT(storedContacts(session, "S1") == (std::vector<bool>{ false, false, false }));
		TEST_ASSERT(hasContactList(writeProject(session.context().project)));
		TEST_ASSERT(session.run(QStringLiteral("edit.removeContact"), { { "instance", "S1" } }).ok);
		TEST_ASSERT(storedContacts(session, "S1").empty());
		TEST_ASSERT(writeProject(session.context().project) == before);
	}
};

TEST_INSTANTIATE(TST_contactList);
