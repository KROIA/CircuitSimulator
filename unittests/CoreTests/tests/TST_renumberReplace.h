// @file TST_renumberReplace.h
// @brief BMK tools (T-102; C6, B9, D-045 Q1): the IEC 81346-2 tag scheme, device.renumber in reading order (sheet,
// column, row, x) on a two-sheet project, per letter code, by sheet and with a start number, one undo step each;
// edit.replace in labels, texts and tags with case and whole-word options, one undo step; query.find finds labels and
// text graphics; edit.unusualTag on tags off the scheme. A new library coil gets Q (TST_library::tagLetters).
// edit.replace on one element (T-117, the find bar's Replace).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"

namespace RenumberReplaceTestHelpers
{
	using namespace CircuitSimulator;

	inline const Definition& currentBlock(const ProjectSession& session)
	{
		return *session.context().project.definition(session.context().block);
	}

	inline QByteArray bytesOf(const ProjectSession& session)
	{
		return writeProject(session.context().project);
	}

	inline Id runForId(ProjectSession& session, const QString& command, const QVariantMap& args)
	{
		const CommandResult result = session.run(command, args);
		return result.ok ? Id(result.data.toULongLong()) : 0;
	}

	inline Id place(ProjectSession& session, const QString& part, int x, int y, Id sheet)
	{
		return runForId(session, QStringLiteral("edit.place"), { { "definition", part }, { "x", x }, { "y", y }, { "sheet", qulonglong(sheet) } });
	}

	// The tag of the device instance `instance` is bound to; empty when none.
	inline QString tagOf(const ProjectSession& session, Id instance)
	{
		const Definition& block = currentBlock(session);
		const Instance* found = block.instance(instance);
		const Device* device = found ? block.device(found->device()) : nullptr;
		return device ? device->tag : QString();
	}

	inline QString firstCode(const CommandResult& result)
	{
		return result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
	}

	// A new project (with the library) whose root has two sheets of format `none` (zones of kNoneZoneSize = 16 grid units).
	inline bool twoSheets(ProjectSession& session, Id& first, Id& second)
	{
		session.addLibrary(LibraryTestHelpers::loadOrEmpty(LibraryTestHelpers::kLibraryPath));
		if (!session.run(QStringLiteral("file.new")).ok)
			return false;
		first = session.context().sheet;
		second = runForId(session, QStringLiteral("sheet.add"), {});
		return first != 0 && second != 0
			&& session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(first) }, { "format", "none" } }).ok
			&& session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(second) }, { "format", "none" } }).ok;
	}
}

class TST_renumberReplace : public UnitTest::Test
{
	TEST_CLASS(TST_renumberReplace)
public:
	TST_renumberReplace()
		: Test("TST_renumberReplace")
	{
		ADD_TEST(TST_renumberReplace::tagScheme);
		ADD_TEST(TST_renumberReplace::renumberTwoSheets);
		ADD_TEST(TST_renumberReplace::renumberRefusals);
		ADD_TEST(TST_renumberReplace::replaceInLabels);
		ADD_TEST(TST_renumberReplace::replaceTextsAndTags);
		ADD_TEST(TST_renumberReplace::unusualTagNote);
		ADD_TEST(TST_renumberReplace::replaceOneElement);
	}

private:
	TEST_FUNCTION(tagScheme)
	{
		TEST_START;
		using namespace CircuitSimulator;

		for (const char* tag : { "Q1", "KF12", "S0", "XD100", "M3" })
			TEST_ASSERT_M(isSchemeTag(QString::fromLatin1(tag)), std::string("scheme tag ") + tag);
		for (const char* tag : { "", "q1", "Q", "I1", "O2", "ABCD1", "Q1a", "-Q1", "Q 1", "1Q" })
			TEST_ASSERT_M(!isSchemeTag(QString::fromLatin1(tag)), std::string("unusual tag ") + tag);
		TEST_COMPARE(tagLetters(QStringLiteral("KF12")), QString("KF"));
		TEST_COMPARE(tagLetters(QStringLiteral("q1")), QString("q"));
		TEST_COMPARE(tagLetters(QStringLiteral("12")), QString());
	}

