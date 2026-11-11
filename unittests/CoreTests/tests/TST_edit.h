// @file TST_edit.h
// @brief Tests of the edit module: transactions (roll back, commit, invariant check) and the edit operations.
#pragma once

#include "CircuitSimulator.h"
#include "TST_model.h"
#include "UnitTest.h"

namespace EditTestHelpers
{
	using namespace CircuitSimulator;

	inline bool sameBinding(const ActionBinding& a, const ActionBinding& b)
	{
		return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const ActionSource& x, const ActionSource& y)
			{ return x.kind == y.kind && x.key == y.key && x.mode == y.mode; });
	}

	inline bool sameInstance(const Instance& a, const Instance& b)
	{
		return a.id() == b.id() && a.definition == b.definition && a.position == b.position && a.rotation == b.rotation
			&& a.mirrored == b.mirrored && a.parameters == b.parameters && a.device() == b.device()
			&& a.terminalOverrides() == b.terminalOverrides()
			&& std::equal(a.actions.begin(), a.actions.end(), b.actions.begin(), b.actions.end(), [](const auto& x, const auto& y)
				{ return x.first == y.first && sameBinding(x.second, y.second); });
	}

	inline bool sameSheet(const Sheet& a, const Sheet& b)
	{
		return a.id() == b.id() && a.name == b.name
			&& std::equal(a.instances().begin(), a.instances().end(), b.instances().begin(), b.instances().end(), sameInstance)
			&& std::equal(a.wires().begin(), a.wires().end(), b.wires().begin(), b.wires().end(),
				[](const Wire& x, const Wire& y) { return x.id() == y.id() && x.points == y.points; });
	}

	// Everything the edit operations can change, plus identity and counter.
	inline bool sameDefinition(const Definition& a, const Definition& b)
	{
		return a.id() == b.id() && a.kind() == b.kind() && a.nextId() == b.nextId() && a.tagLetter == b.tagLetter
			&& std::equal(a.devices().begin(), a.devices().end(), b.devices().begin(), b.devices().end(),
				[](const Device& x, const Device& y) { return x.id() == y.id() && x.tag == y.tag; })
			&& std::equal(a.sheets().begin(), a.sheets().end(), b.sheets().begin(), b.sheets().end(), sameSheet);
	}

	inline bool sameProject(const Project& a, const Project& b)
	{
		return a.root == b.root
			&& std::equal(a.definitions().begin(), a.definitions().end(), b.definitions().begin(), b.definitions().end(),
				[](const auto& x, const auto& y) { return x.first == y.first && sameDefinition(x.second, y.second); });
	}

	// A small relay circuit: coil (tag letter K, creates a device), NO contact (no tag letter), root block with one sheet.
	struct Circuit
	{
		Project project;
		QUuid coil, contact, root;
		Id sheet = 0;
		std::vector<Id> coilPins, contactPins;
	};

	inline Circuit relayCircuit()
	{
		using namespace ModelTestHelpers;
		Circuit c;

		Definition coil(Definition::Kind::Part);
		coil.behaviour = "Coil";
		coil.tagLetter = "K";
		coil.parameters = { { "timing", QString("none"), Exposure::Hidden }, { "ratedVoltage", 24.0, Exposure::Editable } };
		c.coilPins = { coil.addPin(pinAt("A1", 0, -2, "A1")), coil.addPin(pinAt("A2", 0, 2, "A2")) };
		c.coil = coil.id();
		c.project.addDefinition(coil);

		Definition contact(Definition::Kind::Part);
		contact.behaviour = "Contact";
		contact.parameters = { { "normallyOpen", true, Exposure::ReadOnly } };
		ActionSource device;
		ActionSource mouse;
		mouse.kind = ActionSource::Kind::Mouse;
		contact.actions = { { "switch", { device }, true, Exposure::Hidden }, { "switchManual", { mouse }, false, Exposure::Editable } };
		c.contactPins = { contact.addPin(pinAt("1", 0, -2)), contact.addPin(pinAt("2", 0, 2)) };
		c.contact = contact.id();
		c.project.addDefinition(contact);

		Definition root(Definition::Kind::Block);
		c.sheet = root.addSheet("Main");
		c.root = root.id();
		c.project.root = root.id();
		c.project.addDefinition(root);
		return c;
	}
}

