// @file TST_fullErc.h
// @brief Tests of the full ERC (T-108): one test per new code (terminal collision, too many contacts, coil without
// contacts, unused device, unconnected label, single net label, unpaired page reference, named nets joined, outside
// the frame, a Device action source without a linked device), the settings.erc severity overrides (off drops, an ERC
// error never blocks) and erc.run {scope}: the project scope lists a finding of a block placed twice and nested once. Every device gets an explicit tag, so no test
// depends on the library's tag letters.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockCompile.h"
#include "tests/TST_compile.h"
#include "tests/TST_library.h"
#include "tests/TST_model.h"

namespace FullErcTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	// The findings with `code`.
	inline std::vector<Diagnostic> withCode(const std::vector<Diagnostic>& diagnostics, const char* code)
	{
		std::vector<Diagnostic> found;
		for (const Diagnostic& diagnostic : diagnostics)
			if (diagnostic.code == QLatin1String(code))
				found.push_back(diagnostic);
		return found;
	}

	// The supply G1 at (2, 10) feeding the aux contact K1 at (8, 10) and K1's coil at (14, 10): no finding at all.
	inline Project relay(const Project& library)
	{
		return buildCircuit(library, { { "supply", 2, 10, "G1" }, { "no", 8, 10, "K1" }, { "coil", 14, 10, "K1" } }, { { 2, 8, 14, 8 }, { 2, 12, 14, 12 } });
	}

	inline Definition& rootOf(Project& project)
	{
		return *project.definition(project.root);
	}

	inline Id deviceTagged(const Definition& block, const char* tag)
	{
		for (const Device& device : block.devices())
			if (device.tag == QLatin1String(tag))
				return device.id();
		return 0;
	}

	// The instance of `type` bound to the device `tag`; 0 when none.
	inline Id instanceOf(const Definition& block, const char* type, const char* tag)
	{
		const Id device = deviceTagged(block, tag);
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.definition == stableId(type) && instance.device() == device)
					return instance.id();
		return 0;
	}

	inline Label label(const char* name, int x, int y, Label::Kind kind)
	{
		Label made;
		made.name = QString::fromLatin1(name);
		made.kind = kind;
		made.position = QPoint(x, y);
		return made;
	}

	inline QStringList argumentsOf(const std::vector<Diagnostic>& found)
	{
		return found.empty() ? QStringList{ QStringLiteral("<none>") } : found.front().arguments;
	}
}

