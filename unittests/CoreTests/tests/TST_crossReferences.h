// @file TST_crossReferences.h
// @brief Tests of the cross-reference engine (T-107, C1, C2, D-045 Q2): the EPLAN-style contact mirror of a coil with
// main, NO and NC contacts on two A3 sheets ("1.5 13-14", "2.7 21-22"), page-reference partners, the cache (same
// object while nothing changed, recomputed after an edit, a format change or a grid change), `none` sheets with their
// 16-grid columns on the split star-delta example, and query.crossReferences.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_labelCompile.h"
#include "tests/TST_library.h"
#include "tests/TST_model.h"
#include <QTemporaryDir>

namespace CrossReferenceTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	// Root block with two A3-landscape sheets (frame from x = 4, columns 16 grid wide at 2.5 mm; T-218: from x = 8,
	// 15.6 wide before). Device K1 (explicit tag): coil on sheet 1 at (20, 40) = column 2 (x = 20 is the border of columns
	// 1 and 2 and belongs to column 2; column 1 before T-218); main contacts on sheet 1 at (40, 20) = column 3; an NO contact on
	// sheet 1 at (78, 40) = column 5 (13-14); an NC contact on sheet 2 at (110, 40) = column 7 (21-22). A lamp bound to
	// K1 has no cross-reference. Page references "X" on both sheets, "Y" on sheet 2 alone.
	struct Fixture
	{
		Project project;
		QUuid root;
		Id sheet1 = 0;
		Id sheet2 = 0;
		Id k1 = 0;
		Id coil = 0;
		Id main = 0;
		Id no = 0;
		Id nc = 0;
		Id x1 = 0;
		Id x2 = 0;
		Id y = 0;
	};

	inline Fixture fixture(const QString& format = QStringLiteral("A3-landscape"))
	{
		const Project library = loadOrEmpty(kLibraryPath);
		Fixture f;
		Definition root(Definition::Kind::Block);
		root.name = { { "en", "Cross-references" } };
		f.root = root.id();
		f.project.root = root.id();
		f.sheet1 = root.addSheet("Control");
		f.sheet2 = root.addSheet("Aux");
		root.sheet(f.sheet1)->format = format;
		root.sheet(f.sheet2)->format = format;
		f.k1 = root.addDevice(QStringLiteral("K1"));
		auto place = [&](const char* type, Id sheet, int x, int y) {
			if (const Definition* part = library.definition(stableId(type)))
				f.project.addDefinition(*part);
			const Id id = root.addInstance(sheet, ModelTestHelpers::instanceOf(stableId(type), x, y));
			root.setDevice(id, f.k1);
			return id;
		};
		f.coil = place("coil", f.sheet1, 20, 40);
		f.main = place("main3", f.sheet1, 40, 20);
		f.no = place("no", f.sheet1, 78, 40);
		f.nc = place("nc", f.sheet2, 110, 40);
		place("lamp", f.sheet1, 60, 60);
		f.x1 = root.addLabel(f.sheet1, LabelCompileTestHelpers::labelAt("X", 150, 10, Label::Kind::PageReference));
		f.x2 = root.addLabel(f.sheet2, LabelCompileTestHelpers::labelAt("X", 10, 10, Label::Kind::PageReference));
		f.y = root.addLabel(f.sheet2, LabelCompileTestHelpers::labelAt("Y", 40, 10, Label::Kind::PageReference));
		root.addLabel(f.sheet2, LabelCompileTestHelpers::labelAt("X", 60, 10, Label::Kind::Net));	// a net label is no partner
		f.project.addDefinition(root);
		return f;
	}

	inline Definition& rootOf(Fixture& f)
	{
		return *f.project.definition(f.root);
	}
}