	// Sheet 1: pushbuttons A (20, 40: column 2, row C), B (4, 70: column 1, row E), C (4, 10: column 1, row A), a coil
	// at (60, 10) and an aux contact at (40, 10) bound to the coil of sheet 2; sheet 2: pushbutton D and that coil.
	// Reading order is sheet, column, row, x: C, B, A, D (rows first would give C, A, B). A device counts at its first
	// part, so the sheet-2 coil (its contact in column 3 of sheet 1) comes before the sheet-1 coil (column 4).
	TEST_FUNCTION(renumberTwoSheets)
	{
		TEST_START;
		using namespace RenumberReplaceTestHelpers;

		ProjectSession session;
		Id first = 0;
		Id second = 0;
		TEST_ASSERT(twoSheets(session, first, second));
		const Id a = place(session, QStringLiteral("Pushbutton NO"), 20, 40, first);
		const Id b = place(session, QStringLiteral("Pushbutton NO"), 4, 70, first);
		const Id c = place(session, QStringLiteral("Pushbutton NO"), 4, 10, first);
		const Id d = place(session, QStringLiteral("Pushbutton NO"), 0, 0, second);
		const Id coil1 = place(session, QStringLiteral("Contactor / relay coil"), 60, 10, first);
		const Id coil2 = place(session, QStringLiteral("Contactor / relay coil"), 30, 30, second);
		const Id contact = place(session, QStringLiteral("Aux contact NO"), 40, 10, first);
		TEST_ASSERT(a && b && c && d && coil1 && coil2 && contact);
		TEST_ASSERT(session.run(QStringLiteral("edit.bindDevice"), { { "instance", qulonglong(contact) }, { "device", qulonglong(currentBlock(session).instance(coil2)->device()) } }).ok);
		TEST_COMPARE(tagOf(session, a), QString("S1"));
		TEST_COMPARE(tagOf(session, d), QString("S4"));
		TEST_COMPARE(tagOf(session, coil1), QString("Q1"));	// a new coil gets Q (IEC 81346-2), T-102
		TEST_COMPARE(tagOf(session, coil2), QString("Q2"));

		// Letters S only, the whole block: one undo step.
		const QByteArray before = bytesOf(session);
		const int steps = session.undoStack().count();
		const CommandResult pushbuttons = session.run(QStringLiteral("device.renumber"), { { "scope", "block" }, { "letters", "s" } });
		TEST_ASSERT(pushbuttons.ok);
		TEST_COMPARE(tagOf(session, c), QString("S1"));
		TEST_COMPARE(tagOf(session, b), QString("S2"));
		TEST_COMPARE(tagOf(session, a), QString("S3"));
		TEST_COMPARE(tagOf(session, d), QString("S4"));
		TEST_COMPARE(tagOf(session, coil1), QString("Q1"));
		TEST_COMPARE(tagOf(session, coil2), QString("Q2"));
		TEST_COMPARE(pushbuttons.data.toList().size(), qsizetype(2));	// B kept S2, D kept S4
		const QVariantMap renamed = pushbuttons.data.toList().front().toMap();
		TEST_COMPARE(renamed.value("from").toString() + QLatin1Char('>') + renamed.value("to").toString(), QString("S3>S1"));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("device.renumber"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(tagOf(session, c), QString("S1"));

		// All letters: the coils swap; the contact follows its coil (one device).
		TEST_ASSERT(session.run(QStringLiteral("device.renumber"), { { "scope", "block" } }).ok);
		TEST_COMPARE(tagOf(session, coil2), QString("Q1"));
		TEST_COMPARE(tagOf(session, contact), QString("Q1"));
		TEST_COMPARE(tagOf(session, coil1), QString("Q2"));
		TEST_COMPARE(tagOf(session, c), QString("S1"));

		// Scope sheet: only the devices with a part on sheet 2; the numbers of the others stay taken. D (S4) from 2
		// skips S2 and S3 and keeps S4: nothing changes, no undo step; from 10 it gets S10. The sheet-2 coil (Q1) from
		// 2 skips Q2 of the sheet-1 coil and gets Q3.
		const int unchanged = session.undoStack().count();
		const CommandResult same = session.run(QStringLiteral("device.renumber"), { { "scope", "sheet" }, { "sheet", qulonglong(second) }, { "letters", "S" }, { "start", 2 } });
		TEST_ASSERT(same.ok);
		TEST_COMPARE(same.data.toList().size(), qsizetype(0));
		TEST_COMPARE(session.undoStack().count(), unchanged);
		TEST_ASSERT(session.run(QStringLiteral("device.renumber"), { { "scope", "sheet" }, { "sheet", qulonglong(second) }, { "letters", "S" }, { "start", 10 } }).ok);
		TEST_COMPARE(tagOf(session, d), QString("S10"));
		TEST_COMPARE(tagOf(session, c), QString("S1"));
		TEST_ASSERT(session.run(QStringLiteral("device.renumber"), { { "scope", "sheet" }, { "sheet", qulonglong(second) }, { "letters", "Q" }, { "start", 2 } }).ok);
		TEST_COMPARE(tagOf(session, coil2), QString("Q3"));
		TEST_COMPARE(tagOf(session, coil1), QString("Q2"));

		// Scope sheet defaults to the current sheet: C, B, A from 5, D keeps S10.
		session.setLocation(session.context().block, first);
		TEST_ASSERT(session.run(QStringLiteral("device.renumber"), { { "scope", "sheet" }, { "letters", "S" }, { "start", 5 } }).ok);
		TEST_COMPARE(tagOf(session, c), QString("S5"));
		TEST_COMPARE(tagOf(session, b), QString("S6"));
		TEST_COMPARE(tagOf(session, a), QString("S7"));
		TEST_COMPARE(tagOf(session, d), QString("S10"));
	}

	TEST_FUNCTION(renumberRefusals)
	{
		TEST_START;
		using namespace RenumberReplaceTestHelpers;

		ProjectSession session;
		Id first = 0;
		Id second = 0;
		TEST_ASSERT(twoSheets(session, first, second));
		TEST_ASSERT(place(session, QStringLiteral("Pushbutton NO"), 0, 0, first) != 0);
		const QByteArray before = bytesOf(session);
		const std::vector<std::pair<QVariantMap, QString>> bad = {
			{ { { "scope", "page" } }, QStringLiteral("scope") },
			{ { { "scope", "block" }, { "letters", "Q1" } }, QStringLiteral("letters") },
			{ { { "scope", "block" }, { "letters", "ABCD" } }, QStringLiteral("letters") },
			{ { { "scope", "block" }, { "start", -1 } }, QStringLiteral("start") },
			{ { { "scope", "block" }, { "start", 1.5 } }, QStringLiteral("start") },
			{ { { "scope", "sheet" }, { "sheet", 999 } }, QStringLiteral("sheet") },
		};
		for (const auto& [args, argument] : bad)
		{
			const CommandResult result = session.run(QStringLiteral("device.renumber"), args);
			TEST_ASSERT(!result.ok);
			TEST_COMPARE(firstCode(result), QString("command.badArgument"));
			TEST_COMPARE(result.diagnostics.front().arguments.value(1), argument);
		}
		TEST_ASSERT(bytesOf(session) == before);
	}

	// Labels "L+" on both sheets and "PE", "PEN": replacing in labels renames both L+ (they still join), in one undo
	// step, and leaves the text graphic; whole word and case-sensitive narrow the matches; query.find finds labels.
	TEST_FUNCTION(replaceInLabels)
	{
		TEST_START;
		using namespace RenumberReplaceTestHelpers;

		ProjectSession session;
		Id first = 0;
		Id second = 0;
		TEST_ASSERT(twoSheets(session, first, second));
		const Id l1 = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "L+" }, { "x", 10 }, { "y", 0 }, { "sheet", qulonglong(first) } });
		const Id l2 = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "L+" }, { "kind", "pageReference" }, { "x", 0 }, { "y", 0 }, { "sheet", qulonglong(second) } });
		const Id pe = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "PE" }, { "kind", "potential" }, { "x", 20 }, { "y", 0 }, { "sheet", qulonglong(first) } });
		const Id pen = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "PEN" }, { "x", 30 }, { "y", 0 }, { "sheet", qulonglong(first) } });
		const Id text = runForId(session, QStringLiteral("edit.addGraphic"),
								 { { "shape", QVariantMap{ { "type", "text" }, { "at", "40,4" }, { "text", "Supply L+" } } }, { "sheet", qulonglong(first) } });
		TEST_ASSERT(l1 && l2 && pe && pen && text);

		// query.find lists labels and text graphics after the instances of their sheet.
		const CommandResult found = session.run(QStringLiteral("query.find"), { { "text", "l+" } });
		TEST_ASSERT(found.ok);
		const QVariantList hits = found.data.toList();
		TEST_COMPARE(hits.size(), qsizetype(3));
		if (hits.size() == 3)
		{
			TEST_COMPARE(hits[0].toMap().value("kind").toString(), QString("label"));
			TEST_COMPARE(Id(hits[0].toMap().value("element").toULongLong()), l1);
			TEST_COMPARE(hits[1].toMap().value("kind").toString(), QString("text"));
			TEST_COMPARE(hits[1].toMap().value("text").toString(), QString("Supply L+"));
			TEST_COMPARE(Id(hits[1].toMap().value("element").toULongLong()), text);
			TEST_COMPARE(Id(hits[2].toMap().value("element").toULongLong()), l2);
			TEST_COMPARE(Id(hits[2].toMap().value("sheet").toULongLong()), second);
		}

		const QByteArray before = bytesOf(session);
		const int steps = session.undoStack().count();
		const CommandResult replaced = session.run(QStringLiteral("edit.replace"), { { "find", "l+" }, { "replace", "24V" }, { "scopes", "labels" } });
		TEST_ASSERT(replaced.ok);
		TEST_COMPARE(replaced.data.toList().size(), qsizetype(2));
		TEST_COMPARE(currentBlock(session).label(l1)->name, QString("24V"));
		TEST_COMPARE(currentBlock(session).label(l2)->name, QString("24V"));
		TEST_COMPARE(currentBlock(session).graphic(text)->shape.text, QString("Supply L+"));	// not in scope
		const std::vector<Net> nets = currentBlock(session).nets(session.context().project);
		TEST_ASSERT(std::any_of(nets.begin(), nets.end(), [l1, l2](const Net& net) {
			return std::count(net.labels.begin(), net.labels.end(), l1) && std::count(net.labels.begin(), net.labels.end(), l2);
		}));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_COMPARE(session.undoStack().text(steps), QString("edit.replace"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(bytesOf(session) == before);

		// Whole word: PE but not PEN. Case-sensitive "pe" finds nothing: no change, no undo step.
		TEST_ASSERT(session.run(QStringLiteral("edit.replace"), { { "find", "PE" }, { "replace", "PE1" }, { "scopes", "labels" }, { "wholeWord", true } }).ok);
		TEST_COMPARE(currentBlock(session).label(pe)->name, QString("PE1"));
		TEST_COMPARE(currentBlock(session).label(pen)->name, QString("PEN"));
		const int afterWhole = session.undoStack().count();
		const CommandResult none = session.run(QStringLiteral("edit.replace"), { { "find", "pe" }, { "replace", "X" }, { "caseSensitive", true } });
		TEST_ASSERT(none.ok);
		TEST_COMPARE(none.data.toList().size(), qsizetype(0));
		TEST_COMPARE(session.undoStack().count(), afterWhole);

		// A name that would become empty is refused; nothing changes.
		const QByteArray kept = bytesOf(session);
		const CommandResult empty = session.run(QStringLiteral("edit.replace"), { { "find", "PEN" }, { "replace", " " }, { "scopes", "labels" } });
		TEST_ASSERT(!empty.ok);
		TEST_COMPARE(firstCode(empty), QString("edit.badLabelName"));
		TEST_ASSERT(bytesOf(session) == kept);
	}

	TEST_FUNCTION(replaceTextsAndTags)
	{
		TEST_START;
		using namespace RenumberReplaceTestHelpers;

		ProjectSession session;
		Id first = 0;
		Id second = 0;
		TEST_ASSERT(twoSheets(session, first, second));
		const Id s1 = place(session, QStringLiteral("Pushbutton NO"), 0, 0, first);
		const Id s2 = place(session, QStringLiteral("Pushbutton NO"), 10, 0, second);
		QVariantMap group{ { "type", "group" }, { "pivot", "0,0" },
						   { "shapes", QVariantList{ QVariantMap{ { "type", "text" }, { "at", "0,0" }, { "text", "Supply" } },
													 QVariantMap{ { "type", "text" }, { "at", "0,2" }, { "text", "supply S1" } } } } };
		const Id g = runForId(session, QStringLiteral("edit.addGraphic"), { { "shape", group }, { "sheet", qulonglong(second) } });
		const Id l = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "Supply" }, { "x", 30 }, { "y", 0 }, { "sheet", qulonglong(first) } });
		TEST_ASSERT(s1 && s2 && g && l);

		// Texts only, also inside a group; case-insensitive by default.
		const CommandResult texts = session.run(QStringLiteral("edit.replace"), { { "find", "supply" }, { "replace", "Feed" }, { "scopes", "texts" } });
		TEST_ASSERT(texts.ok);
		const SymbolShape& shape = currentBlock(session).graphic(g)->shape;
		TEST_ASSERT(shape.shapes.size() == 2);
		if (shape.shapes.size() == 2)
		{
			TEST_COMPARE(shape.shapes[0].text, QString("Feed"));
			TEST_COMPARE(shape.shapes[1].text, QString("Feed S1"));
		}
		TEST_COMPARE(currentBlock(session).label(l)->name, QString("Supply"));
		TEST_COMPARE(texts.data.toList().size(), qsizetype(1));

		// Tags: a replacement that makes two tags equal is refused; one that leaves the scheme notes edit.unusualTag.
		const QByteArray before = bytesOf(session);
		const CommandResult twice = session.run(QStringLiteral("edit.replace"), { { "find", "S1" }, { "replace", "S2" }, { "scopes", "tags" } });
		TEST_ASSERT(!twice.ok);
		TEST_COMPARE(firstCode(twice), QString("edit.duplicateTag"));
		TEST_ASSERT(bytesOf(session) == before);
		const CommandResult emptied = session.run(QStringLiteral("edit.replace"), { { "find", "S1" }, { "replace", "" }, { "scopes", "tags" } });
		TEST_ASSERT(!emptied.ok);
		TEST_COMPARE(firstCode(emptied), QString("command.badArgument"));
		TEST_ASSERT(!session.run(QStringLiteral("edit.replace"), { { "find", "" }, { "replace", "x" } }).ok);
		TEST_ASSERT(!session.run(QStringLiteral("edit.replace"), { { "find", "S" }, { "replace", "x" }, { "scopes", "pins" } }).ok);

		const CommandResult tags = session.run(QStringLiteral("edit.replace"), { { "find", "S" }, { "replace", "SF" }, { "scopes", "tags" }, { "caseSensitive", true } });
		TEST_ASSERT(tags.ok);
		TEST_COMPARE(tagOf(session, s1), QString("SF1"));
		TEST_COMPARE(tagOf(session, s2), QString("SF2"));
		TEST_ASSERT(tags.diagnostics.empty());	// SF1 follows the scheme
		TEST_COMPARE(currentBlock(session).graphic(g)->shape.shapes[1].text, QString("Feed S1"));	// texts not in scope
		const CommandResult lower = session.run(QStringLiteral("edit.replace"), { { "find", "SF" }, { "replace", "sf" }, { "scopes", "tags" }, { "caseSensitive", true } });
		TEST_ASSERT(lower.ok);
		TEST_COMPARE(lower.diagnostics.size(), std::size_t(2));
		TEST_COMPARE(firstCode(lower), QString("edit.unusualTag"));
		TEST_COMPARE(lower.diagnostics.front().severity, Diagnostic::Severity::Info);
		TEST_COMPARE(lower.diagnostics.front().arguments.value(0), QString("sf1"));
	}

	// edit.setTag notes edit.unusualTag for a tag off the scheme and changes it all the same.
	TEST_FUNCTION(unusualTagNote)
	{
		TEST_START;
		using namespace RenumberReplaceTestHelpers;

		ProjectSession session;
		Id first = 0;
		Id second = 0;
		TEST_ASSERT(twoSheets(session, first, second));
		const Id coil = place(session, QStringLiteral("Contactor / relay coil"), 0, 0, first);
		TEST_ASSERT(coil != 0);
		const Id device = currentBlock(session).instance(coil)->device();
		const CommandResult motor = session.run(QStringLiteral("edit.setTag"), { { "device", qulonglong(device) }, { "tag", "Motor" } });
		TEST_ASSERT(motor.ok);
		TEST_COMPARE(tagOf(session, coil), QString("Motor"));
		TEST_COMPARE(firstCode(motor), QString("edit.unusualTag"));
		TEST_ASSERT(!motor.diagnostics.empty() && motor.diagnostics.front().locations.size() == 1 && motor.diagnostics.front().locations.front().element == device);
		const CommandResult scheme = session.run(QStringLiteral("edit.setTag"), { { "device", qulonglong(device) }, { "tag", "QA5" } });
		TEST_ASSERT(scheme.ok);
		TEST_ASSERT(scheme.diagnostics.empty());
	}

	// edit.replace with `element` (T-117): only that label, graphic or instance's device changes, one undo step; an
	// unknown block or an id the block lacks refuses with command.badArgument.
	TEST_FUNCTION(replaceOneElement)
	{
		TEST_START;
		using namespace RenumberReplaceTestHelpers;

		ProjectSession session;
		Id first = 0;
		Id second = 0;
		TEST_ASSERT(twoSheets(session, first, second));
		const Id l1 = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "L+" }, { "x", 10 }, { "y", 0 }, { "sheet", qulonglong(first) } });
		const Id l2 = runForId(session, QStringLiteral("edit.placeLabel"), { { "name", "L+" }, { "x", 20 }, { "y", 0 }, { "sheet", qulonglong(first) } });
		const Id text = runForId(session, QStringLiteral("edit.addGraphic"),
								 { { "shape", QVariantMap{ { "type", "text" }, { "at", "40,4" }, { "text", "L+ feed" } } }, { "sheet", qulonglong(first) } });
		const Id s1 = place(session, QStringLiteral("Pushbutton NO"), 0, 10, first);
		const Id s2 = place(session, QStringLiteral("Pushbutton NO"), 10, 10, first);
		TEST_ASSERT(l1 && l2 && text && s1 && s2);
		const QString block = session.context().block.toString(QUuid::WithoutBraces);

		const int steps = session.undoStack().count();
		const CommandResult one = session.run(QStringLiteral("edit.replace"),
											  { { "find", "L+" }, { "replace", "24V" }, { "element", qulonglong(l2) }, { "definition", block } });
		TEST_ASSERT(one.ok);
		TEST_COMPARE(one.data.toList().size(), qsizetype(1));
		TEST_COMPARE(currentBlock(session).label(l1)->name, QString("L+"));
		TEST_COMPARE(currentBlock(session).label(l2)->name, QString("24V"));
		TEST_COMPARE(currentBlock(session).graphic(text)->shape.text, QString("L+ feed"));
		TEST_COMPARE(session.undoStack().count(), steps + 1);

		// A graphic; a tag through its instance (default block: the current one); out of scope nothing changes.
		TEST_ASSERT(session.run(QStringLiteral("edit.replace"), { { "find", "L+" }, { "replace", "24V" }, { "element", qulonglong(text) } }).ok);
		TEST_COMPARE(currentBlock(session).graphic(text)->shape.text, QString("24V feed"));
		TEST_COMPARE(currentBlock(session).label(l1)->name, QString("L+"));
		const CommandResult tag = session.run(QStringLiteral("edit.replace"), { { "find", "S" }, { "replace", "SF" }, { "element", qulonglong(s2) } });
		TEST_ASSERT(tag.ok);
		TEST_COMPARE(tagOf(session, s1), QString("S1"));
		TEST_COMPARE(tagOf(session, s2), QString("SF2"));
		const CommandResult outOfScope = session.run(QStringLiteral("edit.replace"),
													 { { "find", "S1" }, { "replace", "SF1" }, { "element", qulonglong(s1) }, { "scopes", "labels" } });
		TEST_ASSERT(outOfScope.ok);
		TEST_COMPARE(outOfScope.data.toList().size(), qsizetype(0));
		TEST_COMPARE(tagOf(session, s1), QString("S1"));

		// Refusals.
		const QByteArray before = bytesOf(session);
		const CommandResult missing = session.run(QStringLiteral("edit.replace"), { { "find", "L+" }, { "replace", "x" }, { "element", qulonglong(99999) } });
		TEST_ASSERT(!missing.ok);
		TEST_COMPARE(firstCode(missing), QString("command.badArgument"));
		const CommandResult badBlock = session.run(QStringLiteral("edit.replace"),
												   { { "find", "L+" }, { "replace", "x" }, { "element", qulonglong(l1) }, { "definition", QUuid::createUuid().toString() } });
		TEST_ASSERT(!badBlock.ok);
		TEST_COMPARE(firstCode(badBlock), QString("command.badArgument"));
		TEST_ASSERT(bytesOf(session) == before);
	}
};

TEST_INSTANTIATE(TST_renumberReplace);
