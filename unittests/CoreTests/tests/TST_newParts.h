// @file TST_newParts.h
// @brief Lamp colour and new parts (T-163, T-164, D-058): the library's lamp (revision 2, colour parameter with six
// presets), horn, position switches with variants, selector switch 0-I-II, terminal and socket outlet; edit.setParameter
// sets a lamp colour in one undo step and refuses a value that is no colour; the horn sounds; the position switches are
// momentary and switch with Link Contacts and as variants; the selector latches in 0, I and II by click and select
// actions; terminals placed one after another number themselves on one strip, edit.setStrip moves one to another
// strip, a terminal passes its net through and the BOM lists one row item per terminal; the new parts survive save and
// load; an old file with the revision 1 lamp loads and saves byte-identical and the library offers revision 2.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockFromSelection.h"
#include "tests/TST_docSlice.h"
#include "tests/TST_library.h"
#include "tests/TST_pushbuttonContacts.h"
#include <QTemporaryDir>
#include <QTimeZone>

namespace NewPartsTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	inline QString firstCode(const CommandResult& result)
	{
		return result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
	}

	inline double number(ProjectSession& session, const QString& signal)
	{
		const CommandResult result = session.run(QStringLiteral("query.signal"), { { "signal", signal } });
		return result.ok ? result.data.toDouble() : -1.0;
	}

	inline bool start(ProjectSession& session)
	{
		return session.run(QStringLiteral("sim.start")).ok && session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok;
	}

	// One click on `target` (an action): set true, a step, set false, a step.
	inline bool click(ProjectSession& session, const QString& target)
	{
		for (const bool down : { true, false })
			if (!session.run(QStringLiteral("sim.input"), { { "target", target }, { "kind", "set" }, { "value", down } }).ok
				|| !session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok)
				return false;
		return true;
	}

	inline bool hold(ProjectSession& session, const QString& target, bool down)
	{
		return session.run(QStringLiteral("sim.input"), { { "target", target }, { "kind", "set" }, { "value", down } }).ok
			&& session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok;
	}

	// The supply G1 at (2, 10), the lamp H1 at (8, 10) wired to it.
	inline Project oneLamp(const Project& library)
	{
		return buildCircuit(library, { { "supply", 2, 10, "G1" }, { "lamp", 8, 10, "H1" } }, { { 2, 8, 8, 8 }, { 2, 12, 8, 12 } });
	}

	// The value of the lamp H1's colour in the session; empty when it has none.
	inline QString colourOf(const ProjectSession& session)
	{
		const Instance* lamp = PushbuttonContactsTestHelpers::tagged(session, "H1");
		if (!lamp)
			return QStringLiteral("<no lamp>");
		const auto found = lamp->parameters.find(QStringLiteral("colour"));
		const QString* text = found == lamp->parameters.end() ? nullptr : std::get_if<QString>(&found->second);
		return text ? *text : QString();
	}

	// The terminals of the session's block as "<strip>:<number>", in instance id order.
	inline QStringList stripTerminals(const ProjectSession& session)
	{
		QStringList out;
		const Definition& block = SheetContentTestHelpers::currentBlock(session);
		const Project& project = session.context().project;
		std::vector<const Instance*> terminals;
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
				if (const Definition* part = project.definition(instance.definition); part && isStripTerminal(project, *part))
					terminals.push_back(&instance);
		std::sort(terminals.begin(), terminals.end(), [](const Instance* a, const Instance* b) { return a->id() < b->id(); });
		for (const Instance* instance : terminals)
		{
			const Device* device = block.device(instance->device());
			const Definition* part = project.definition(instance->definition);
			out << (device ? device->tag : QStringLiteral("?")) + QLatin1Char(':') + block.terminal(project, { instance->id(), pinsOf(project, *part).front().id() });
		}
		return out;
	}
}

