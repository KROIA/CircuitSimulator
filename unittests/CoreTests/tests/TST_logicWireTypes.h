// @file TST_logicWireTypes.h
// @brief Typed logic wires (T-233, D-072): a logic net's type is its first pin's (BusNets::logicWires; untyped while it
// has no pin), and Transaction::logicTypeMismatch refuses every edit that would join logic nets of different signal
// types with edit.logicTypeMismatch: addWire, place, move, paste, net labels (placed and renamed), the contact count;
// joins of one type pass; a mixed net of an older file loads, takes unrelated edits and pins of its own types, and
// refuses a new type; the command (edit.addWire) reports the code and leaves no undo step.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <QTemporaryDir>

namespace LogicWireTypesTestHelpers
{
	using namespace CircuitSimulator;

	// A part with one logic pin OUT of `type` at (2, 0), or (with `contacts` > 0) a Contact part with that many poles
	// of logic pins at (2k, -2) and (2k, 2): pole 1 bit, the others `type`.
	inline Definition logicPart(const QString& name, const QString& type, int contacts = 0, const QUuid& variantOf = QUuid())
	{
		Definition part(Definition::Kind::Part, QUuid::createUuid());
		part.name = { { "en", name } };
		part.behaviour = contacts > 0 ? Keys::kContact : QStringLiteral("test");
		part.variantOf = variantOf;
		const auto add = [&part](const QString& pinName, const QPoint& at, const QString& signalType, Id id) {
			PinDecl pin;
			pin.name = pinName;
			pin.position = at;
			pin.domain = Keys::kLogic;
			pin.signalType = signalType;
			part.addPin(pin, id);
		};
		if (contacts == 0)
			add(QStringLiteral("OUT"), QPoint(2, 0), type, 0);
		for (int k = 0; k < contacts; ++k)
		{
			const QString signal = k == 0 ? Keys::kBit : type;
			add(QString::number(2 * k + 1), QPoint(2 * k, -2), signal, Id(2 * k + 1));
			add(QString::number(2 * k + 2), QPoint(2 * k, 2), signal, Id(2 * k + 2));
		}
		return part;
	}

	struct Fixture
	{
		Project project;
		QUuid root;
		Id sheet = 0;
		QUuid bit;
		QUuid integer;
		QUuid real;
	};

	inline Fixture fixture()
	{
		Fixture f;
		f.root = QUuid::createUuid();
		f.project.root = f.root;
		Definition root(Definition::Kind::Block, f.root);
		root.name = { { "en", "Main" } };
		f.sheet = root.addSheet(QStringLiteral("Main"));
		f.project.addDefinition(root);
		for (const auto& [name, type, id] : { std::tuple<const char*, QString, QUuid*>{ "BitSource", Keys::kBit, &f.bit },
											  std::tuple<const char*, QString, QUuid*>{ "IntSource", Keys::kInt, &f.integer },
											  std::tuple<const char*, QString, QUuid*>{ "RealSource", Keys::kReal, &f.real } })
		{
			const Definition part = logicPart(QString::fromLatin1(name), type);
			*id = part.id();
			f.project.addDefinition(part);
		}
		return f;
	}

	// Places `part` at (x, y) in its own committed transaction; the instance id, 0 when refused.
	inline Id place(Fixture& f, const QUuid& part, int x, int y)
	{
		Transaction t(f.project, QStringLiteral("place"));
		Instance instance;
		instance.definition = part;
		instance.position = QPoint(x, y);
		const Id id = placeInstance(t, f.root, f.sheet, instance);
		return id != 0 && t.commit().errors.empty() ? id : 0;
	}

	inline Wire wireOf(std::initializer_list<QPoint> points)
	{
		Wire wire;
		wire.points = points;
		return wire;
	}

	// The codes of a commit's errors, joined.
	inline QString codes(const CommitResult& result)
	{
		QStringList list;
		for (const Diagnostic& error : result.errors)
			list.append(error.code);
		return list.join(QLatin1Char(','));
	}