class TST_edit : public UnitTest::Test
{
	TEST_CLASS(TST_edit)
public:
	TST_edit()
		: Test("TST_edit")
	{
		ADD_TEST(TST_edit::rollBackRestoresExactly);
		ADD_TEST(TST_edit::commitReportsChanges);
		ADD_TEST(TST_edit::violatedInvariantRollsBack);
		ADD_TEST(TST_edit::deletingDeviceUnbinds);
		ADD_TEST(TST_edit::operationsRefuse);
	}

private:
	TEST_FUNCTION(rollBackRestoresExactly)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;
		using namespace EditTestHelpers;

		Circuit c = relayCircuit();
		// Some content to change and delete.
		Id k1, coilId, contactId, wire;
		{
			Transaction t(c.project, "set up");
			coilId = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 0, 0));
			contactId = placeInstance(t, c.root, c.sheet, instanceOf(c.contact, 4, 0));
			k1 = c.project.definition(c.root)->instance(coilId)->device();
			TEST_ASSERT(bindToDevice(t, c.root, contactId, k1));
			wire = addWire(t, c.root, c.sheet, wireThrough({ QPoint(0, -2), QPoint(4, -2) }));
			TEST_ASSERT(t.commit().errors.empty());
		}
		const Project saved = c.project;

		Transaction t(c.project, "everything");
		const Id lamp = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 8, 0));
		TEST_ASSERT(lamp != 0);
		TEST_ASSERT(addWire(t, c.root, c.sheet, wireThrough({ QPoint(0, 2), QPoint(8, 2) })) != 0);
		TEST_ASSERT(deleteElement(t, c.root, wire));
		TEST_ASSERT(bindToDevice(t, c.root, contactId, 0));
		TEST_ASSERT(setTag(t, c.root, k1, "K9"));
		TEST_ASSERT(setParameter(t, c.root, coilId, "ratedVoltage", 230.0));
		ActionSource f5;
		f5.kind = ActionSource::Kind::Key;
		f5.key = "F5";
		TEST_ASSERT(setActionBinding(t, c.root, contactId, "switchManual", ActionBinding{ f5 }));
		TEST_ASSERT(setTerminalOverride(t, c.root, { coilId, c.coilPins[0] }, "X1"));
		TEST_ASSERT(deleteElement(t, c.root, k1));
		TEST_ASSERT(!sameProject(c.project, saved));

		t.rollBack();
		TEST_ASSERT(sameProject(c.project, saved));

		// Destroying an open transaction rolls it back too.
		{
			Transaction open(c.project, "dropped");
			TEST_ASSERT(deleteElement(open, c.root, c.sheet));
		}
		TEST_ASSERT(sameProject(c.project, saved));
	}

	TEST_FUNCTION(commitReportsChanges)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;
		using namespace EditTestHelpers;

		Circuit c = relayCircuit();
		const Definition before = *c.project.definition(c.root);

		Transaction t(c.project, "place");
		TEST_COMPARE(t.label(), QString("place"));
		const Id coilId = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 0, 0));
		const Id other = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 0, 6));
		const CommitResult result = t.commit();
		TEST_ASSERT(result.errors.empty());

		// Only the touched definition, once, with its before and after state.
		TEST_COMPARE(result.changes.size(), std::size_t(1));
		TEST_ASSERT(sameDefinition(result.changes[0].before, before));
		TEST_ASSERT(sameDefinition(result.changes[0].after, *c.project.definition(c.root)));

		// Each placed coil got its own device K1, K2 (02 section 5); a contact gets none.
		const Definition& root = *c.project.definition(c.root);
		TEST_COMPARE(root.device(root.instance(coilId)->device())->tag, QString("K1"));
		TEST_COMPARE(root.device(root.instance(other)->device())->tag, QString("K2"));

		// The committed change stays when the transaction ends.
		Transaction next(c.project, "contact");
		const Id contactId = placeInstance(next, c.root, c.sheet, instanceOf(c.contact, 4, 0));
		TEST_COMPARE(c.project.definition(c.root)->instance(contactId)->device(), Id(0));
		TEST_ASSERT(next.commit().errors.empty());
		next.rollBack();
		TEST_ASSERT(c.project.definition(c.root)->instance(contactId) != nullptr);
		TEST_COMPARE(c.project.definition(c.root)->devices().size(), std::size_t(2));
	}

	TEST_FUNCTION(violatedInvariantRollsBack)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;
		using namespace EditTestHelpers;

		Circuit c = relayCircuit();
		Definition inner(Definition::Kind::Block);
		const Id innerSheet = inner.addSheet("Main");
		c.project.addDefinition(inner);
		{
			Transaction t(c.project, "nest");
			TEST_ASSERT(placeInstance(t, c.root, c.sheet, instanceOf(inner.id(), 0, 0)) != 0);
			TEST_ASSERT(t.commit().errors.empty());
		}
		const Project saved = c.project;

		// Directly: a block placed in itself.
		Transaction self(c.project, "self");
		TEST_ASSERT(placeInstance(self, inner.id(), innerSheet, instanceOf(inner.id(), 0, 0)) != 0);
		CommitResult result = self.commit();
		TEST_COMPARE(result.errors.size(), std::size_t(1));
		TEST_COMPARE(result.errors[0].code, QString("edit.recursiveDefinition"));
		TEST_ASSERT(result.errors[0].locations[0].definition == inner.id());
		TEST_ASSERT(result.changes.empty());
		TEST_ASSERT(sameProject(c.project, saved));

		// Through another block: root contains inner, inner now places root.
		Transaction loop(c.project, "loop");
		TEST_ASSERT(placeInstance(loop, inner.id(), innerSheet, instanceOf(c.root, 0, 0)) != 0);
		TEST_ASSERT(setTag(loop, c.root, 0, "unused") == false);	// touches root without a change
		result = loop.commit();
		TEST_COMPARE(result.errors.size(), std::size_t(2));	// both touched definitions are in the cycle
		TEST_ASSERT(sameProject(c.project, saved));
	}

	TEST_FUNCTION(deletingDeviceUnbinds)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;
		using namespace EditTestHelpers;

		Circuit c = relayCircuit();
		Transaction t(c.project, "relay");
		const Id coilId = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 0, 0));
		const Id first = placeInstance(t, c.root, c.sheet, instanceOf(c.contact, 4, 0));
		const Id second = placeInstance(t, c.root, c.sheet, instanceOf(c.contact, 8, 0));
		const Definition& root = *c.project.definition(c.root);
		const Id k1 = root.instance(coilId)->device();
		TEST_ASSERT(bindToDevice(t, c.root, first, k1));
		TEST_ASSERT(bindToDevice(t, c.root, second, k1));
		TEST_ASSERT(t.commit().errors.empty());

		// The model alone keeps refusing a bound device.
		Definition copy = root;
		TEST_ASSERT(!copy.remove(k1));

		// The operation unbinds all three in the same transaction, then removes the device.
		Transaction del(c.project, "delete K1");
		TEST_ASSERT(deleteElement(del, c.root, k1));
		TEST_ASSERT(root.device(k1) == nullptr);
		TEST_COMPARE(root.instance(coilId)->device(), Id(0));
		TEST_COMPARE(root.instance(first)->device(), Id(0));
		TEST_COMPARE(root.instance(second)->device(), Id(0));
		const CommitResult result = del.commit();
		TEST_ASSERT(result.errors.empty());
		TEST_COMPARE(result.changes.size(), std::size_t(1));
		TEST_COMPARE(result.changes[0].before.instance(first)->device(), k1);
		TEST_ASSERT(result.changes[0].before.device(k1) != nullptr);
	}

	TEST_FUNCTION(operationsRefuse)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ModelTestHelpers;
		using namespace EditTestHelpers;

		Circuit c = relayCircuit();
		Transaction t(c.project, "refusals");
		const Id coilId = placeInstance(t, c.root, c.sheet, instanceOf(c.coil, 0, 0));
		const Id contactId = placeInstance(t, c.root, c.sheet, instanceOf(c.contact, 4, 0));
		const Definition& root = *c.project.definition(c.root);
		const Id k1 = root.instance(coilId)->device();
		TEST_ASSERT(bindToDevice(t, c.root, contactId, k1));
		const QUuid nowhere = QUuid::createUuid();

		// Place: unknown definition, unknown block, unknown sheet, into a part.
		TEST_COMPARE(placeInstance(t, c.root, c.sheet, instanceOf(nowhere, 0, 0)), Id(0));
		TEST_COMPARE(placeInstance(t, nowhere, c.sheet, instanceOf(c.coil, 0, 0)), Id(0));
		TEST_COMPARE(placeInstance(t, c.root, 99, instanceOf(c.coil, 0, 0)), Id(0));
		TEST_COMPARE(placeInstance(t, c.coil, 1, instanceOf(c.coil, 0, 0)), Id(0));
		TEST_COMPARE(root.devices().size(), std::size_t(1));	// a refused place creates no device
		TEST_COMPARE(addWire(t, c.root, 99, Wire()), Id(0));

		// Delete, bind, tag: unknown elements.
		TEST_ASSERT(!deleteElement(t, c.root, 0));
		TEST_ASSERT(!deleteElement(t, c.root, 99));
		TEST_ASSERT(!bindToDevice(t, c.root, contactId, 99));
		TEST_ASSERT(!bindToDevice(t, c.root, contactId, coilId));	// not a device
		TEST_ASSERT(!setTag(t, c.root, coilId, "K2"));

		// Parameters: only editable ones, only the default's type; nullopt returns to the default.
		TEST_ASSERT(!setParameter(t, c.root, coilId, "timing", QString("on-delay")));	// hidden
		TEST_ASSERT(!setParameter(t, c.root, contactId, "normallyOpen", false));		// read-only
		TEST_ASSERT(!setParameter(t, c.root, coilId, "missing", 1.0));
		TEST_ASSERT(!setParameter(t, c.root, coilId, "ratedVoltage", QString("230")));
		TEST_ASSERT(setParameter(t, c.root, coilId, "ratedVoltage", 230.0));
		TEST_ASSERT(std::get<double>(root.instance(coilId)->parameters.at("ratedVoltage")) == 230.0);
		TEST_ASSERT(setParameter(t, c.root, coilId, "ratedVoltage", std::nullopt));
		TEST_ASSERT(root.instance(coilId)->parameters.empty());

		// Action bindings: only editable ones; an empty binding is kept, nullopt returns to the default.
		TEST_ASSERT(!setActionBinding(t, c.root, contactId, "switch", ActionBinding()));	// hidden
		TEST_ASSERT(!setActionBinding(t, c.root, contactId, "missing", ActionBinding()));
		TEST_ASSERT(setActionBinding(t, c.root, contactId, "switchManual", ActionBinding()));
		TEST_ASSERT(root.instance(contactId)->actions.at("switchManual").empty());
		TEST_ASSERT(setActionBinding(t, c.root, contactId, "switchManual", std::nullopt));
		TEST_ASSERT(root.instance(contactId)->actions.empty());

		// Placeholder: an instance of a missing definition keeps its data.
		Instance unknown = instanceOf(nowhere, 0, 8);
		const Id placeholder = c.project.definition(c.root)->addInstance(c.sheet, unknown);
		TEST_ASSERT(!setParameter(t, c.root, placeholder, "ratedVoltage", 1.0));
		TEST_ASSERT(!setActionBinding(t, c.root, placeholder, "switchManual", ActionBinding()));

		// Terminal override colliding with a designation the device shows: refused (D-031).
		TEST_ASSERT(!setTerminalOverride(t, c.root, { contactId, c.contactPins[0] }, "A1"));
		TEST_ASSERT(!setTerminalOverride(t, c.root, { contactId, c.contactPins[0] }, "14"));
		TEST_ASSERT(setTerminalOverride(t, c.root, { contactId, c.contactPins[0] }, "43"));
		TEST_COMPARE(root.terminal(c.project, { contactId, c.contactPins[0] }), QString("43"));
		TEST_ASSERT(t.commit().errors.empty());
	}
};

TEST_INSTANTIATE(TST_edit);