class TST_newParts : public UnitTest::Test
{
	TEST_CLASS(TST_newParts)
public:
	TST_newParts()
		: Test("TST_newParts")
	{
		ADD_TEST(TST_newParts::libraryParts);
		ADD_TEST(TST_newParts::lampColour);
		ADD_TEST(TST_newParts::oldLampFile);
		ADD_TEST(TST_newParts::hornSounds);
		ADD_TEST(TST_newParts::positionSwitches);
		ADD_TEST(TST_newParts::selectorPositions);
		ADD_TEST(TST_newParts::terminalNumbering);
		ADD_TEST(TST_newParts::terminalPassesThrough);
		ADD_TEST(TST_newParts::roundTrip);
	}

private:
	// The library has the lamp at revision 2 with a colour parameter (yellow, six presets) and the new parts with
	// their behaviours, tag letters and categories; the position switches have 1 to 4 contacts.
	TEST_FUNCTION(libraryParts)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Definition* lamp = library.definition(stableId("lamp"));
		TEST_ASSERT(lamp != nullptr);
		if (!lamp)
			return;
		TEST_COMPARE(lamp->revision, 2);
		const ParameterDecl* colour = lamp->parameter(QStringLiteral("colour"));
		TEST_ASSERT(colour != nullptr);
		if (colour)
		{
			TEST_COMPARE(colour->format, kColourFormat);
			TEST_ASSERT(colour->defaultValue == ParameterValue(QStringLiteral("#fcc419")));
			TEST_COMPARE(colour->choices.size(), std::size_t(6));
			TEST_ASSERT(colour->exposure == Exposure::Editable);
		}

		struct Expected
		{
			const char* name;
			QString behaviour;
			const char* tagLetter;
			const char* category;
			std::size_t pins;
		};
		const Expected parts[] = { { "horn", Keys::kLoad, "P", "loads", 2 },
								   { "ps_no", Keys::kContact, "B", "manualControls", 2 },
								   { "ps_nc", Keys::kContact, "B", "manualControls", 2 },
								   { "selector", Keys::kSelector, "S", "manualControls", 4 },
								   { "terminal", Keys::kTerminal, "X", "terminals", 1 },
								   { "socket", Keys::kTerminal, "X", "terminals", 3 } };
		for (const Expected& expected : parts)
		{
			const Definition* part = library.definition(stableId(expected.name));
			TEST_ASSERT_M(part != nullptr, expected.name);
			if (!part)
				continue;
			TEST_COMPARE(part->behaviour, expected.behaviour);
			TEST_COMPARE(part->tagLetter, QString(expected.tagLetter));
			TEST_COMPARE(part->category, QString(expected.category));
			TEST_COMPARE(part->pins().size(), expected.pins);
			TEST_ASSERT(!localized(part->name, QStringLiteral("de")).isEmpty() && !localized(part->name, QStringLiteral("en")).isEmpty());
			TEST_ASSERT(part->symbols.count(QStringLiteral("IEC")) == 1);
		}
		const Definition* terminal = library.definition(stableId("terminal"));
		TEST_ASSERT(terminal && isStripTerminal(library, *terminal));
		TEST_ASSERT(terminal && localized(terminal->categoryName, QStringLiteral("de")) == QString::fromUtf8("Klemmen und Steckdosen"));
		const Definition* socket = library.definition(stableId("socket"));
		TEST_ASSERT(socket && !isStripTerminal(library, *socket));