class TST_crossReferences : public UnitTest::Test
{
	TEST_CLASS(TST_crossReferences)
public:
	TST_crossReferences()
		: Test("TST_crossReferences")
	{
		ADD_TEST(TST_crossReferences::contactMirrorRows);
		ADD_TEST(TST_crossReferences::pageReferencePairs);
		ADD_TEST(TST_crossReferences::nextPageReferenceCycles);
		ADD_TEST(TST_crossReferences::cacheInvalidation);
		ADD_TEST(TST_crossReferences::noneSheets);
		ADD_TEST(TST_crossReferences::queryCommand);
	}

private:
	TEST_FUNCTION(contactMirrorRows)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CrossReferenceTestHelpers;

		const Fixture f = fixture();
		const std::shared_ptr<const CrossReferences> references = crossReferences(f.project, f.root);
		TEST_COMPARE(references->devices.size(), std::size_t(1));
		const DeviceCrossReference* k1 = references->device(f.k1);
		TEST_ASSERT(k1);
		TEST_COMPARE(k1->drivers.size(), std::size_t(1));
		TEST_COMPARE(k1->drivers.front().instance, f.coil);
		TEST_COMPARE(k1->drivers.front().terminals, QString("A1-A2"));
		TEST_COMPARE(k1->driverLocation(), QString("1.2"));	// T-218: was 1.1 (the coil's x = 20 is now a column border)
		// EPLAN style (Q2): main poles first, then NO, then NC; sheet.column and terminals, no row letter.
		TEST_COMPARE(k1->mirror(), QStringList({ "1.3 1-2", "1.3 3-4", "1.3 5-6", "1.5 13-14", "2.7 21-22" }));
		TEST_COMPARE(k1->contacts.size(), std::size_t(5));
		TEST_ASSERT(k1->contacts[0].kind == CrossReferenceContact::Kind::Main && k1->contacts[0].pole == 0 && k1->contacts[2].pole == 2);
		TEST_ASSERT(k1->contacts[3].kind == CrossReferenceContact::Kind::NormallyOpen && k1->contacts[3].instance == f.no);
		TEST_ASSERT(k1->contacts[4].kind == CrossReferenceContact::Kind::NormallyClosed && k1->contacts[4].instance == f.nc);
		TEST_COMPARE(k1->contacts[4].place.sheet, f.sheet2);
		TEST_COMPARE(k1->contacts[4].place.zone.column, 7);
		TEST_COMPARE(contactKindText(k1->contacts[4].kind), QString("NC"));
		// Every driver and follower finds its device; the lamp bound to K1 has no cross-reference.
		TEST_ASSERT(references->deviceOfInstance(f.coil) == k1 && references->deviceOfInstance(f.nc) == k1 && references->deviceOfInstance(f.main) == k1);
		TEST_ASSERT(!references->deviceOfInstance(f.nc + 1));