	// The commit refused with edit.logicTypeMismatch naming the types `a` and `b`.
	inline bool refusedWith(const CommitResult& result, const QString& a, const QString& b)
	{
		if (result.errors.size() != 1 || result.errors.front().code != QLatin1String("edit.logicTypeMismatch"))
			return false;
		const QStringList& arguments = result.errors.front().arguments;
		return arguments.size() == 4 && arguments.contains(a) && arguments.contains(b) && result.errors.front().locations.size() == 2;
	}

	inline Id addWire(Fixture& f, std::initializer_list<QPoint> points, CommitResult* result = nullptr)
	{
		Transaction t(f.project, QStringLiteral("wire"));
		const Id id = CircuitSimulator::addWire(t, f.root, f.sheet, wireOf(points));
		CommitResult committed = t.commit();
		const bool ok = id != 0 && committed.errors.empty();
		if (result)
			*result = std::move(committed);
		return ok ? id : 0;
	}

	inline const Definition& rootOf(const Fixture& f)
	{
		return *f.project.definition(f.root);
	}
}

class TST_logicWireTypes : public UnitTest::Test
{
	TEST_CLASS(TST_logicWireTypes)
public:
	TST_logicWireTypes()
		: Test("TST_logicWireTypes")
	{
		ADD_TEST(TST_logicWireTypes::wireRefused);
		ADD_TEST(TST_logicWireTypes::untypedThenTyped);
		ADD_TEST(TST_logicWireTypes::placeRefused);
		ADD_TEST(TST_logicWireTypes::moveRefused);
		ADD_TEST(TST_logicWireTypes::pasteRefused);
		ADD_TEST(TST_logicWireTypes::labelsRefused);
		ADD_TEST(TST_logicWireTypes::contactCountRefused);
		ADD_TEST(TST_logicWireTypes::mixedLegacyNet);
		ADD_TEST(TST_logicWireTypes::commandRefused);
	}

private:
	// A wire from a bit pin to an int pin is refused (both types named, both instances located) and changes nothing; a
	// wire between two bit pins and one between two int pins pass.
	TEST_FUNCTION(wireRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicWireTypesTestHelpers;
		Fixture f = fixture();
		const Id b1 = place(f, f.bit, 0, 0);
		const Id i1 = place(f, f.integer, 10, 0);
		const Id b2 = place(f, f.bit, 0, 10);
		const Id i2 = place(f, f.integer, 10, 10);
		TEST_ASSERT(b1 != 0 && i1 != 0 && b2 != 0 && i2 != 0);
		const quint64 stamp = rootOf(f).stamp();

		CommitResult result;
		TEST_COMPARE(addWire(f, { QPoint(2, 0), QPoint(12, 0) }, &result), Id(0));
		TEST_ASSERT_M(refusedWith(result, Keys::kBit, Keys::kInt), codes(result).toStdString());
		if (!result.errors.empty() && result.errors.front().locations.size() == 2)
		{
			TEST_ASSERT(result.errors.front().locations[0].element == b1 && result.errors.front().locations[1].element == i1);
			TEST_COMPARE(result.errors.front().arguments.front(), QStringLiteral("#%1:OUT").arg(b1));
		}
		TEST_COMPARE(rootOf(f).stamp(), stamp);	// rolled back
		TEST_ASSERT(rootOf(f).sheets().front().wires().empty());

		TEST_ASSERT(addWire(f, { QPoint(2, 0), QPoint(2, 10) }) != 0);		// bit to bit
		TEST_ASSERT(addWire(f, { QPoint(12, 0), QPoint(12, 10) }) != 0);	// int to int
		const std::shared_ptr<const BusNets> nets = busNets(f.project, rootOf(f));
		TEST_COMPARE(int(nets->logicWires.size()), 2);
		for (const auto& [wire, type] : nets->logicWires)
			TEST_ASSERT(type == Keys::kBit || type == Keys::kInt);
		CS_UNUSED(b2);
		CS_UNUSED(i2);
	}

	// A wire without pins has no type; the first typed pin gives the net its type; a pin of another type is then
	// refused, one of the same type joins.
	TEST_FUNCTION(untypedThenTyped)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicWireTypesTestHelpers;
		Fixture f = fixture();
		TEST_ASSERT(place(f, f.real, 0, 0) != 0);
		TEST_ASSERT(place(f, f.bit, 30, 0) != 0);
		TEST_ASSERT(place(f, f.real, 0, 10) != 0);
		const Id loose = addWire(f, { QPoint(10, 0), QPoint(20, 0) });
		TEST_ASSERT(loose != 0);
		TEST_ASSERT(!busNets(f.project, rootOf(f))->isLogicWire(loose));	// untyped

