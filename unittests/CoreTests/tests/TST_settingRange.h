// @file TST_settingRange.h
// @brief Setting-range variants of the motor protection switch and erc.parameterOutOfRange (I-040): the library offers
// the 24 ranges of the 3RV2 size S0 series (0.11-0.16 A to 20-25 A; the base mps3 is 1.8-2.5 A at revision 3, the
// others are variants with variantOf), each with Ir tunable, the magnetic trip at 13 x Ir and the base's pins;
// edit.setSettingRange swaps an instance to another range (embedded from the library, Ir limited to the new range,
// undoable) and refuses a maximum without a member and parts without variants; the ERC reports a literal value outside
// the declared range (the old stardelta-doc state: 21.5 A on 1.6-2.5 A) and nothing for a value inside it, and its
// severity follows the project settings; every shipped example is free of the finding; sim.setParameter takes 20 A on
// Q0 of stardelta-doc (17-22 A) and refuses 23 A. The thermal overload relay (I-049) has the 28 ranges of the 3RU2
// series (S00 below 1.8 A, S0 from 1.8-2.5 A to 34-40 A; the base olr3 is 1.1-1.6 A at revision 3 and keeps its default
// 1.27 A): the same command switches it, limits Ir, undoes, and the relay trips at the setting of its new range.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_blockFromSelection.h"
#include "tests/TST_commands.h"
#include "tests/TST_library.h"
#include "tests/TST_protection.h"
#include <QTemporaryDir>

namespace SettingRangeTestHelpers
{
	using namespace CircuitSimulator;
	using namespace LibraryTestHelpers;

	struct Range
	{
		double minimum;
		double maximum;
		const char* type;	// stableId name; the base is "mps3"
	};
	// The setting ranges of the 3RV2 size S0 series.
	const Range kRanges[] = { { 0.11, 0.16, "mps3_0.11_0.16" }, { 0.14, 0.2, "mps3_0.14_0.2" }, { 0.18, 0.25, "mps3_0.18_0.25" },
							  { 0.22, 0.32, "mps3_0.22_0.32" }, { 0.28, 0.4, "mps3_0.28_0.4" }, { 0.35, 0.5, "mps3_0.35_0.5" },
							  { 0.45, 0.63, "mps3_0.45_0.63" }, { 0.55, 0.8, "mps3_0.55_0.8" }, { 0.7, 1, "mps3_0.7_1" },
							  { 0.9, 1.25, "mps3_0.9_1.25" }, { 1.1, 1.6, "mps3_1.1_1.6" }, { 1.4, 2, "mps3_1.4_2" }, { 1.8, 2.5, "mps3" },
							  { 2.2, 3.2, "mps3_2.2_3.2" }, { 2.8, 4, "mps3_2.8_4" }, { 3.5, 5, "mps3_3.5_5" }, { 4.5, 6.3, "mps3_4.5_6.3" },
							  { 5.5, 8, "mps3_5.5_8" }, { 7, 10, "mps3_7_10" }, { 9, 12.5, "mps3_9_12.5" }, { 11, 16, "mps3_11_16" },
							  { 14, 20, "mps3_14_20" }, { 17, 22, "mps3_17_22" }, { 20, 25, "mps3_20_25" } };