		// A follower without a driver keeps its rows and has no driver location; a device with neither is left out.
		Fixture unbound = fixture();
		TEST_ASSERT(rootOf(unbound).setDevice(unbound.coil, 0));
		const std::shared_ptr<const CrossReferences> withoutCoil = crossReferences(unbound.project, unbound.root);
		TEST_ASSERT(withoutCoil->device(unbound.k1) && withoutCoil->device(unbound.k1)->driverLocation().isEmpty());
		TEST_COMPARE(withoutCoil->device(unbound.k1)->mirror().size(), qsizetype(5));
	}

	TEST_FUNCTION(pageReferencePairs)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CrossReferenceTestHelpers;

		const Fixture f = fixture();
		const std::shared_ptr<const CrossReferences> references = crossReferences(f.project, f.root);
		// By sheet number, then x: X on sheet 1, then X and Y on sheet 2; the net label "X" is not listed.
		TEST_COMPARE(references->pageReferences.size(), std::size_t(3));
		TEST_COMPARE(references->pageReferences[0].label, f.x1);
		TEST_COMPARE(references->pageReferences[1].label, f.x2);
		TEST_COMPARE(references->pageReferences[2].label, f.y);
		const PageReferenceCrossReference* x1 = references->pageReference(f.x1);
		const PageReferenceCrossReference* x2 = references->pageReference(f.x2);
		TEST_ASSERT(x1 && x2);
		TEST_ASSERT((x1->partners == std::vector<Id>({ f.x2 })));
		TEST_ASSERT((x2->partners == std::vector<Id>({ f.x1 })));
		// (150, 10) is column 10 of sheet 1; (10, 10) column 1 of sheet 2: each shows the other's location.
		TEST_COMPARE(x1->place.location, QString("1.10"));
		TEST_COMPARE(references->pageReference(x1->partners.front())->place.location, QString("2.1"));
		TEST_ASSERT(references->pageReference(f.y)->partners.empty());	// unpaired (ERC, T-108)

		// A third "X" on sheet 2 is a partner of both others, in sheet and x order.
		Fixture three = fixture();
		const Id x3 = rootOf(three).addLabel(three.sheet2, LabelCompileTestHelpers::labelAt("X", 5, 20, Label::Kind::PageReference));
		const std::shared_ptr<const CrossReferences> more = crossReferences(three.project, three.root);
		TEST_ASSERT((more->pageReference(three.x1)->partners == std::vector<Id>({ x3, three.x2 })));
		TEST_ASSERT((more->pageReference(x3)->partners == std::vector<Id>({ three.x1, three.x2 })));
	}

	// T-156: Ctrl+click on a page reference goes to the next same-name page reference. Three "Z": a and b on sheet 1,
	// c on sheet 2. From a: b, then (previous b) c, then (previous c) b again; jumping on from each place reached visits
	// all three; a pair goes back and forth; an unpaired label goes nowhere.
	TEST_FUNCTION(nextPageReferenceCycles)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CrossReferenceTestHelpers;

		Fixture f = fixture();
		Definition& root = rootOf(f);
		const Id a = root.addLabel(f.sheet1, LabelCompileTestHelpers::labelAt("Z", 20, 80, Label::Kind::PageReference));
		const Id b = root.addLabel(f.sheet1, LabelCompileTestHelpers::labelAt("Z", 90, 80, Label::Kind::PageReference));
		const Id c = root.addLabel(f.sheet2, LabelCompileTestHelpers::labelAt("Z", 30, 80, Label::Kind::PageReference));
		const std::shared_ptr<const CrossReferences> references = crossReferences(f.project, f.root);
		const auto next = [&](Id label, Id previous) {
			const PageReferenceCrossReference* found = references->nextPageReference(label, previous);
			return found ? found->label : Id(0);
		};
		// Repeated jumps from a cycle through its partners.
		TEST_COMPARE(next(a, 0), b);
		TEST_COMPARE(next(a, b), c);
		TEST_COMPARE(next(a, c), b);
		// Jumping on from the place reached: a -> b -> c -> a.
		TEST_COMPARE(next(b, 0), c);
		TEST_COMPARE(next(c, 0), a);
		// A previous that is no partner counts as none; a pair goes back and forth.
		TEST_COMPARE(next(c, f.y), a);
		TEST_COMPARE(next(f.x1, 0), f.x2);
		TEST_COMPARE(next(f.x2, 0), f.x1);
		TEST_COMPARE(next(f.x2, f.x1), f.x1);
		// Unpaired, or no page reference: nothing.
		TEST_ASSERT(references->nextPageReference(f.y) == nullptr);
		TEST_ASSERT(references->nextPageReference(f.coil) == nullptr);
		TEST_COMPARE(next(b, 0) == c ? references->nextPageReference(b)->place.sheet : Id(0), f.sheet2);
	}

	TEST_FUNCTION(cacheInvalidation)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CrossReferenceTestHelpers;

		Fixture f = fixture();
		const std::shared_ptr<const CrossReferences> first = crossReferences(f.project, f.root);
		TEST_ASSERT(crossReferences(f.project, f.root) == first);	// unchanged: the cached object

		// Moving the NC contact to column 2 of sheet 2 renews the block's stamp: computed again.
		rootOf(f).instance(f.nc)->position = QPoint(30, 40);
		const std::shared_ptr<const CrossReferences> moved = crossReferences(f.project, f.root);
		TEST_ASSERT(moved != first);
		TEST_COMPARE(moved->device(f.k1)->mirror().back(), QString("2.2 21-22"));
		TEST_COMPARE(first->device(f.k1)->mirror().back(), QString("2.7 21-22"));	// the old result is untouched

		// A format change of a sheet moves its zones.
		rootOf(f).sheet(f.sheet2)->format = QStringLiteral("A4-portrait");
		const std::shared_ptr<const CrossReferences> portrait = crossReferences(f.project, f.root);
		TEST_ASSERT(portrait != moved);
		// A4 portrait at 2.5 mm: frame from x = 4, 76 grid wide, columns 7.6 wide: x = 30 is column 4.
		TEST_COMPARE(portrait->device(f.k1)->mirror().back(), QString("2.4 21-22"));

		// The grid pitch scales the paper: at 5 mm the A4 frame is 38 grid wide from x = 2 (columns 3.8), so x = 30 is
		// column 8.
		f.project.settings.gridMm = 5.0;
		const std::shared_ptr<const CrossReferences> coarse = crossReferences(f.project, f.root);
		TEST_ASSERT(coarse != portrait);
		TEST_COMPARE(coarse->device(f.k1)->mirror().back(), QString("2.8 21-22"));

		// Binding a contact to another device moves its rows there.
		const Id k2 = rootOf(f).addDevice(QStringLiteral("K2"));
		TEST_ASSERT(rootOf(f).setDevice(f.no, k2));
		const std::shared_ptr<const CrossReferences> rebound = crossReferences(f.project, f.root);
		TEST_COMPARE(rebound->device(f.k1)->mirror().size(), qsizetype(4));
		TEST_ASSERT(rebound->device(k2) && rebound->device(k2)->drivers.empty());
		TEST_COMPARE(rebound->deviceOfInstance(f.no)->device, k2);
		TEST_ASSERT(crossReferences(f.project, f.root) == rebound);
	}

	TEST_FUNCTION(noneSheets)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryTestHelpers;

		// The split star-delta example (TST_labelCompile): Power and Control without paper; 16-grid columns from x = 0.
		const Project split = LabelCompileTestHelpers::starDeltaSplit(loadOrEmpty(kLibraryPath));
		const std::shared_ptr<const CrossReferences> references = crossReferences(split, split.root);
		const Definition& root = *split.definition(split.root);
		auto deviceTagged = [&](const char* tag) -> const DeviceCrossReference* {
			for (const Device& device : root.devices())
				if (device.tag == QLatin1String(tag))
					return references->device(device.id());
			return nullptr;
		};
		const DeviceCrossReference* k1 = deviceTagged("K1");
		TEST_ASSERT(k1);
		// Coil at (34, 46) on Control (sheet 2): column 3. Main contacts at (10, 20) on Power: column 1; NO at (38, 28).
		TEST_COMPARE(k1->driverLocation(), QString("2.3"));
		TEST_COMPARE(k1->mirror(), QStringList({ "1.1 1-2", "1.1 3-4", "1.1 5-6", "2.3 13-14" }));
		TEST_ASSERT(k1->contacts.front().place.zone.inside);
		// The on-delay timer numbers its contacts NC 5-6, NO 7-8: NC at (50, 35), NO at (58, 35), both column 4.
		const DeviceCrossReference* t1 = deviceTagged("T1");
		TEST_ASSERT(t1);
		TEST_COMPARE(t1->mirror(), QStringList({ "2.4 27-28", "2.4 15-16" }));
		// Pushbuttons drive their own device: a driver, no contact rows. Operated by hand only: numbered in order (T-216).
		const DeviceCrossReference* s1 = deviceTagged("S1");
		TEST_ASSERT(s1 && s1->drivers.size() == 1 && s1->contacts.empty());
		TEST_COMPARE(s1->drivers.front().terminals, QString("1-2"));
		// Lamps, motors and supplies have none.
		TEST_ASSERT(!deviceTagged("M1") && !deviceTagged("G1") && !deviceTagged("X1"));
		// The page reference "+24V": (28, 20) on Power is 1.2, (34, 20) on Control is 2.3; the net label "0V" is none.
		TEST_COMPARE(references->pageReferences.size(), std::size_t(2));
		TEST_COMPARE(references->pageReferences[0].place.location, QString("1.2"));
		TEST_COMPARE(references->pageReferences[1].place.location, QString("2.3"));
		TEST_ASSERT((references->pageReferences[0].partners == std::vector<Id>({ references->pageReferences[1].label })));

		// Not a block: empty.
		TEST_ASSERT(crossReferences(split, stableId("coil"))->devices.empty());
	}

	TEST_FUNCTION(queryCommand)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CrossReferenceTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString path = dir.filePath("xref.csim");
		Diagnostic error;
		TEST_ASSERT(saveProject(path, fixture().project, error, false));
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", path } }).ok);

		const CommandResult result = session.run(QStringLiteral("query.crossReferences"));
		TEST_ASSERT(result.ok);
		const QVariantMap data = result.data.toMap();
		const QVariantList devices = data.value("devices").toList();
		TEST_COMPARE(devices.size(), qsizetype(1));
		const QVariantMap k1 = devices.front().toMap();
		TEST_COMPARE(k1.value("tag").toString(), QString("K1"));
		TEST_COMPARE(k1.value("designation").toString(), QString("-K1"));
		TEST_COMPARE(k1.value("driverLocation").toString(), QString("1.2"));	// T-218: was 1.1, as contactMirrorRows
		TEST_COMPARE(k1.value("mirror").toStringList(), QStringList({ "1.3 1-2", "1.3 3-4", "1.3 5-6", "1.5 13-14", "2.7 21-22" }));
		const QVariantMap nc = k1.value("contacts").toList().back().toMap();
		TEST_COMPARE(nc.value("kind").toString(), QString("NC"));
		TEST_COMPARE(nc.value("location").toString(), QString("2.7"));
		TEST_COMPARE(nc.value("terminals").toString(), QString("21-22"));
		TEST_COMPARE(nc.value("text").toString(), QString("2.7 21-22"));
		TEST_COMPARE(k1.value("drivers").toList().front().toMap().value("terminals").toString(), QString("A1-A2"));
		const QVariantList pageReferences = data.value("pageReferences").toList();
		TEST_COMPARE(pageReferences.size(), qsizetype(3));
		const QVariantList partners = pageReferences.front().toMap().value("partners").toList();
		TEST_COMPARE(partners.size(), qsizetype(1));
		TEST_COMPARE(partners.front().toMap().value("location").toString(), QString("2.1"));

		// An edit through the session shows at once: the NO contact moved one column to the right (x 78 -> 94).
		session.setSelection({ fixture().no });
		TEST_ASSERT(session.run(QStringLiteral("edit.move"), { { "dx", 16 }, { "dy", 0 } }).ok);
		const QVariantMap after = session.run(QStringLiteral("query.crossReferences")).data.toMap().value("devices").toList().front().toMap();
		TEST_ASSERT(after.value("mirror").toStringList().contains("1.6 13-14"));
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("query.crossReferences")).data.toMap().value("devices").toList().front().toMap().value("mirror").toStringList().contains("1.5 13-14"));

		// By name; a definition that is no block is refused.
		TEST_ASSERT(session.run(QStringLiteral("query.crossReferences"), { { "definition", "Cross-references" } }).ok);
		const CommandResult refused = session.run(QStringLiteral("query.crossReferences"), { { "definition", "Lamp" } });
		TEST_ASSERT(!refused.ok && refused.diagnostics.front().code == "command.badArgument");
	}
};

TEST_INSTANTIATE(TST_crossReferences);