class TST_fullErc : public UnitTest::Test
{
	TEST_CLASS(TST_fullErc)
public:
	TST_fullErc()
		: Test("TST_fullErc")
	{
		ADD_TEST(TST_fullErc::relayIsClean);
		ADD_TEST(TST_fullErc::terminalCollision);
		ADD_TEST(TST_fullErc::tooManyContacts);
		ADD_TEST(TST_fullErc::coilWithoutContacts);
		ADD_TEST(TST_fullErc::deviceSourceNotLinked);
		ADD_TEST(TST_fullErc::unusedDevice);
		ADD_TEST(TST_fullErc::unconnectedLabel);
		ADD_TEST(TST_fullErc::singleNetLabel);
		ADD_TEST(TST_fullErc::unpairedPageReference);
		ADD_TEST(TST_fullErc::namedNetsJoined);
		ADD_TEST(TST_fullErc::outsideFrame);
		ADD_TEST(TST_fullErc::severityOverrides);
		ADD_TEST(TST_fullErc::projectScopeListsNestedOnce);
	}

private:
	// The fixture the other tests change: a coil with its contact on a supply has no finding.
	TEST_FUNCTION(relayIsClean)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		const Project project = relay(loadOrEmpty(kLibraryPath));
		const CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.model && result.diagnostics.empty(), CompileTestHelpers::codes(result));
	}

	// Two pins of K1 with the manual designation A1 (the contact overridden to the coil's A1): an error at the device,
	// the coil and the contact, which does not block.
	TEST_FUNCTION(terminalCollision)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		Project project = relay(library);
		Definition& root = rootOf(project);
		const Id contact = instanceOf(root, "no", "K1");
		const Id coil = instanceOf(root, "coil", "K1");
		TEST_ASSERT(contact != 0 && coil != 0);
		const std::vector<PinDecl> pins = pinsOf(project, *project.definition(stableId("no")));
		TEST_ASSERT(!pins.empty());
		root.instance(contact)->restoreTerminalOverrides({ { pins.front().id(), QStringLiteral("A1") } });

		const CompileResult result = compile(project, project.root);
		const std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.terminalCollision");
		TEST_ASSERT(result.model != nullptr);
		TEST_ASSERT_M(found.size() == 1 && result.diagnostics.size() == 1, CompileTestHelpers::codes(result));
		if (found.size() != 1)
			return;
		TEST_ASSERT(found.front().severity == Diagnostic::Severity::Error && found.front().source == Diagnostic::Source::Erc);
		TEST_COMPARE(found.front().arguments, (QStringList{ "K1", "A1" }));
		TEST_COMPARE(found.front().locations.size(), std::size_t(3));
		TEST_COMPARE(found.front().locations[0].element, deviceTagged(root, "K1"));
		TEST_ASSERT(found.front().locations[1].element == std::min(contact, coil) && found.front().locations[2].element == std::max(contact, coil));
	}

	// K1's article offers 1 NO and 2 main contacts; two NO contacts and a 3-pole main contact are placed.
	TEST_FUNCTION(tooManyContacts)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		Project project = buildCircuit(library,
			{ { "supply", 2, 10, "G1" }, { "no", 8, 10, "K1" }, { "coil", 14, 10, "K1" }, { "no", 20, 10, "K1" }, { "main3", 40, 40, "K1" } },
			{ { 2, 8, 20, 8 }, { 2, 12, 20, 12 } });
		Definition& root = rootOf(project);
		Device* device = root.device(deviceTagged(root, "K1"));
		TEST_ASSERT(device != nullptr);
		if (!device)
			return;
		const CompileResult unstated = compile(project, project.root);
		TEST_COMPARE(withCode(unstated.diagnostics, "erc.tooManyContacts").size(), std::size_t(0));	// no article: nothing stated

		device->article.contacts.no = 1;
		device->article.contacts.main = 2;
		CompileResult result = compile(project, project.root);
		std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.tooManyContacts");
		TEST_ASSERT_M(found.size() == 2, CompileTestHelpers::codes(result));
		if (found.size() != 2)
			return;
		TEST_ASSERT(found[0].severity == Diagnostic::Severity::Warning && found[0].locations.size() == 1 && found[0].locations[0].element == device->id());
		TEST_COMPARE(found[0].arguments, (QStringList{ "K1", "no", "2", "1" }));
		TEST_COMPARE(found[1].arguments, (QStringList{ "K1", "main", "3", "2" }));

		device->article.contacts.no = 2;
		device->article.contacts.main = 3;
		device->article.contacts.nc = 1;	// none placed: fewer is fine
		result = compile(project, project.root);
		TEST_COMPARE(withCode(result.diagnostics, "erc.tooManyContacts").size(), std::size_t(0));
	}

	// A coil with no contact bound to its device: info at the device and the coil. A contact bound to it clears it.
	TEST_FUNCTION(coilWithoutContacts)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project project = buildCircuit(library, { { "supply", 2, 10, "G1" }, { "coil", 14, 10, "K5" } }, { { 2, 8, 14, 8 }, { 2, 12, 14, 12 } });
		const CompileResult result = compile(project, project.root);
		const std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.coilWithoutContacts");
		TEST_ASSERT_M(found.size() == 1 && result.diagnostics.size() == 1, CompileTestHelpers::codes(result));
		if (found.size() != 1)
			return;
		const Definition& root = *project.definition(project.root);
		TEST_ASSERT(found.front().severity == Diagnostic::Severity::Info);
		TEST_COMPARE(found.front().arguments, QStringList{ "K5" });
		TEST_COMPARE(found.front().locations.size(), std::size_t(2));
		TEST_COMPARE(found.front().locations[1].element, instanceOf(root, "coil", "K5"));

		const Project withContact = relay(library);
		TEST_COMPARE(withCode(compile(withContact, withContact.root).diagnostics, "erc.coilWithoutContacts").size(), std::size_t(0));
	}

	// T-215: an editable action with a Device source on a part linked to no device: a warning at the instance. The
	// same source on a linked contact is fine; an unlinked contact's required "switch" keeps its own error only.
	TEST_FUNCTION(deviceSourceNotLinked)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		ActionSource device;
		device.kind = ActionSource::Kind::Device;

		// Linked: K1's contact following K1 by its operate action too gives no finding.
		Project linked = relay(library);
		const Id contact = instanceOf(rootOf(linked), "no", "K1");
		TEST_ASSERT(contact != 0);
		if (contact == 0)
			return;
		rootOf(linked).instance(contact)->actions[Keys::kSwitchManual] = ActionBinding{ device };
		const CompileResult clean = compile(linked, linked.root);
		TEST_ASSERT_M(clean.model && clean.diagnostics.empty(), CompileTestHelpers::codes(clean));

		// Unlinked: an untagged contact. Without the Device source only the required action's error.
		Project unlinked = buildCircuit(library, { { "supply", 2, 10, "G1" }, { "no", 8, 10, "" } }, { { 2, 8, 8, 8 }, { 2, 12, 8, 12 } });
		CompileResult result = compile(unlinked, unlinked.root);
		TEST_ASSERT_M(withCode(result.diagnostics, "erc.requiredActionWithoutSource").size() == 1 && result.diagnostics.size() == 1,
					  CompileTestHelpers::codes(result));
		const Instance& loose = rootOf(unlinked).sheets().front().instances()[1];
		const Id looseId = loose.id();
		TEST_ASSERT(loose.device() == 0);
		rootOf(unlinked).instance(looseId)->actions[Keys::kSwitchManual] = ActionBinding{ device };
		result = compile(unlinked, unlinked.root);
		const std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.deviceSourceNotLinked");
		TEST_ASSERT_M(result.model && found.size() == 1 && result.diagnostics.size() == 2, CompileTestHelpers::codes(result));
		if (found.size() != 1)
			return;
		TEST_ASSERT(found.front().source == Diagnostic::Source::Erc && found.front().severity == Diagnostic::Severity::Warning);
		TEST_COMPARE(found.front().arguments, QStringList{ Keys::kSwitchManual });
		TEST_ASSERT(found.front().locations.size() == 1 && found.front().locations[0].element == looseId);

		// The severity setting applies: off drops it.
		unlinked.settings.erc[QStringLiteral("erc.deviceSourceNotLinked")] = ErcSeverity::Off;
		TEST_COMPARE(withCode(compile(unlinked, unlinked.root).diagnostics, "erc.deviceSourceNotLinked").size(), std::size_t(0));
	}

	// A device no instance is bound to: info at the device.
	TEST_FUNCTION(unusedDevice)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		Project project = relay(loadOrEmpty(kLibraryPath));
		const Id spare = rootOf(project).addDevice(QStringLiteral("F3"));
		const CompileResult result = compile(project, project.root);
		const std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.unusedDevice");
		TEST_ASSERT_M(found.size() == 1 && result.diagnostics.size() == 1, CompileTestHelpers::codes(result));
		if (found.size() != 1)
			return;
		TEST_ASSERT(found.front().severity == Diagnostic::Severity::Info);
		TEST_COMPARE(found.front().arguments, QStringList{ "F3" });
		TEST_ASSERT(found.front().locations.size() == 1 && found.front().locations[0].element == spare);
	}

	// A label with no pin and no wire at its point; one inside a wire segment or on a pin is connected. Another
	// label on the same point does not connect it.
	TEST_FUNCTION(unconnectedLabel)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		Project project = relay(loadOrEmpty(kLibraryPath));
		Definition& root = rootOf(project);
		const Id sheet = root.sheets().front().id();
		root.addLabel(sheet, label("L+", 5, 8, Label::Kind::Potential));		// inside the top wire
		root.addLabel(sheet, label("M", 14, 12, Label::Kind::Potential));		// on the coil's pin and the wire's end
		const Id alone = root.addLabel(sheet, label("SPARE", 30, 30, Label::Kind::Potential));
		root.addLabel(sheet, label("SPARE2", 30, 30, Label::Kind::Potential));
		const CompileResult result = compile(project, project.root);
		const std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.unconnectedLabel");
		TEST_ASSERT_M(found.size() == 2, CompileTestHelpers::codes(result));
		if (found.size() != 2)
			return;
		TEST_ASSERT(found[0].severity == Diagnostic::Severity::Warning);
		TEST_COMPARE(found[0].arguments, QStringList{ "SPARE" });
		TEST_ASSERT(found[0].locations.size() == 1 && found[0].locations[0].element == alone);
		TEST_COMPARE(found[1].arguments, QStringList{ "SPARE2" });
		TEST_ASSERT(result.model != nullptr);
	}

	// A net label whose name no other label of the block has: info. A second one of the name, on another sheet,
	// pairs it; so does a potential of the name (one name space).
	TEST_FUNCTION(singleNetLabel)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		Project project = relay(loadOrEmpty(kLibraryPath));
		Definition& root = rootOf(project);
		const Id sheet = root.sheets().front().id();
		const Id first = root.addLabel(sheet, label("FEED", 5, 8, Label::Kind::Net));
		CompileResult result = compile(project, project.root);
		std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.singleNetLabel");
		TEST_ASSERT_M(found.size() == 1 && result.diagnostics.size() == 1, CompileTestHelpers::codes(result));
		if (found.size() != 1)
			return;
		TEST_ASSERT(found.front().severity == Diagnostic::Severity::Info && found.front().locations.size() == 1 && found.front().locations[0].element == first);
		TEST_COMPARE(found.front().arguments, QStringList{ "FEED" });

		const Id other = root.addSheet(QStringLiteral("Other"));
		root.addInstance(other, ModelTestHelpers::instanceOf(stableId("lamp"), 8, 10));
		root.addLabel(other, label("FEED", 8, 8, Label::Kind::Net));
		root.addLabel(other, label(" FEED ", 8, 12, Label::Kind::Potential));	// trimmed: the same name
		result = compile(project, project.root);
		TEST_COMPARE(withCode(result.diagnostics, "erc.singleNetLabel").size(), std::size_t(0));
	}

	// A page reference needs a same-name page reference in the block (D-045 Q9); a net label of the name is no partner.
	TEST_FUNCTION(unpairedPageReference)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		Project project = relay(loadOrEmpty(kLibraryPath));
		Definition& root = rootOf(project);
		const Id sheet = root.sheets().front().id();
		const Id reference = root.addLabel(sheet, label("+24V", 5, 8, Label::Kind::PageReference));
		root.addLabel(sheet, label("+24V", 8, 8, Label::Kind::Net));
		CompileResult result = compile(project, project.root);
		std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.unpairedPageReference");
		TEST_ASSERT_M(found.size() == 1, CompileTestHelpers::codes(result));
		if (found.size() != 1)
			return;
		TEST_ASSERT(found.front().severity == Diagnostic::Severity::Warning && found.front().locations.size() == 1
					&& found.front().locations[0].element == reference);
		TEST_COMPARE(found.front().arguments, QStringList{ "+24V" });

		const Id other = root.addSheet(QStringLiteral("Control"));
		root.addInstance(other, ModelTestHelpers::instanceOf(stableId("lamp"), 8, 10));
		root.addLabel(other, label("+24V", 8, 8, Label::Kind::PageReference));
		result = compile(project, project.root);
		TEST_ASSERT_M(withCode(result.diagnostics, "erc.unpairedPageReference").empty(), CompileTestHelpers::codes(result));
	}

	// Two names on one net: once per net, at the first label of each name. Same-name labels on one net are fine.
	TEST_FUNCTION(namedNetsJoined)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		Project project = relay(loadOrEmpty(kLibraryPath));
		Definition& root = rootOf(project);
		const Id sheet = root.sheets().front().id();
		root.addLabel(sheet, label("0V", 4, 12, Label::Kind::Potential));
		root.addLabel(sheet, label("0V", 10, 12, Label::Kind::Potential));
		CompileResult result = compile(project, project.root);
		TEST_ASSERT_M(result.diagnostics.empty(), CompileTestHelpers::codes(result));

		const Id gnd = root.addLabel(sheet, label("GND", 6, 12, Label::Kind::Potential));
		root.addLabel(sheet, label("GND", 12, 12, Label::Kind::Potential));
		root.addLabel(sheet, label("24V", 6, 8, Label::Kind::Potential));	// the other net: one name
		result = compile(project, project.root);
		const std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.namedNetsJoined");
		TEST_ASSERT_M(found.size() == 1 && result.diagnostics.size() == 1, CompileTestHelpers::codes(result));
		if (found.size() != 1)
			return;
		TEST_ASSERT(found.front().severity == Diagnostic::Severity::Warning);
		TEST_COMPARE(found.front().arguments, (QStringList{ "0V", "GND" }));
		TEST_ASSERT(found.front().locations.size() == 2 && found.front().locations[1].element == gnd);
	}

	// On an A3-landscape sheet (frame (4, 4) to (164, 114.8) at 2.5 mm) the part at (200, 40) and a wire reaching
	// x = 170 lie outside; a `none` sheet has no frame.
	TEST_FUNCTION(outsideFrame)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		Project project = buildCircuit(library, { { "lamp", 40, 40, "H1" }, { "lamp", 200, 40, "H2" } }, { { 40, 38, 40, 30 }, { 40, 42, 40, 50 }, { 160, 60, 170, 60 } });
		Definition& root = rootOf(project);
		Sheet* sheet = root.sheet(root.sheets().front().id());
		TEST_ASSERT(sheet != nullptr);
		if (!sheet)
			return;
		CompileResult result = compile(project, project.root);
		TEST_COMPARE(withCode(result.diagnostics, "erc.outsideFrame").size(), std::size_t(0));

		sheet->format = QStringLiteral("A3-landscape");
		result = compile(project, project.root);
		const std::vector<Diagnostic> found = withCode(result.diagnostics, "erc.outsideFrame");
		TEST_ASSERT_M(found.size() == 2, CompileTestHelpers::codes(result));
		if (found.size() != 2)
			return;
		TEST_ASSERT(found[0].severity == Diagnostic::Severity::Warning);
		TEST_COMPARE(found[0].locations[0].element, instanceOf(root, "lamp", "H2"));
		TEST_COMPARE(found[0].arguments, (QStringList{ "Main", "200", "40" }));
		TEST_COMPARE(found[1].arguments, (QStringList{ "Main", "170", "60" }));
	}

	// settings.erc: a code's severity changes, `off` drops it, through compile() and erc.run alike; an ERC error never
	// blocks the start (D1).
	TEST_FUNCTION(severityOverrides)
	{
		TEST_START;
		using namespace FullErcTestHelpers;

		Project project = relay(loadOrEmpty(kLibraryPath));
		rootOf(project).addDevice(QStringLiteral("F3"));
		project.settings.erc[QStringLiteral("erc.unusedDevice")] = ErcSeverity::Error;
		CompileResult result = compile(project, project.root);
		TEST_ASSERT(result.model != nullptr);
		TEST_ASSERT(result.diagnostics.size() == 1 && result.diagnostics.front().severity == Diagnostic::Severity::Error);

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		context.project = project;
		context.block = project.root;
		context.sheet = project.definition(project.root)->sheets().front().id();
		TEST_COMPARE(registry.run(QStringLiteral("erc.run"), context).data.toStringList(), QStringList{ QStringLiteral("error erc.unusedDevice (F3) at #%1").arg(deviceTagged(rootOf(project), "F3")) });
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);

		context.project.settings.erc[QStringLiteral("erc.unusedDevice")] = ErcSeverity::Warning;
		const CommandResult warned = registry.run(QStringLiteral("erc.run"), context);
		TEST_ASSERT(warned.diagnostics.size() == 1 && warned.diagnostics.front().severity == Diagnostic::Severity::Warning);

		context.project.settings.erc[QStringLiteral("erc.unusedDevice")] = ErcSeverity::Off;
		TEST_ASSERT(registry.run(QStringLiteral("erc.run"), context).diagnostics.empty());
		project.settings.erc[QStringLiteral("erc.unusedDevice")] = ErcSeverity::Off;
		TEST_ASSERT(compile(project, project.root).diagnostics.empty());

		// Compile errors keep their severity: an override names ERC codes only.
		std::vector<Diagnostic> mixed(2);
		mixed[0].source = Diagnostic::Source::Compile;
		mixed[0].code = QStringLiteral("compile.busMismatch");
		mixed[1].source = Diagnostic::Source::Erc;
		mixed[1].code = QStringLiteral("erc.unusedDevice");
		ProjectSettings settings;
		settings.erc[QStringLiteral("compile.busMismatch")] = ErcSeverity::Off;
		settings.erc[QStringLiteral("erc.unusedDevice")] = ErcSeverity::Info;
		applyErcSettings(settings, mixed);
		TEST_ASSERT(mixed.size() == 2 && mixed[0].severity == Diagnostic::Severity::Error && mixed[1].severity == Diagnostic::Severity::Info);
		TEST_COMPARE(firstFailure(registry.run(QStringLiteral("erc.run"), context, { { "scope", "everything" } })), QStringLiteral("command.badArgument"));
	}

	// Light (with a spare device F3) is placed twice in the root, as A1 and A2: the project scope lists F3 once, from
	// any current block; the block scope checks only the current block and what it places.
	TEST_FUNCTION(projectScopeListsNestedOnce)
	{
		TEST_START;
		using namespace FullErcTestHelpers;
		using namespace BlockCompileTestHelpers;

		TwoLights f = twoLights();
		f.project.definition(f.light.id)->addDevice(QStringLiteral("F3"));
		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		context.project = f.project;
		context.block = f.light.id;
		context.sheet = f.light.sheet;

		const auto count = [&](const QVariantMap& arguments, const char* code) {
			return withCode(registry.run(QStringLiteral("erc.run"), context, arguments).diagnostics, code).size();
		};
		const QVariantMap project = { { "scope", "project" } };
		TEST_COMPARE(count(project, "erc.unusedDevice"), std::size_t(1));
		TEST_COMPARE(count(project, "erc.unconnectedPin"), std::size_t(2));	// A2's open pins P and N, at the root
		TEST_COMPARE(count({}, "erc.unusedDevice"), std::size_t(1));
		TEST_COMPARE(count({}, "erc.unconnectedPin"), std::size_t(0));		// Light alone: its ports are open ends
		TEST_COMPARE(count({ { "scope", "block" } }, "erc.unconnectedPin"), std::size_t(0));

		// A wrapper places Light once more, nested: still once.
		const Block outer = addWrapper(context.project, "Outer", f.light, QStringLiteral("A4"));
		Definition* root = context.project.definition(context.project.root);
		place(context.project, *root, f.rootSheet, outer, QPoint(10, 50), QStringLiteral("A3"), true);
		context.block = context.project.root;
		const std::vector<Diagnostic> found = withCode(registry.run(QStringLiteral("erc.run"), context, project).diagnostics, "erc.unusedDevice");
		TEST_COMPARE(found.size(), std::size_t(1));
		if (found.size() == 1)
			TEST_ASSERT(found.front().locations.size() == 1 && found.front().locations[0].definition == f.light.id);
	}

	static QString firstFailure(const CircuitSimulator::CommandResult& result)
	{
		return result.ok || result.diagnostics.empty() ? QString() : result.diagnostics.front().code;
	}
};

TEST_INSTANTIATE(TST_fullErc);