	// The setting ranges of the thermal overload relay: 3RU2 size S00 (3RU2116) below 1.8 A, size S0 (3RU2126) from
	// 1.8-2.5 A to 34-40 A (Siemens Industrial Control Catalog 2021, 3/10).
	const Range kOverloadRanges[] = { { 0.11, 0.16, "olr3_0.11_0.16" }, { 0.14, 0.2, "olr3_0.14_0.2" }, { 0.18, 0.25, "olr3_0.18_0.25" },
									  { 0.22, 0.32, "olr3_0.22_0.32" }, { 0.28, 0.4, "olr3_0.28_0.4" }, { 0.35, 0.5, "olr3_0.35_0.5" },
									  { 0.45, 0.63, "olr3_0.45_0.63" }, { 0.55, 0.8, "olr3_0.55_0.8" }, { 0.7, 1, "olr3_0.7_1" },
									  { 0.9, 1.25, "olr3_0.9_1.25" }, { 1.1, 1.6, "olr3" }, { 1.4, 2, "olr3_1.4_2" }, { 1.8, 2.5, "olr3_1.8_2.5" },
									  { 2.2, 3.2, "olr3_2.2_3.2" }, { 2.8, 4, "olr3_2.8_4" }, { 3.5, 5, "olr3_3.5_5" }, { 4.5, 6.3, "olr3_4.5_6.3" },
									  { 5.5, 8, "olr3_5.5_8" }, { 7, 10, "olr3_7_10" }, { 9, 12.5, "olr3_9_12.5" }, { 11, 16, "olr3_11_16" },
									  { 14, 20, "olr3_14_20" }, { 17, 22, "olr3_17_22" }, { 20, 25, "olr3_20_25" }, { 23, 28, "olr3_23_28" },
									  { 27, 32, "olr3_27_32" }, { 30, 36, "olr3_30_36" }, { 34, 40, "olr3_34_40" } };

	// Mains 3~ X1 at (0,10), the thermal overload relay F1 (olr3) at (10,14) with Ir `setting` A in its main circuit, and
	// the motor M1 at (12,20) (motor3: 2.2 A at 400 V, load 1); the relay's main circuit always conducts.
	inline Project overloadCircuit(const Project& library, double setting)
	{
		return buildCircuit(library,
			{ { "grid3", 0, 10, "X1" }, { "olr3", 10, 14, "F1", { { Keys::kCurrentSetting, setting } } }, { "motor3", 12, 20, "M1" } },
			{ { 2, 6, 10, 6 }, { 10, 6, 10, 12 }, { 2, 8, 12, 8 }, { 12, 8, 12, 12 }, { 2, 10, 14, 10 }, { 14, 10, 14, 12 },
			  { 10, 16, 10, 18 }, { 12, 16, 12, 18 }, { 14, 16, 14, 18 } });
	}

	inline const ParameterDecl* setting(const Definition& part)
	{
		return part.parameter(Keys::kCurrentSetting);
	}

	inline double defaultOf(const ParameterDecl* decl)
	{
		const double* value = decl ? std::get_if<double>(&decl->defaultValue) : nullptr;
		return value ? *value : -1;
	}

	// The findings of erc.run over the project with `code`.
	inline std::vector<Diagnostic> findings(ProjectSession& session, const QString& code)
	{
		std::vector<Diagnostic> found;
		for (const Diagnostic& diagnostic : session.run(QStringLiteral("erc.run"), { { "scope", "project" } }).diagnostics)
			if (diagnostic.code == code)
				found.push_back(diagnostic);
		return found;
	}

	inline const Definition* partTagged(const ProjectSession& session, const QString& tag)
	{
		const Project& project = session.context().project;
		for (const auto& [id, block] : project.definitions())
		{
			CS_UNUSED(id);
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					if (const Device* device = block.device(instance.device()); device && device->tag == tag)
						return project.definition(instance.definition);
		}
		return nullptr;
	}

	inline std::optional<ParameterValue> valueOf(const ProjectSession& session, const QString& tag, const QString& key)
	{
		const Project& project = session.context().project;
		for (const auto& [id, block] : project.definitions())
		{
			CS_UNUSED(id);
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					if (const Device* device = block.device(instance.device()); device && device->tag == tag)
					{
						const auto found = instance.parameters.find(key);
						return found == instance.parameters.end() ? std::nullopt : std::optional<ParameterValue>(found->second);
					}
		}
		return std::nullopt;
	}

	const QString kOutOfRange = QStringLiteral("erc.parameterOutOfRange");
}

