// @file TST_gateInputs.h
// @brief Gate input counts (T-234, D-073, Review 4 item 11): an AND, OR, NAND or NOR gate takes 2 to 8 inputs in its
// own symbol (Instance::inputs, withInputs()); XOR and NOT do not. The generator lays out IN1..INn 2 grid apart with
// stable pin ids, grows the body and the bounds by 2 per input and keeps the other shapes. + and - (edit.addContact,
// edit.removeContact) and edit.setInputs change the count, each one undo step; a wired input, a count outside 2..8 and
// a part without an input count are refused. The per-instance key `inputs` round-trips and is not written for the
// gate's own count. A project that embeds a former 3-input variant loads, compiles and runs, and takes a count too.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockFromSelection.h"
#include "tests/TST_contactList.h"
#include "tests/TST_logicEngine.h"
#include "tests/TST_logicLibrary.h"
#include "tests/TST_logicVisuals.h"
#include "tests/TST_pushbuttonContacts.h"
#include "tests/TST_simulation.h"
#include <QTemporaryDir>

namespace GateInputsTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	// The input count stored at the instance tagged `tag` (0: the gate's own); -1 when there is none.
	inline int storedInputs(const ProjectSession& session, const QString& tag)
	{
		const Instance* instance = PushbuttonContactsTestHelpers::tagged(session, tag);
		return instance ? instance->inputs : -1;
	}

	// The inputs the instance tagged `tag` shows (its part's IN pins).
	inline int shownInputs(const ProjectSession& session, const QString& tag)
	{
		const Definition* part = ContactListTestHelpers::shownPart(session, tag);
		return part ? int(part->pins().size()) - 1 : -1;
	}

	// The body rectangle of the first symbol of `part`; an empty rect when there is none.
	inline QRectF body(const Definition& part)
	{
		for (const SymbolShape& shape : part.symbols.begin()->second.shapes)
			if (shape.type == SymbolShape::Type::Rect && shape.points.size() == 2)
				return QRectF(shape.points[0], shape.points[1]).normalized();
		return QRectF();
	}

	// The y of every input lead (-3, y)..(-2, y) of the first symbol of `part`, in drawing order.
	inline std::vector<double> leads(const Definition& part)
	{
		std::vector<double> ys;
		for (const SymbolShape& shape : part.symbols.begin()->second.shapes)
			if (shape.type == SymbolShape::Type::Line && shape.points.size() == 2 && shape.points[0].y() == shape.points[1].y()
				&& std::min(shape.points[0].x(), shape.points[1].x()) == -3.0 && std::max(shape.points[0].x(), shape.points[1].x()) == -2.0)
				ys.push_back(shape.points[0].y());
		return ys;
	}

	// The former AND (3 inputs) of the logic library (removed by T-234): its id, name, variantOf the AND and its pins
	// IN1, IN2, OUT, IN3 (pin 4 at (-3, 3)), as an older project embeds it.
	inline Definition formerAnd3(const Definition& and2)
	{
		Definition part = withInputs(and2, 3).withId(stableId("logic_and3"));
		part.name = { { "en", "AND (3 inputs)" }, { "de", QString::fromUtf8("UND (3 Eing\xc3\xa4nge)") } };
		part.variantOf = and2.id();
		part.revision = 1;
		part.changeNotes.clear();
		return part;
	}

	// The logic library with the electrical pushbutton pb_no and the former AND (3 inputs) added.
	inline Project mixedLibrary()
	{
		Project library = LogicLibraryTestHelpers::logicLibrary();
		const Project electrical = loadOrEmpty(kLibraryPath);
		if (const Definition* pushbutton = electrical.definition(stableId("pb_no")))
			library.addDefinition(*pushbutton);
		if (const Definition* and2 = library.definition(stableId("logic_and2")))
			library.addDefinition(formerAnd3(*and2));
		return library;
	}
}

class TST_gateInputs : public UnitTest::Test
{
	TEST_CLASS(TST_gateInputs)
public:
	TST_gateInputs()
		: Test("TST_gateInputs")
	{
		ADD_TEST(TST_gateInputs::whichGates);
		ADD_TEST(TST_gateInputs::generator);
		ADD_TEST(TST_gateInputs::plusMinus);
		ADD_TEST(TST_gateInputs::refusals);
		ADD_TEST(TST_gateInputs::undoSteps);
		ADD_TEST(TST_gateInputs::mixedSelection);
		ADD_TEST(TST_gateInputs::formatRoundTrip);
		ADD_TEST(TST_gateInputs::eightInputsSimulate);
		ADD_TEST(TST_gateInputs::formerVariantStillWorks);
	}

private:
	// AND, OR, NAND and NOR take an input count (2 of their own); XOR, NOT, a constant and a pushbutton do not.
	TEST_FUNCTION(whichGates)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GateInputsTestHelpers;