		const Id typed = addWire(f, { QPoint(2, 0), QPoint(10, 0) });
		TEST_ASSERT(typed != 0);
		const std::shared_ptr<const BusNets> nets = busNets(f.project, rootOf(f));
		TEST_ASSERT(nets->isLogicWire(loose) && nets->isLogicWire(typed));
		if (nets->isLogicWire(loose))
			TEST_COMPARE(nets->logicWires.at(loose), Keys::kReal);

		CommitResult result;
		TEST_COMPARE(addWire(f, { QPoint(20, 0), QPoint(32, 0) }, &result), Id(0));	// the bit pin at (32, 0)
		TEST_ASSERT_M(refusedWith(result, Keys::kReal, Keys::kBit), codes(result).toStdString());
		TEST_ASSERT(addWire(f, { QPoint(20, 0), QPoint(20, 10), QPoint(2, 10) }) != 0);	// the second real pin
	}

	// edit.place: a part whose pin lands on a wire end of another type is refused; one of the same type is placed.
	TEST_FUNCTION(placeRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicWireTypesTestHelpers;
		Fixture f = fixture();
		TEST_ASSERT(place(f, f.bit, 0, 0) != 0);
		TEST_ASSERT(addWire(f, { QPoint(2, 0), QPoint(8, 0) }) != 0);
		const quint64 stamp = rootOf(f).stamp();

		Transaction t(f.project, QStringLiteral("place"));
		Instance instance;
		instance.definition = f.integer;
		instance.position = QPoint(6, 0);	// OUT at (8, 0)
		TEST_ASSERT(placeInstance(t, f.root, f.sheet, instance) != 0);
		const CommitResult result = t.commit();
		TEST_ASSERT_M(refusedWith(result, Keys::kBit, Keys::kInt), codes(result).toStdString());
		TEST_COMPARE(rootOf(f).stamp(), stamp);
		TEST_ASSERT(place(f, f.bit, 6, 0) != 0);
	}

	// edit.move: moving an int part so its pin lands on a bit wire is refused as a whole; a move elsewhere passes.
	TEST_FUNCTION(moveRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicWireTypesTestHelpers;
		Fixture f = fixture();
		TEST_ASSERT(place(f, f.bit, 0, 0) != 0);
		TEST_ASSERT(addWire(f, { QPoint(2, 0), QPoint(8, 0) }) != 0);
		const Id moved = place(f, f.integer, 6, 10);
		TEST_ASSERT(moved != 0);
		{
			Transaction t(f.project, QStringLiteral("move"));
			TEST_ASSERT(moveElements(t, f.root, { moved }, QPoint(0, -10)));
			const CommitResult result = t.commit();
			TEST_ASSERT_M(refusedWith(result, Keys::kBit, Keys::kInt), codes(result).toStdString());
		}
		TEST_COMPARE(rootOf(f).instance(moved)->position, QPoint(6, 10));
		Transaction t(f.project, QStringLiteral("move"));
		TEST_ASSERT(moveElements(t, f.root, { moved }, QPoint(0, 4)));
		TEST_ASSERT(t.commit().errors.empty());
	}

	// edit.paste: a fragment whose int pin lands on a bit wire end is refused; pasted elsewhere it passes.
	TEST_FUNCTION(pasteRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicWireTypesTestHelpers;
		Fixture f = fixture();
		TEST_ASSERT(place(f, f.bit, 0, 0) != 0);
		TEST_ASSERT(addWire(f, { QPoint(2, 0), QPoint(8, 0) }) != 0);

		Project fragment;
		fragment.root = QUuid::createUuid();
		Definition content(Definition::Kind::Block, fragment.root);
		const Id sheet = content.addSheet(QStringLiteral("Clip"));
		Instance instance;
		instance.definition = f.integer;
		instance.position = QPoint(0, 0);
		content.addInstance(sheet, instance);
		fragment.addDefinition(content);
		fragment.addDefinition(*f.project.definition(f.integer));
		{
			Transaction t(f.project, QStringLiteral("paste"));
			TEST_ASSERT(!pasteFragment(t, f.root, f.sheet, fragment, QPoint(6, 0)).empty());	// OUT at (8, 0)
			const CommitResult result = t.commit();
			TEST_ASSERT_M(refusedWith(result, Keys::kBit, Keys::kInt), codes(result).toStdString());
		}
		TEST_COMPARE(int(rootOf(f).sheets().front().instances().size()), 1);
		Transaction t(f.project, QStringLiteral("paste"));
		TEST_ASSERT(!pasteFragment(t, f.root, f.sheet, fragment, QPoint(6, 20)).empty());
		TEST_ASSERT(t.commit().errors.empty());
	}

	// Net labels: a label that would join a bit net and an int net of the same name is refused, placed or renamed; a
	// label joining two bit nets passes.
	TEST_FUNCTION(labelsRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicWireTypesTestHelpers;
		Fixture f = fixture();
		TEST_ASSERT(place(f, f.bit, 0, 0) != 0);
		TEST_ASSERT(place(f, f.integer, 0, 10) != 0);
		TEST_ASSERT(place(f, f.bit, 0, 20) != 0);
		TEST_ASSERT(addWire(f, { QPoint(2, 0), QPoint(6, 0) }) != 0);
		TEST_ASSERT(addWire(f, { QPoint(2, 10), QPoint(6, 10) }) != 0);
		TEST_ASSERT(addWire(f, { QPoint(2, 20), QPoint(6, 20) }) != 0);
		const auto label = [](const char* name, const QPoint& at) {
			Label made;
			made.kind = Label::Kind::Net;
			made.name = QString::fromLatin1(name);
			made.position = at;
			return made;
		};
		{
			Transaction t(f.project, QStringLiteral("label"));
			TEST_ASSERT(placeLabel(t, f.root, f.sheet, label("SIG", QPoint(6, 0))) != 0);
			TEST_ASSERT(t.commit().errors.empty());
		}
		{
			Transaction t(f.project, QStringLiteral("label"));
			TEST_ASSERT(placeLabel(t, f.root, f.sheet, label("SIG", QPoint(6, 10))) != 0);
			const CommitResult result = t.commit();
			TEST_ASSERT_M(refusedWith(result, Keys::kBit, Keys::kInt), codes(result).toStdString());
		}
		Id other = 0;
		{
			Transaction t(f.project, QStringLiteral("label"));
			other = placeLabel(t, f.root, f.sheet, label("NUM", QPoint(6, 10)));
			TEST_ASSERT(other != 0 && t.commit().errors.empty());
		}
		{
			Transaction t(f.project, QStringLiteral("rename"));
			TEST_ASSERT(renameLabel(t, f.root, other, QStringLiteral("SIG")));
			const CommitResult result = t.commit();
			TEST_ASSERT_M(refusedWith(result, Keys::kBit, Keys::kInt), codes(result).toStdString());
		}
		TEST_COMPARE(rootOf(f).label(other)->name, QStringLiteral("NUM"));
		Transaction t(f.project, QStringLiteral("label"));
		TEST_ASSERT(placeLabel(t, f.root, f.sheet, label("SIG", QPoint(6, 20))) != 0);	// bit to bit
		TEST_ASSERT(t.commit().errors.empty());
	}

	// edit.setContacts: the new pole of a member lands on a bit wire end with int pins: refused; a member whose new pole
	// is bit there passes.
	TEST_FUNCTION(contactCountRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicWireTypesTestHelpers;
		Fixture f = fixture();
		const Definition base = logicPart(QStringLiteral("Contact"), Keys::kBit, 1);
		const Definition intPoles = logicPart(QStringLiteral("Contact int"), Keys::kInt, 2, base.id());
		const Definition bitPoles = logicPart(QStringLiteral("Contact bit"), Keys::kBit, 3, base.id());
		f.project.addDefinition(base);
		f.project.addDefinition(intPoles);
		f.project.addDefinition(bitPoles);
		const Id contact = place(f, base.id(), 20, 0);
		TEST_ASSERT(contact != 0);
		TEST_ASSERT(place(f, f.bit, 0, 2) != 0);
		TEST_ASSERT(addWire(f, { QPoint(2, 2), QPoint(22, 2) }) != 0);	// the bit pin to pole 2's lower pin (22, 2)
		{
			Transaction t(f.project, QStringLiteral("contacts"));
			TEST_ASSERT(setContactCount(t, f.root, { contact }, 2, {}));
			const CommitResult result = t.commit();
			TEST_ASSERT_M(refusedWith(result, Keys::kBit, Keys::kInt), codes(result).toStdString());
		}
		TEST_COMPARE(rootOf(f).instance(contact)->definition, base.id());
		Transaction t(f.project, QStringLiteral("contacts"));
		TEST_ASSERT(setContactCount(t, f.root, { contact }, 3, {}));
		TEST_ASSERT(t.commit().errors.empty());
	}

	// A net of an older file that joins a bit and an int pin loads; an unrelated edit, a wire to another bit pin and
	// an edit on the net itself pass; a real pin joining it is refused.
	TEST_FUNCTION(mixedLegacyNet)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicWireTypesTestHelpers;
		Fixture f = fixture();
		{
			Definition& root = *f.project.definition(f.root);
			Instance bit;
			bit.definition = f.bit;
			bit.position = QPoint(0, 0);
			Instance integer;
			integer.definition = f.integer;
			integer.position = QPoint(10, 0);
			TEST_ASSERT(root.addInstance(f.sheet, bit) != 0 && root.addInstance(f.sheet, integer) != 0);
			TEST_ASSERT(root.addWire(f.sheet, wireOf({ QPoint(2, 0), QPoint(12, 0) })) != 0);	// written by an older version
		}
		Project loaded;
		Diagnostic error;
		TEST_ASSERT_M(readProject(writeProject(f.project), loaded, error), error.code.toStdString());
		f.project = loaded;
		const std::shared_ptr<const BusNets> nets = busNets(f.project, rootOf(f));
		TEST_COMPARE(int(nets->logicNets.size()), 1);
		if (nets->logicNets.size() == 1)
			TEST_COMPARE(int(nets->logicNets.front().pins.size()), 2);

		TEST_ASSERT(place(f, f.real, 40, 40) != 0);	// unrelated
		TEST_ASSERT(place(f, f.bit, 0, 10) != 0);
		TEST_ASSERT(addWire(f, { QPoint(2, 10), QPoint(6, 10), QPoint(6, 0) }) != 0);	// a bit pin joins the mixed net
		TEST_ASSERT(place(f, f.real, 20, 10) != 0);
		CommitResult result;
		TEST_COMPARE(addWire(f, { QPoint(22, 10), QPoint(22, 4), QPoint(8, 4), QPoint(8, 0) }, &result), Id(0));
		TEST_ASSERT_M(result.errors.size() == 1 && result.errors.front().code == QLatin1String("edit.logicTypeMismatch")
						  && result.errors.front().arguments.contains(Keys::kReal),
					  codes(result).toStdString());
	}

	// edit.addWire through the session: refused with edit.logicTypeMismatch, no undo step, the file's bytes unchanged.
	TEST_FUNCTION(commandRefused)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LogicWireTypesTestHelpers;
		Fixture f = fixture();
		TEST_ASSERT(place(f, f.bit, 0, 0) != 0);
		TEST_ASSERT(place(f, f.integer, 10, 0) != 0);
		QTemporaryDir temp;
		const QString path = temp.filePath(QStringLiteral("typed.csim"));
		{
			QFile file(path);
			TEST_ASSERT(file.open(QIODevice::WriteOnly));
			file.write(writeProject(f.project));
		}
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);
		const QByteArray before = writeProject(session.context().project);
		const int steps = session.undoStack().count();
		const CommandResult result = session.run(QStringLiteral("edit.addWire"), { { "points", QVariantList{ QPoint(2, 0), QPoint(12, 0) } } });
		TEST_ASSERT(!result.ok);
		TEST_COMPARE(CommandTestHelpers::firstCode(result), QString("edit.logicTypeMismatch"));
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_ASSERT(writeProject(session.context().project) == before);
	}
};

TEST_INSTANTIATE(TST_logicWireTypes);