class TST_settingRange : public UnitTest::Test
{
	TEST_CLASS(TST_settingRange)
public:
	TST_settingRange()
		: Test("TST_settingRange")
	{
		ADD_TEST(TST_settingRange::libraryVariants);
		ADD_TEST(TST_settingRange::setSettingRange);
		ADD_TEST(TST_settingRange::setSettingRangeRefusals);
		ADD_TEST(TST_settingRange::ercOutOfRange);
		ADD_TEST(TST_settingRange::oldStarDeltaDocReported);
		ADD_TEST(TST_settingRange::examplesInRange);
		ADD_TEST(TST_settingRange::starDeltaDocTunesQ0);
		ADD_TEST(TST_settingRange::overloadRelayVariants);
		ADD_TEST(TST_settingRange::overloadRelaySetRange);
		ADD_TEST(TST_settingRange::overloadRelayTripsAtNewSetting);
	}

private:
	// The family of mps3 has the 24 ranges by maximum; each member is a 3-pole MPS with Ir tunable in its range (the
	// default at the upper end, the base keeps 2.2 A), class 10, magnetic trip 13 x Ir and the base's pins. Parts
	// without a family have no setting-range variants.
	TEST_FUNCTION(libraryVariants)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project empty;
		const std::vector<Project> libraries{ library };
		const Definition* base = library.definition(stableId("mps3"));
		TEST_ASSERT(base != nullptr);
		if (!base)
			return;
		TEST_ASSERT(base->variantOf.isNull());
		TEST_COMPARE(base->revision, 5);	// I-047: data line under the tag; T-224: mirror below left
		TEST_COMPARE(defaultOf(setting(*base)), 2.2);
		const std::vector<SettingRangeVariant> family = settingRangeVariants(empty, libraries, *base);
		TEST_COMPARE(family.size(), std::size_t(24));
		for (std::size_t k = 0; k < family.size() && k < std::size(kRanges); ++k)
		{
			const Range& range = kRanges[k];
			const Definition& member = *family[k].definition;
			TEST_COMPARE(family[k].minimum, range.minimum);
			TEST_COMPARE(family[k].maximum, range.maximum);
			TEST_ASSERT_M(member.id() == stableId(range.type), range.type);
			TEST_ASSERT_M(member.id() == base->id() || member.variantOf == base->id(), range.type);
			TEST_ASSERT_M(member.behaviour == Keys::kProtection && member.drives == base->drives && member.tagLetter == QStringLiteral("Q"), range.type);
			TEST_ASSERT_M(member.pins() == base->pins(), range.type);
			const ParameterDecl* ir = setting(member);
			TEST_ASSERT_M(ir && ir->tunable && *ir->minimum == range.minimum && *ir->maximum == range.maximum, range.type);
			if (member.id() != base->id())
			{
				TEST_COMPARE(defaultOf(ir), range.maximum);
				TEST_ASSERT_M(localized(member.name, QStringLiteral("en")).endsWith(QStringLiteral("A)")), range.type);
			}
			TEST_COMPARE(defaultOf(member.parameter(Keys::kMagneticTrip)), 13.0);
			TEST_COMPARE(defaultOf(member.parameter(Keys::kTripClass)), 10.0);
			TEST_ASSERT_M(contactVariants(empty, libraries, member).empty(), range.type);
			// Every member names the same family.
			TEST_COMPARE(settingRangeVariants(empty, libraries, member).size(), std::size_t(24));
		}
		for (const char* alone : { "mcb3", "pb_no", "motor3", "fuse3" })
		{
			const Definition* part = library.definition(stableId(alone));
			TEST_ASSERT_M(part && settingRangeVariants(empty, libraries, *part).empty(), alone);
		}
	}

	// Q1 of 1.8-2.5 A goes to 17-22 A (embedded from the library; the value 2.2 A is limited to 17 A), to 2.2-3.2 A
	// (limited to 3.2 A) and back by undo; an instance without its own value takes the new default.
	TEST_FUNCTION(setSettingRange)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, ProtectionTestHelpers::mpsCircuit(loadOrEmpty(kLibraryPath), 2.2), dir,
															   QStringLiteral("mps.csim")));
		TEST_ASSERT(!session.context().project.definition(stableId("mps3_17_22")));
		const CommandResult set = session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "Q1" }, { "maximum", 22 } });
		TEST_ASSERT_M(set.ok, set.diagnostics.empty() ? std::string() : set.diagnostics.front().code.toStdString());
		const Definition* part = partTagged(session, "Q1");
		TEST_ASSERT(part && part->id() == stableId("mps3_17_22") && !part->origin.empty());
		TEST_ASSERT(valueOf(session, "Q1", Keys::kCurrentSetting) == std::optional<ParameterValue>(17.0));
		TEST_ASSERT(findings(session, kOutOfRange).empty());

		TEST_ASSERT(session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "Q1" }, { "maximum", 3.2 } }).ok);
		part = partTagged(session, "Q1");
		TEST_ASSERT(part && part->id() == stableId("mps3_2.2_3.2"));
		TEST_ASSERT(valueOf(session, "Q1", Keys::kCurrentSetting) == std::optional<ParameterValue>(3.2));

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		part = partTagged(session, "Q1");
		TEST_ASSERT(part && part->id() == stableId("mps3"));
		TEST_ASSERT(valueOf(session, "Q1", Keys::kCurrentSetting) == std::optional<ParameterValue>(2.2));

		// Without its own value Q1 takes the default of the new range (its upper end).
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "Q1" }, { "key", Keys::kCurrentSetting } }).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "Q1" }, { "maximum", 0.16 } }).ok);
		TEST_ASSERT(!valueOf(session, "Q1", Keys::kCurrentSetting));
		TEST_ASSERT(partTagged(session, "Q1") && partTagged(session, "Q1")->id() == stableId("mps3_0.11_0.16"));
	}

	// A maximum without a member, a part without variants and a bad maximum are refused and change nothing.
	TEST_FUNCTION(setSettingRangeRefusals)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;
		using CommandTestHelpers::firstCode;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, ProtectionTestHelpers::mpsCircuit(loadOrEmpty(kLibraryPath), 2.2), dir,
															   QStringLiteral("mps.csim")));
		const CommandResult missing = session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "Q1" }, { "maximum", 23 } });
		TEST_COMPARE(firstCode(missing), QString("edit.noSettingRange"));
		TEST_ASSERT(!missing.diagnostics.empty() && missing.diagnostics.front().arguments == (QStringList{ "Motor protection switch 3-pole", "23" }));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "M1" }, { "maximum", 22 } })), QString("edit.noSettingRange"));
		TEST_COMPARE(firstCode(session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "Q1" }, { "maximum", -1 } })), QString("command.badArgument"));
		TEST_ASSERT(partTagged(session, "Q1") && partTagged(session, "Q1")->id() == stableId("mps3"));
		TEST_ASSERT(!session.context().project.definition(stableId("mps3_20_25")));
	}

	// 21.5 A on the base (1.8-2.5 A) is reported with key, value and range at Q1; 2.2 A and a formula are not. The
	// project setting turns it into an error or off.
	TEST_FUNCTION(ercOutOfRange)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, ProtectionTestHelpers::mpsCircuit(loadOrEmpty(kLibraryPath), 21.5), dir,
															   QStringLiteral("high.csim")));
		std::vector<Diagnostic> found = findings(session, kOutOfRange);
		TEST_COMPARE(found.size(), std::size_t(1));
		if (found.size() == 1)
		{
			TEST_ASSERT(found.front().severity == Diagnostic::Severity::Warning && found.front().source == Diagnostic::Source::Erc);
			TEST_COMPARE(found.front().arguments, (QStringList{ "Q1", "currentSetting", "21.5", "1.8", "2.5" }));
			TEST_ASSERT(!found.front().locations.empty() && found.front().locations.front().element != 0);
		}
		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"), { { "erc", QVariantList{ QVariantMap{ { "code", kOutOfRange }, { "severity", "error" } } } } }).ok);
		found = findings(session, kOutOfRange);
		TEST_ASSERT(found.size() == 1 && found.front().severity == Diagnostic::Severity::Error);
		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"), { { "erc", QVariantList{ QVariantMap{ { "code", kOutOfRange }, { "severity", "off" } } } } }).ok);
		TEST_ASSERT(findings(session, kOutOfRange).empty());
		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"), { { "erc", QVariantList() } }).ok);

		// Below the minimum, then inside, then a formula: only the first is reported.
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "Q1" }, { "key", Keys::kCurrentSetting }, { "value", 0.5 } }).ok);
		found = findings(session, kOutOfRange);
		TEST_ASSERT(found.size() == 1 && found.front().arguments.value(2) == QStringLiteral("0.5"));
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "Q1" }, { "key", Keys::kCurrentSetting }, { "value", 2.5 } }).ok);
		TEST_ASSERT(findings(session, kOutOfRange).empty());
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "Q1" }, { "key", Keys::kCurrentSetting }, { "value", "=30" } }).ok);
		TEST_ASSERT(findings(session, kOutOfRange).empty());
	}

	// stardelta-doc as it was before I-040: Q0 (Ir 21.5 A) on the base definition with 1.6-2.5 A.
	TEST_FUNCTION(oldStarDeltaDocReported)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;

		Project project = loadOrEmpty(QStringLiteral(":/examples/stardelta-doc.csim"));
		Definition* q0 = project.definition(stableId("mps3_17_22"));
		TEST_ASSERT(q0 != nullptr);
		if (!q0)
			return;
		for (ParameterDecl& decl : q0->parameters)
			if (decl.key == Keys::kCurrentSetting)
			{
				decl.minimum = 1.6;
				decl.maximum = 2.5;
			}
		const std::vector<Diagnostic> found = parameterValueFindings(project, project.root);
		TEST_COMPARE(found.size(), std::size_t(1));
		if (!found.empty())
		{
			TEST_COMPARE(found.front().code, kOutOfRange);
			TEST_COMPARE(found.front().arguments, (QStringList{ "Q0", "currentSetting", "21.5", "1.6", "2.5" }));
		}
	}

	// No shipped example has a parameter value outside its declared range.
	TEST_FUNCTION(examplesInRange)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;

		for (const char* name : { "latch", "nested", "stardelta", "stardelta-doc", "protection", "measurement", "timing", "logic-contactor",
								  "logic-gates", "logic-counter", "logic-stardelta", "logic-traffic" })
		{
			ProjectSession session;
			session.addLibrary(loadOrEmpty(kLibraryPath));
			TEST_ASSERT_M(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/%1.csim").arg(QLatin1String(name)) } }).ok, name);
			TEST_ASSERT_M(findings(session, kOutOfRange).empty(), name);
			const Project& project = session.context().project;
			TEST_ASSERT_M(parameterValueFindings(project, project.root).empty(), name);
		}
	}

	// Q0 of stardelta-doc is the 17-22 A variant at 21.5 A: sim.setParameter takes 20 A and refuses 23 A.
	TEST_FUNCTION(starDeltaDocTunesQ0)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;
		using CommandTestHelpers::firstCode;

		ProjectSession session;
		session.addLibrary(loadOrEmpty(kLibraryPath));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", QStringLiteral(":/examples/stardelta-doc.csim") } }).ok);
		const Definition* q0 = partTagged(session, "Q0");
		TEST_ASSERT(q0 && q0->id() == stableId("mps3_17_22") && q0->variantOf == stableId("mps3"));
		TEST_ASSERT(valueOf(session, "Q0", Keys::kCurrentSetting) == std::optional<ParameterValue>(21.5));
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		const CommandResult tuned = session.run(QStringLiteral("sim.setParameter"), { { "target", "Q0" }, { "key", Keys::kCurrentSetting }, { "value", 20 } });
		TEST_ASSERT_M(tuned.ok, tuned.diagnostics.empty() ? std::string() : tuned.diagnostics.front().code.toStdString());
		TEST_COMPARE(firstCode(session.run(QStringLiteral("sim.setParameter"), { { "target", "Q0" }, { "key", Keys::kCurrentSetting }, { "value", 23 } })),
					 QString("command.badArgument"));
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
	}

	// I-049: the family of olr3 has the 28 ranges by maximum; each member is a thermal overload relay (tag F, class 10,
	// no magnetic trip) with Ir tunable in its range (the default at the upper end, the base keeps 1.27 A) and the base's
	// ten pins.
	TEST_FUNCTION(overloadRelayVariants)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;

		const Project library = loadOrEmpty(kLibraryPath);
		const Project empty;
		const std::vector<Project> libraries{ library };
		const Definition* base = library.definition(stableId("olr3"));
		TEST_ASSERT(base != nullptr);
		if (!base)
			return;
		TEST_ASSERT(base->variantOf.isNull());
		TEST_COMPARE(base->revision, 5);	// T-224: mirror below left; T-230: the 95-96 blade crosses its fixed contact
		TEST_COMPARE(defaultOf(setting(*base)), 1.27);
		TEST_COMPARE(base->pins().size(), std::size_t(10));
		const std::vector<SettingRangeVariant> family = settingRangeVariants(empty, libraries, *base);
		TEST_COMPARE(family.size(), std::size_t(28));
		TEST_COMPARE(family.size(), std::size(kOverloadRanges));
		for (std::size_t k = 0; k < family.size() && k < std::size(kOverloadRanges); ++k)
		{
			const Range& range = kOverloadRanges[k];
			const Definition& member = *family[k].definition;
			TEST_COMPARE(family[k].minimum, range.minimum);
			TEST_COMPARE(family[k].maximum, range.maximum);
			TEST_ASSERT_M(member.id() == stableId(range.type), range.type);
			TEST_ASSERT_M(member.id() == base->id() || member.variantOf == base->id(), range.type);
			TEST_ASSERT_M(member.behaviour == Keys::kProtection && member.drives == base->drives && member.tagLetter == QStringLiteral("F"), range.type);
			TEST_ASSERT_M(member.pins() == base->pins(), range.type);
			const ParameterDecl* ir = setting(member);
			TEST_ASSERT_M(ir && ir->tunable && *ir->minimum == range.minimum && *ir->maximum == range.maximum, range.type);
			if (member.id() != base->id())
			{
				TEST_COMPARE(defaultOf(ir), range.maximum);
				TEST_ASSERT_M(localized(member.name, QStringLiteral("en")).startsWith(QStringLiteral("Thermal overload relay (")), range.type);
				TEST_COMPARE(member.revision, 3);	// T-224: mirror below left; T-230: NC blade crossing
			}
			TEST_ASSERT_M(member.parameter(Keys::kMagneticTrip) == nullptr, range.type);
			TEST_COMPARE(defaultOf(member.parameter(Keys::kTripClass)), 10.0);
			TEST_COMPARE(settingRangeVariants(empty, libraries, member).size(), std::size_t(28));
		}
		// The two families stay apart.
		const Definition* mps = library.definition(stableId("mps3"));
		TEST_ASSERT(mps && settingRangeVariants(empty, libraries, *mps).size() == 24);
	}

	// F1 on the base (1.1-1.6 A) at 1.6 A goes to 2.2-3.2 A (embedded from the library; 1.6 A is raised to 2.2 A), to
	// 34-40 A (34 A) and back by undo; a value outside the base's range is reported by the ERC with the relay's range; a
	// maximum without a member is refused with the relay's name.
	TEST_FUNCTION(overloadRelaySetRange)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;
		using CommandTestHelpers::firstCode;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, overloadCircuit(loadOrEmpty(kLibraryPath), 1.6), dir, QStringLiteral("olr.csim")));
		TEST_ASSERT(findings(session, kOutOfRange).empty());
		TEST_ASSERT(session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "F1" }, { "maximum", 3.2 } }).ok);
		const Definition* part = partTagged(session, "F1");
		TEST_ASSERT(part && part->id() == stableId("olr3_2.2_3.2") && !part->origin.empty());
		TEST_ASSERT(valueOf(session, "F1", Keys::kCurrentSetting) == std::optional<ParameterValue>(2.2));
		TEST_ASSERT(session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "F1" }, { "maximum", 40 } }).ok);
		part = partTagged(session, "F1");
		TEST_ASSERT(part && part->id() == stableId("olr3_34_40"));
		TEST_ASSERT(valueOf(session, "F1", Keys::kCurrentSetting) == std::optional<ParameterValue>(34.0));
		TEST_ASSERT(findings(session, kOutOfRange).empty());

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		part = partTagged(session, "F1");
		TEST_ASSERT(part && part->id() == stableId("olr3"));
		TEST_ASSERT(valueOf(session, "F1", Keys::kCurrentSetting) == std::optional<ParameterValue>(1.6));

		const CommandResult missing = session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "F1" }, { "maximum", 26 } });
		TEST_COMPARE(firstCode(missing), QString("edit.noSettingRange"));
		TEST_ASSERT(!missing.diagnostics.empty() && missing.diagnostics.front().arguments == (QStringList{ "Thermal overload relay", "26" }));

		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "F1" }, { "key", Keys::kCurrentSetting }, { "value", 2.5 } }).ok);
		const std::vector<Diagnostic> found = findings(session, kOutOfRange);
		TEST_COMPARE(found.size(), std::size_t(1));
		if (found.size() == 1)
			TEST_COMPARE(found.front().arguments, (QStringList{ "F1", "currentSetting", "2.5", "1.1", "1.6" }));
	}

	// The relay trips at the setting of its new range: with the motor's 2.2 A it holds on 2.2-3.2 A (Ir 2.2 A, below
	// 1.13 x Ir), and on 1.4-2 A at 1.4 A it trips after the class 10 time for 2.2 / 1.4 x Ir.
	TEST_FUNCTION(overloadRelayTripsAtNewSetting)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SettingRangeTestHelpers;
		using namespace ProtectionTestHelpers;

		QTemporaryDir dir;
		ProjectSession session;
		TEST_ASSERT(BlockFromSelectionTestHelpers::openProject(session, overloadCircuit(loadOrEmpty(kLibraryPath), 1.6), dir, QStringLiteral("trip.csim")));
		TEST_ASSERT(session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "F1" }, { "maximum", 3.2 } }).ok);
		{
			const Project project = session.context().project;
			Simulation simulation(compiled(project), 0.5);
			TEST_ASSERT(runUntilTripped(simulation, project, "F1.tripped", 600, 0.5) < 0);
			TEST_COMPARE_F(number(simulation, project, "F1.current"), 2.2, 0.05);
		}

		TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(session.run(QStringLiteral("edit.setSettingRange"), { { "instance", "F1" }, { "maximum", 2 } }).ok);
		TEST_ASSERT(partTagged(session, "F1") && partTagged(session, "F1")->id() == stableId("olr3_1.4_2"));
		TEST_ASSERT(valueOf(session, "F1", Keys::kCurrentSetting) == std::optional<ParameterValue>(1.6));	// inside 1.4-2 A: kept
		TEST_ASSERT(session.run(QStringLiteral("edit.setParameter"), { { "instance", "F1" }, { "key", Keys::kCurrentSetting }, { "value", 1.4 } }).ok);
		const Project project = session.context().project;
		Simulation simulation(compiled(project), 0.5);
		const double started = simulation.time();
		simulation.advance(0.5);
		TEST_ASSERT(!flag(simulation, project, "F1.tripped"));
		const double current = number(simulation, project, "F1.current");
		const double expected = tripTime(kMpsTimeConstant, current / 1.4);
		const double tripped = runUntilTripped(simulation, project, "F1.tripped", 7200, 0.5) - started;
		TEST_ASSERT_M(tripped >= expected - 0.5 && tripped <= expected + 1.0, std::to_string(tripped) + " / " + std::to_string(expected));
		TEST_COMPARE(cause(simulation, project, "F1.cause"), QString("thermal"));
	}
};

TEST_INSTANTIATE(TST_settingRange);