		const Project empty;
		const std::vector<Project> libraries{ library };
		for (const char* family : { "ps_no", "ps_nc" })
		{
			const Definition* part = library.definition(stableId(family));
			const std::vector<ContactVariant> variants = part ? contactVariants(empty, libraries, *part) : std::vector<ContactVariant>();
			TEST_COMPARE(variants.size(), std::size_t(4));
		}
	}

	// edit.setParameter sets the colour (lower case) in one undo step; undo returns to the default (no value); a value
	// that is no colour is refused with edit.badColour.
	TEST_FUNCTION(lampColour)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NewPartsTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, oneLamp(loadOrEmpty(kLibraryPath)), dir, QStringLiteral("lamp.csim")));
		TEST_COMPARE(colourOf(session), QString());
		const CommandResult set = session.run(QStringLiteral("edit.setParameter"), { { "instance", "H1" }, { "key", "colour" }, { "value", "#E03131" } });
		TEST_ASSERT_M(set.ok, firstCode(set).toStdString());
		TEST_COMPARE(colourOf(session), QString("#e03131"));
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "H1" }, { "key", "colour" }, { "value", "#2f9e44" } }).ok);
		TEST_COMPARE(colourOf(session), QString("#2f9e44"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(colourOf(session), QString("#e03131"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(colourOf(session), QString());

		for (const QVariant& bad : { QVariant("red"), QVariant("#12345"), QVariant("#12345g"), QVariant(5) })
		{
			const CommandResult refused = session.run(QStringLiteral("edit.setParameter"), { { "instance", "H1" }, { "key", "colour" }, { "value", bad } });
			TEST_COMPARE(firstCode(refused), QString("edit.badColour"));
		}
		TEST_COMPARE(colourOf(session), QString());

		// The lamp still lights in its colour.
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "H1" }, { "key", "colour" }, { "value", "#1c7ed6" } }).ok);
		TEST_ASSERT(start(session));
		TEST_ASSERT(DocSliceTestHelpers::flag(session, "H1.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// A project saved before T-163: the lamp at revision 1 without a colour. It loads and saves byte-identical; the
	// library offers revision 2; after the update the lamp has the colour parameter and the instance still no value.
	TEST_FUNCTION(oldLampFile)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NewPartsTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		Project old = oneLamp(library);
		old.id = QUuid::createUuid();	// as a saved file has them, so a save adds nothing but its date
		old.properties.modified = QDateTime(QDate(2026, 1, 1), QTime(0, 0), QTimeZone::UTC);
		Definition* lamp = old.definition(stableId("lamp"));
		TEST_ASSERT(lamp != nullptr);
		if (!lamp)
			return;
		lamp->revision = 1;
		lamp->changeNotes.clear();
		lamp->origin = DefinitionOrigin{ library.id, library.properties.title, 1, {} };
		lamp->parameters.erase(std::remove_if(lamp->parameters.begin(), lamp->parameters.end(), [](const ParameterDecl& p) { return p.key == QStringLiteral("colour"); }),
							   lamp->parameters.end());
		for (SymbolShape& shape : lamp->symbols[QStringLiteral("IEC")].shapes)
			if (shape.type == SymbolShape::Type::Circle)
			{
				shape.fill = QStringLiteral("fill");
				shape.rules.resize(1);
				shape.rules.front().states.front().value = QStringLiteral("lamp");
				shape.rules.front().states.front().transition.reset();
			}
		const QByteArray bytes = writeProject(old);
		TEST_ASSERT(!bytes.contains("\"format\": \"colour\""));
		TEST_ASSERT(!bytes.contains("tintLit"));

		Project loaded;
		Diagnostic error;
		TEST_ASSERT(readProject(bytes, loaded, error));
		TEST_ASSERT(writeProject(loaded) == bytes);

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, loaded, dir, QStringLiteral("old.csim")));
		// Saved by the app, the file is the same but for the modified date every save stamps.
		const auto withoutDate = [](const QByteArray& file) {
			QList<QByteArray> lines = file.split('\n');
			lines.removeIf([](const QByteArray& line) { return line.contains("\"modified\""); });
			return lines.join('\n');
		};
		TEST_ASSERT(session.run(QStringLiteral("file.save")).ok);
		QFile saved(dir.filePath(QStringLiteral("old.csim")));
		TEST_ASSERT(saved.open(QIODevice::ReadOnly));
		TEST_ASSERT(withoutDate(saved.readAll()) == withoutDate(bytes));
		saved.close();

		bool offered = false;
		for (const QVariant& entry : session.run(QStringLiteral("query.outdatedDefinitions")).data.toList())
			offered = offered || (entry.toMap().value(QStringLiteral("offered")).toInt() == 2 && entry.toMap().value(QStringLiteral("revision")).toInt() == 1);
		TEST_ASSERT(offered);
		TEST_ASSERT(session.run(QStringLiteral("library.update")).ok);
		const Definition* updated = session.context().project.definition(stableId("lamp"));
		TEST_ASSERT(updated && updated->parameter(QStringLiteral("colour")) != nullptr);
		TEST_COMPARE(colourOf(session), QString());
	}

	// The horn sounds (signal on) at its rated voltage.
	TEST_FUNCTION(hornSounds)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NewPartsTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		const Project circuit = buildCircuit(loadOrEmpty(kLibraryPath), { { "supply", 2, 10, "G1" }, { "pb_no", 8, 4, "S1" }, { "horn", 8, 10, "P1" } },
											 { { 2, 8, 2, 2 }, { 2, 2, 8, 2 }, { 8, 6, 8, 8 }, { 2, 12, 8, 12 } });
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, circuit, dir, QStringLiteral("horn.csim")));
		TEST_ASSERT(start(session));
		TEST_ASSERT(!DocSliceTestHelpers::flag(session, "P1.on"));
		TEST_ASSERT(hold(session, "S1.switchManual", true));
		TEST_ASSERT(DocSliceTestHelpers::flag(session, "P1.on"));
		TEST_ASSERT(hold(session, "S1.switchManual", false));
		TEST_ASSERT(!DocSliceTestHelpers::flag(session, "P1.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Position switches are momentary: NO closes while actuated, NC opens; the 2-contact variant switches both poles
	// (1-2, 3-4: operated by hand only, numbered in order, T-216); an aux contact linked to the position switch follows it.
	TEST_FUNCTION(positionSwitches)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NewPartsTestHelpers;
		using DocSliceTestHelpers::flag;
		using PushbuttonContactsTestHelpers::terminalsOf;

		const Project library = loadOrEmpty(kLibraryPath);
		{
			QTemporaryDir dir;
			ProjectSession session;
			const Project circuit = buildCircuit(library, { { "supply", 2, 10, "G1" }, { "ps_no", 8, 4, "B1" }, { "lamp", 8, 10, "H1" } },
												 { { 2, 8, 2, 2 }, { 2, 2, 8, 2 }, { 8, 6, 8, 8 }, { 2, 12, 8, 12 } });
			TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, circuit, dir, QStringLiteral("no.csim")));
			TEST_COMPARE(terminalsOf(session, "B1"), (QStringList{ "1", "2" }));
			TEST_ASSERT(start(session));
			TEST_ASSERT(!flag(session, "H1.on"));
			TEST_ASSERT(hold(session, "B1.switchManual", true));
			TEST_ASSERT(flag(session, "B1.closed") && flag(session, "H1.on"));
			TEST_ASSERT(hold(session, "B1.switchManual", false));
			TEST_ASSERT(!flag(session, "H1.on"));
			TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		}
		{
			QTemporaryDir dir;
			ProjectSession session;
			const Project circuit = buildCircuit(library, { { "supply", 2, 10, "G1" }, { "ps_nc", 8, 4, "B1" }, { "lamp", 8, 10, "H1" } },
												 { { 2, 8, 2, 2 }, { 2, 2, 8, 2 }, { 8, 6, 8, 8 }, { 2, 12, 8, 12 } });
			TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, circuit, dir, QStringLiteral("nc.csim")));
			TEST_COMPARE(terminalsOf(session, "B1"), (QStringList{ "1", "2" }));
			TEST_ASSERT(start(session));
			TEST_ASSERT(flag(session, "H1.on"));
			TEST_ASSERT(hold(session, "B1.switchManual", true));
			TEST_ASSERT(!flag(session, "H1.on"));
			TEST_ASSERT(hold(session, "B1.switchManual", false));
			TEST_ASSERT(flag(session, "H1.on"));
			TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		}
		{
			// Two contacts via edit.setContacts; an aux NO at (20, 4) linked to B1 feeds H3.
			const Project circuit = buildCircuit(library,
				{ { "supply", 2, 10, "G1" }, { "ps_no", 8, 4, "B1" }, { "lamp", 8, 10, "H1" }, { "lamp", 10, 10, "H2" }, { "no", 20, 4, "" }, { "lamp", 20, 10, "H3" } },
				{ { 2, 8, 2, 2 }, { 2, 2, 20, 2 }, { 8, 6, 8, 8 }, { 10, 6, 10, 8 }, { 20, 6, 20, 8 }, { 2, 12, 20, 12 } });
			QTemporaryDir dir;
			ProjectSession session;
			TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, circuit, dir, QStringLiteral("two.csim")));
			const CommandResult set = session.run(QStringLiteral("edit.setContacts"), { { "instance", "B1" }, { "contacts", 2 } });
			TEST_ASSERT_M(set.ok, firstCode(set).toStdString());
			const Definition* part = PushbuttonContactsTestHelpers::partOf(session, "B1");
			TEST_ASSERT(part && part->id() == stableId("ps_no_2"));
			TEST_COMPARE(terminalsOf(session, "B1"), (QStringList{ "1", "2", "3", "4" }));
			const Id aux = PushbuttonContactsTestHelpers::instanceAt(session, { 20, 4 });
			TEST_ASSERT(session.run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(aux) }, { "device", "B1" } }).ok);
			TEST_ASSERT(start(session));
			TEST_ASSERT(!flag(session, "H1.on") && !flag(session, "H2.on") && !flag(session, "H3.on"));
			TEST_ASSERT(hold(session, "B1.switchManual", true));
			TEST_ASSERT(flag(session, "H1.on") && flag(session, "H2.on") && flag(session, "H3.on"));
			TEST_ASSERT(hold(session, "B1.switchManual", false));
			TEST_ASSERT(!flag(session, "H1.on") && !flag(session, "H2.on") && !flag(session, "H3.on"));
			TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		}
	}

	// The selector S1 (1-2 to H1, 3-4 to H2; revision 3, T-216) starts in 0; each click steps 0 -> I -> II -> 0 and latches;
	// select2 / select0 choose a position directly.
	TEST_FUNCTION(selectorPositions)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NewPartsTestHelpers;
		using DocSliceTestHelpers::flag;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, PushbuttonContactsTestHelpers::twoLamps(loadOrEmpty(kLibraryPath), "selector"), dir,
															   QStringLiteral("selector.csim")));
		TEST_COMPARE(PushbuttonContactsTestHelpers::terminalsOf(session, "S1"), (QStringList{ "1", "2", "3", "4" }));
		TEST_ASSERT(start(session));
		TEST_COMPARE(number(session, "S1.position"), 0.0);
		TEST_ASSERT(!flag(session, "H1.on") && !flag(session, "H2.on"));
		TEST_ASSERT(click(session, "S1.switchManual"));
		TEST_COMPARE(number(session, "S1.position"), 1.0);
		TEST_ASSERT(flag(session, "H1.on") && !flag(session, "H2.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.5 } }).ok);
		TEST_ASSERT(flag(session, "H1.on"));	// latched
		TEST_ASSERT(click(session, "S1.switchManual"));
		TEST_COMPARE(number(session, "S1.position"), 2.0);
		TEST_ASSERT(!flag(session, "H1.on") && flag(session, "H2.on"));
		TEST_ASSERT(click(session, "S1.switchManual"));
		TEST_COMPARE(number(session, "S1.position"), 0.0);
		TEST_ASSERT(!flag(session, "H1.on") && !flag(session, "H2.on"));
		TEST_ASSERT(click(session, "S1.select2"));
		TEST_ASSERT(!flag(session, "H1.on") && flag(session, "H2.on"));
		TEST_ASSERT(click(session, "S1.select1"));
		TEST_ASSERT(flag(session, "H1.on") && !flag(session, "H2.on"));
		TEST_ASSERT(click(session, "S1.select0"));
		TEST_ASSERT(!flag(session, "H1.on") && !flag(session, "H2.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// Three terminals placed one after another are X1:1, X1:2, X1:3; edit.setStrip moves the third to X2 (X2:1, one
	// undo step); the next placed terminal joins X2; a socket outlet gets a device of its own. Refusals: a lamp, an
	// empty tag, the tag of the lamp's device. The BOM lists one item per terminal.
	TEST_FUNCTION(terminalNumbering)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NewPartsTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, oneLamp(loadOrEmpty(kLibraryPath)), dir, QStringLiteral("strip.csim")));
		const QString terminal = stableId("terminal").toString(QUuid::WithoutBraces);
		std::vector<qulonglong> ids;
		for (int k = 0; k < 3; ++k)
		{
			const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", terminal }, { "x", 20 + 2 * k }, { "y", 20 } });
			TEST_ASSERT_M(placed.ok, firstCode(placed).toStdString());
			ids.push_back(placed.data.toULongLong());
		}
		TEST_COMPARE(stripTerminals(session), (QStringList{ "X1:1", "X1:2", "X1:3" }));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(stripTerminals(session), (QStringList{ "X1:1", "X1:2" }));
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(stripTerminals(session), (QStringList{ "X1:1", "X1:2", "X1:3" }));

		const CommandResult moved = session.run(QStringLiteral("edit.setStrip"), { { "instance", QVariantList{ ids[2] } }, { "strip", " X2 " } });
		TEST_ASSERT_M(moved.ok, firstCode(moved).toStdString());
		TEST_COMPARE(stripTerminals(session), (QStringList{ "X1:1", "X1:2", "X2:1" }));
		TEST_ASSERT(session.run(QStringLiteral("edit.place"), { { "definition", terminal }, { "x", 30 }, { "y", 20 } }).ok);
		TEST_COMPARE(stripTerminals(session), (QStringList{ "X1:1", "X1:2", "X2:1", "X2:2" }));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(stripTerminals(session), (QStringList{ "X1:1", "X1:2", "X1:3" }));
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);

		// Moving X2:1 back to X1 removes the empty strip X2.
		TEST_ASSERT(session.run(QStringLiteral("edit.setStrip"), { { "instance", QVariantList{ ids[2] } }, { "strip", "x1" } }).ok);
		TEST_COMPARE(stripTerminals(session), (QStringList{ "X1:1", "X1:2", "X1:3" }));
		TEST_COMPARE(DocSliceTestHelpers::deviceTagged(SheetContentTestHelpers::currentBlock(session), "X2"), Id(0));

		const Instance* lamp = PushbuttonContactsTestHelpers::tagged(session, "H1");
		TEST_ASSERT(lamp != nullptr);
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setStrip"), { { "instance", QVariantList{ qulonglong(lamp ? lamp->id() : 0) } }, { "strip", "X3" } })),
					 QString("edit.notTerminal"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setStrip"), { { "instance", QVariantList{ ids[0] } }, { "strip", "  " } })), QString("edit.badStrip"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setStrip"), { { "instance", QVariantList{ ids[0] } }, { "strip", "H1" } })), QString("edit.stripTaken"));
		TEST_COMPARE(stripTerminals(session), (QStringList{ "X1:1", "X1:2", "X1:3" }));

		// A socket outlet is no strip terminal: it gets a device of its own.
		const CommandResult socket = session.run(QStringLiteral("edit.place"), { { "definition", stableId("socket").toString(QUuid::WithoutBraces) }, { "x", 40 }, { "y", 20 } });
		TEST_ASSERT(socket.ok);
		const Definition& block = SheetContentTestHelpers::currentBlock(session);
		const Instance* outlet = block.instance(socket.data.toULongLong());
		const Device* outletDevice = outlet ? block.device(outlet->device()) : nullptr;
		TEST_ASSERT(outletDevice && outletDevice->tag == QStringLiteral("X2"));

		bool listed = false;
		for (const BomEntry& entry : billOfMaterials(session.context().project, BomGrouping::Part))
			if (entry.part == QStringLiteral("Terminal"))
			{
				listed = true;
				TEST_COMPARE(entry.quantity, 3);
				TEST_COMPARE(entry.tags, (QStringList{ "-X1:1", "-X1:2", "-X1:3" }));
			}
		TEST_ASSERT(listed);
	}

	// A terminal X1 in the supply line passes the net through: the lamp behind it lights; a socket outlet between
	// supply and lamp too (L and N).
	TEST_FUNCTION(terminalPassesThrough)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace NewPartsTestHelpers;

		// Terminal at (5, 8) between G1+ (2, 8) and H1 (8, 8). Socket at (16, 4): L (14, 2), N (16, 2), PE (18, 2).
		// G1+ -> L via (2, 0) (14, 0); L -> H2 top (22, 8) via (14, 6) (22, 6); G1- -> N via (8, 14) (28, 14) (28, -2)
		// (16, -2); N's net -> H2 bottom (22, 12) via (26, 12) on the (26, ...) rail.
		const Project circuit = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "supply", 2, 10, "G1" }, { "terminal", 5, 8, "X1" }, { "lamp", 8, 10, "H1" }, { "socket", 16, 4, "X2" }, { "lamp", 22, 10, "H2" } },
			{ { 2, 8, 5, 8 }, { 5, 8, 8, 8 }, { 2, 12, 8, 12 },
			  { 2, 8, 2, 0 }, { 2, 0, 14, 0 }, { 14, 0, 14, 2 }, { 14, 2, 14, 6 }, { 14, 6, 22, 6 }, { 22, 6, 22, 8 },
			  { 8, 12, 8, 14 }, { 8, 14, 28, 14 }, { 28, 14, 28, -2 }, { 28, -2, 16, -2 }, { 16, -2, 16, 2 }, { 22, 12, 28, 12 } });
		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, circuit, dir, QStringLiteral("through.csim")));
		const CommandResult started = session.run(QStringLiteral("sim.start"));
		TEST_ASSERT_M(started.ok, started.diagnostics.empty() ? std::string() : diagnosticLine(started.diagnostics.front()).toStdString());
		TEST_ASSERT(session.run(QStringLiteral("sim.advance"), { { "seconds", 0.1 } }).ok);
		TEST_ASSERT(DocSliceTestHelpers::flag(session, "H1.on"));
		TEST_ASSERT(DocSliceTestHelpers::flag(session, "H2.on"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// A project with every new part, a coloured lamp, a terminal number and a selector binding saves, loads and saves
	// byte-identical.
	TEST_FUNCTION(roundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		Project project = buildCircuit(loadOrEmpty(kLibraryPath),
			{ { "supply", 2, 10, "G1" }, { "lamp", 8, 10, "H1", { { QStringLiteral("colour"), QStringLiteral("#e03131") } } }, { "horn", 12, 10, "P1" },
			  { "ps_no_3", 16, 4, "B1" }, { "ps_nc", 26, 4, "B2" }, { "selector", 32, 4, "S1" }, { "terminal", 40, 4, "X1" }, { "terminal", 42, 4, "X1" },
			  { "socket", 50, 4, "X2" } },
			{ { 2, 8, 8, 8 }, { 2, 12, 8, 12 } });
		Definition& root = FullErcTestHelpers::rootOf(project);
		for (const Sheet& sheet : root.sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.position == QPoint(42, 4))
					TEST_ASSERT(root.setTerminalOverride(project, { instance.id(), 1 }, QStringLiteral("2")));
		const QByteArray written = writeProject(project);
		TEST_ASSERT(written.contains("\"colour\": \"#e03131\""));
		TEST_ASSERT(written.contains("\"format\": \"colour\""));
		TEST_ASSERT(written.contains("\"target\": \"glow\""));
		Project again;
		Diagnostic error;
		TEST_ASSERT(readProject(written, again, error));
		TEST_ASSERT(writeProject(again) == written);
		const Definition* lamp = again.definition(stableId("lamp"));
		const ParameterDecl* colour = lamp ? lamp->parameter(QStringLiteral("colour")) : nullptr;
		TEST_ASSERT(colour && colour->format == kColourFormat);
	}
};

TEST_INSTANTIATE(TST_newParts);