		const Project library = mixedLibrary();
		for (const char* type : { "logic_and2", "logic_or2", "logic_nand2", "logic_nor2", "logic_and3" })
		{
			const Definition* part = library.definition(stableId(type));
			TEST_ASSERT_M(part && takesInputCount(*part), type);
			TEST_COMPARE(part ? ownInputs(*part) : 0, std::string(type) == "logic_and3" ? 3 : 2);
		}
		for (const char* type : { "logic_xor2", "logic_not", "logic_const_bit", "pb_no" })
		{
			const Definition* part = library.definition(stableId(type));
			TEST_ASSERT_M(part && !takesInputCount(*part) && ownInputs(*part) == 0, type);
		}
		TEST_COMPARE(kMinInputs, 2);
		TEST_COMPARE(kMaxInputs, 8);
	}

	// withInputs(AND, n), n = 2..8: the same id; IN1, IN2 (pins 1, 2), OUT (pin 3, at (3, 0)), INk (k >= 3) pin k + 1 at
	// (-3, 2k - 3), designated INk; the body (-2,-2)..(2, 2n - 2), n leads, the bounds 2 higher per input. 1 and 9 are
	// clamped to 2 and 8. A NAND keeps its negation circle; shrinking a 5-input gate to 3 drops IN4 and IN5.
	TEST_FUNCTION(generator)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GateInputsTestHelpers;

		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const Definition* and2 = library.definition(stableId("logic_and2"));
		const Definition* nand2 = library.definition(stableId("logic_nand2"));
		TEST_ASSERT(and2 && nand2);
		if (!and2 || !nand2)
			return;
		const double height = and2->symbols.begin()->second.bounds.height();
		for (int n = kMinInputs; n <= kMaxInputs; ++n)
		{
			const Definition part = withInputs(*and2, n);
			TEST_ASSERT(part.id() == and2->id());
			TEST_COMPARE(int(part.pins().size()), n + 1);
			TEST_COMPARE(ownInputs(part), n);
			for (int k = 1; k <= n; ++k)
			{
				const PinDecl* pin = part.pin(Id(k <= 2 ? k : k + 1));
				TEST_ASSERT_M(pin && pin->name == QString("IN%1").arg(k) && pin->designation == pin->name && pin->position == QPoint(-3, 2 * k - 3)
								  && pin->domain == Keys::kLogic,
							  std::to_string(n) + " IN" + std::to_string(k));
			}
			const PinDecl* out = part.pin(3);
			TEST_ASSERT(out && out->name == "OUT" && out->position == QPoint(3, 0));
			TEST_ASSERT(body(part) == QRectF(QPointF(-2, -2), QPointF(2, 2 * n - 2)));
			std::vector<double> want;
			for (int k = 1; k <= n; ++k)
				want.push_back(2 * k - 3);
			TEST_ASSERT_M(leads(part) == want, std::to_string(n));
			TEST_ASSERT(std::abs(part.symbols.begin()->second.bounds.height() - (height + 2.0 * (n - 2))) < 1e-9);
		}
		TEST_COMPARE(int(withInputs(*and2, 1).pins().size()), 3);
		TEST_COMPARE(int(withInputs(*and2, 9).pins().size()), 9);
		const Definition nand5 = withInputs(*nand2, 5);
		std::size_t circles = 0;
		for (const SymbolShape& shape : nand5.symbols.begin()->second.shapes)
			circles += shape.type == SymbolShape::Type::Circle ? 1 : 0;
		TEST_COMPARE(circles, std::size_t(1));
		const Definition nand3 = withInputs(nand5, 3);
		TEST_COMPARE(int(nand3.pins().size()), 4);
		TEST_ASSERT(nand3.pin(4) && nand3.pin(4)->name == "IN3" && !nand3.pin(5) && !nand3.pin(6));
		TEST_ASSERT(leads(nand3) == (std::vector<double>{ -1, 1, 3 }));
		TEST_ASSERT(body(nand3) == QRectF(QPointF(-2, -2), QPointF(2, 4)));
	}

	// + six times takes K1 from 2 to 8 inputs (the definition stays the library's AND); a 7th + is edit.inputCount;
	// - six times returns to 2 and stores no count; a 7th - is edit.inputCount.
	TEST_FUNCTION(plusMinus)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GateInputsTestHelpers;
		using ContactListTestHelpers::code;

		QTemporaryDir dir;
		ProjectSession session;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		TEST_ASSERT(LogicVisualsTestHelpers::openWithLogic(session, buildCircuit(library, { { "logic_or2", 30, 10, "K1" } }, {}), dir));
		for (int n = 3; n <= kMaxInputs; ++n)
		{
			const CommandResult added = session.run(QStringLiteral("edit.addContact"), { { "instance", "K1" } });
			TEST_ASSERT_M(added.ok, code(added).toStdString());
			TEST_COMPARE(storedInputs(session, "K1"), n);
			TEST_COMPARE(shownInputs(session, "K1"), n);
			TEST_ASSERT(PushbuttonContactsTestHelpers::tagged(session, "K1")->definition == stableId("logic_or2"));
		}
		const CommandResult ninth = session.run(QStringLiteral("edit.addContact"), { { "instance", "K1" } });
		TEST_COMPARE(code(ninth), QString("edit.inputCount"));
		TEST_ASSERT(!ninth.diagnostics.empty() && ninth.diagnostics.front().arguments == (QStringList{ "K1", "2", "8" }));
		for (int n = kMaxInputs - 1; n >= kMinInputs; --n)
		{
			TEST_ASSERT(session.run(QStringLiteral("edit.removeContact"), { { "instance", "K1" } }).ok);
			TEST_COMPARE(shownInputs(session, "K1"), n);
		}
		TEST_COMPARE(storedInputs(session, "K1"), 0);
		TEST_COMPARE(code(session.run(QStringLiteral("edit.removeContact"), { { "instance", "K1" } })), QString("edit.inputCount"));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// K1 with IN1..IN3 wired: dropping IN3 (edit.setInputs 2 or -) is edit.inputWired naming K1 and IN3 and changes
	// nothing; 1 and 9 inputs are edit.inputCount; a NOT and an XOR are edit.noInputCount; IN1 and IN2 keep their wires
	// through 3 -> 5 -> 3.
	TEST_FUNCTION(refusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GateInputsTestHelpers;
		using ContactListTestHelpers::code;

		QTemporaryDir dir;
		ProjectSession session;
		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const Project circuit = buildCircuit(library,
			{ { "logic_const_bit", 10, 9, "" }, { "logic_const_bit", 10, 11, "" }, { "logic_const_bit", 10, 13, "" }, { "logic_and2", 30, 10, "K1", {}, 3 },
			  { "logic_not", 30, 30, "K2" }, { "logic_xor2", 30, 40, "K3" } },
			{ { 13, 9, 27, 9 }, { 13, 11, 27, 11 }, { 13, 13, 27, 13 } });
		TEST_ASSERT(LogicVisualsTestHelpers::openWithLogic(session, circuit, dir));
		TEST_COMPARE(shownInputs(session, "K1"), 3);
		const QByteArray before = writeProject(session.context().project);
		const CommandResult wired = session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 2 } });
		TEST_COMPARE(code(wired), QString("edit.inputWired"));
		TEST_ASSERT(!wired.diagnostics.empty() && wired.diagnostics.front().arguments == (QStringList{ "K1", "IN3" }));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.removeContact"), { { "instance", "K1" } })), QString("edit.inputWired"));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 9 } })), QString("edit.inputCount"));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 1 } })), QString("edit.inputCount"));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.setInputs"), { { "instance", "K2" }, { "inputs", 3 } })), QString("edit.noInputCount"));
		TEST_COMPARE(code(session.run(QStringLiteral("edit.addContact"), { { "instance", "K3" } })), QString("edit.noContactList"));
		TEST_ASSERT(writeProject(session.context().project) == before);

		TEST_ASSERT(session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 5 } }).ok);
		TEST_COMPARE(shownInputs(session, "K1"), 5);
		TEST_ASSERT(session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 3 } }).ok);
		TEST_COMPARE(shownInputs(session, "K1"), 3);
		const Definition& block = SheetContentTestHelpers::currentBlock(session);
		const Instance* k1 = PushbuttonContactsTestHelpers::tagged(session, "K1");
		std::size_t wiredPins = 0;
		for (const Net& net : block.nets(session.context().project))
			for (const PinRef& pin : net.pins)
				wiredPins += pin.instance == k1->id() && !net.wires.empty() ? 1 : 0;
		TEST_COMPARE(wiredPins, std::size_t(3));
	}

	// + + - is three undo steps labelled edit.addContact / edit.removeContact; undo walks back to the gate's own count
	// (no stored count) and redo forward again. edit.setInputs is one step too.
	TEST_FUNCTION(undoSteps)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GateInputsTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(LogicVisualsTestHelpers::openWithLogic(session, buildCircuit(LogicLibraryTestHelpers::logicLibrary(), { { "logic_nor2", 30, 10, "K1" } }, {}), dir));
		const int start = session.undoStack().index();
		TEST_ASSERT(session.run(QStringLiteral("edit.addContact"), { { "instance", "K1" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.addContact"), { { "instance", "K1" } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.removeContact"), { { "instance", "K1" } }).ok);
		TEST_COMPARE(session.undoStack().index(), start + 3);
		TEST_COMPARE(session.undoStack().text(start), QString("edit.addContact"));
		TEST_COMPARE(session.undoStack().text(start + 2), QString("edit.removeContact"));
		TEST_COMPARE(storedInputs(session, "K1"), 3);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(storedInputs(session, "K1"), 4);
		TEST_COMPARE(shownInputs(session, "K1"), 4);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(storedInputs(session, "K1"), 0);
		TEST_COMPARE(shownInputs(session, "K1"), 2);
		TEST_ASSERT(session.run(QStringLiteral("edit.redo")).ok);
		TEST_COMPARE(storedInputs(session, "K1"), 3);
		TEST_ASSERT(session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 7 } }).ok);
		TEST_COMPARE(session.undoStack().text(session.undoStack().index() - 1), QString("edit.setInputs"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(storedInputs(session, "K1"), 3);
	}

	// With a pushbutton and a gate selected, + (no instance) gives the pushbutton a contact and the gate an input in
	// one step, and - takes both back.
	TEST_FUNCTION(mixedSelection)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GateInputsTestHelpers;
		using ContactListTestHelpers::code;

		QTemporaryDir dir;
		ProjectSession session;
		const Project circuit = buildCircuit(mixedLibrary(), { { "pb_no", 8, 4, "S1" }, { "logic_and2", 30, 10, "K1" } }, {});
		TEST_ASSERT(LogicVisualsTestHelpers::openWithLogic(session, circuit, dir));
		TEST_ASSERT(session.run(QStringLiteral("edit.selectAll")).ok);
		const int start = session.undoStack().index();
		const CommandResult added = session.run(QStringLiteral("edit.addContact"));
		TEST_ASSERT_M(added.ok, code(added).toStdString());
		TEST_COMPARE(session.undoStack().index(), start + 1);
		TEST_COMPARE(shownInputs(session, "K1"), 3);
		TEST_ASSERT(ContactListTestHelpers::storedContacts(session, "S1") == (std::vector<bool>{ true, true }));
		TEST_ASSERT(session.run(QStringLiteral("edit.removeContact")).ok);
		TEST_COMPARE(storedInputs(session, "K1"), 0);
		TEST_ASSERT(ContactListTestHelpers::storedContacts(session, "S1").empty());
	}

	// The count is written as "inputs": 5 and read back (the shown part has 5 inputs), byte for byte; the gate's own
	// count is not written; 1, 9 and 2.5 are file.invalid.
	TEST_FUNCTION(formatRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GateInputsTestHelpers;
		using ContactListTestHelpers::compact;

		const Project library = LogicLibraryTestHelpers::logicLibrary();
		const QByteArray own = writeProject(buildCircuit(library, { { "logic_and2", 30, 10, "K1" } }, {}));
		TEST_ASSERT(!compact(own).contains("\"inputs\":"));
		const QByteArray written = writeProject(buildCircuit(library, { { "logic_and2", 30, 10, "K1", {}, 5 } }, {}));
		TEST_ASSERT(compact(written).contains("\"inputs\":5"));
		Project again;
		Diagnostic error;
		TEST_ASSERT_M(readProject(written, again, error), describe(error));
		bool found = false;
		for (const Sheet& sheet : again.definition(again.root)->sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.definition == stableId("logic_and2"))
				{
					found = true;
					TEST_COMPARE(instance.inputs, 5);
					TEST_ASSERT(again.definitionOf(instance) && again.definitionOf(instance)->pins().size() == 6);
					TEST_ASSERT(again.definition(instance.definition)->pins().size() == 3);
				}
		TEST_ASSERT(found);
		TEST_ASSERT(writeProject(again) == written);
		const qsizetype at = written.indexOf("\"inputs\"");
		const qsizetype value = written.indexOf('5', at);
		TEST_ASSERT(at >= 0 && value > at);
		for (const char* bad : { "1", "9", "2.5" })
		{
			Project broken;
			TEST_ASSERT_M(!readProject(written.left(value) + bad + written.mid(value + 1), broken, error), bad);
			TEST_COMPARE(error.code, QString("file.invalid"));
		}
	}

	// An AND with 8 inputs all wired to 1 drives 1, with the 8th at 0 it drives 0; a NOR with 8 open inputs drives 1 (an
	// open input reads 0). The Gate behaviour reads any input count.
	TEST_FUNCTION(eightInputsSimulate)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		const Project library = LogicLibraryTestHelpers::logicLibrary();
		std::vector<PartAt> parts{ { "logic_and2", 30, 10, "K1", {}, 8 }, { "logic_and2", 30, 40, "K2", {}, 8 }, { "logic_nor2", 30, 70, "K3", {}, 8 } };
		std::vector<WireAt> wires;
		for (const int top : { 10, 40 })
			for (int k = 1; k <= 8; ++k)
			{
				const int y = top + 2 * k - 3;
				const double value = top == 40 && k == 8 ? 0.0 : 1.0;
				parts.push_back({ "logic_const_bit", 10, y, "", { { Keys::kValue, value } } });
				wires.push_back({ 13, y, 27, y });
			}
		const Project project = buildCircuit(library, parts, wires);
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(project);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_COMPARE(LogicLibraryTestHelpers::valueOf(simulation, project, "K1.OUT"), std::string("1"));
		TEST_COMPARE(LogicLibraryTestHelpers::valueOf(simulation, project, "K2.OUT"), std::string("0"));
		TEST_COMPARE(LogicLibraryTestHelpers::valueOf(simulation, project, "K3.OUT"), std::string("1"));
	}

	// A project that embeds the former AND (3 inputs) (no migration, D-073) loads, keeps its bytes, compiles and runs
	// (three 1 inputs drive 1); its gate takes an input count as well (+ gives it IN4 as pin 5).
	TEST_FUNCTION(formerVariantStillWorks)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace GateInputsTestHelpers;
		using ContactListTestHelpers::code;

		const Project library = mixedLibrary();
		const Project circuit = buildCircuit(library,
			{ { "logic_const_bit", 10, 9, "" }, { "logic_const_bit", 10, 11, "" }, { "logic_const_bit", 10, 13, "" }, { "logic_and3", 30, 10, "K1" } },
			{ { 13, 9, 27, 9 }, { 13, 11, 27, 11 }, { 13, 13, 27, 13 } });
		const QByteArray bytes = writeProject(circuit);
		Project loaded;
		Diagnostic error;
		TEST_ASSERT_M(readProject(bytes, loaded, error), describe(error));
		TEST_ASSERT(writeProject(loaded) == bytes);
		TEST_ASSERT(loaded.definition(stableId("logic_and3")) && LogicLibraryTestHelpers::logicLibrary().definition(stableId("logic_and3")) == nullptr);
		const std::shared_ptr<const RuntimeModel> model = SimulationTestHelpers::compiled(loaded);
		TEST_ASSERT(model != nullptr);
		if (!model)
			return;
		Simulation simulation(model);
		LogicEngineTestHelpers::stepOnce(simulation);
		TEST_COMPARE(LogicLibraryTestHelpers::valueOf(simulation, loaded, "K1.OUT"), std::string("1"));

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(LogicVisualsTestHelpers::openWithLogic(session, loaded, dir));
		const CommandResult added = session.run(QStringLiteral("edit.addContact"), { { "instance", "K1" } });
		TEST_ASSERT_M(added.ok, code(added).toStdString());
		TEST_COMPARE(storedInputs(session, "K1"), 4);
		const Definition* shown = ContactListTestHelpers::shownPart(session, "K1");
		TEST_ASSERT(shown && shown->id() == stableId("logic_and3") && shown->pin(5) && shown->pin(5)->name == "IN4");
		TEST_COMPARE(code(session.run(QStringLiteral("edit.setInputs"), { { "instance", "K1" }, { "inputs", 2 } })), QString("edit.inputWired"));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_gateInputs);
