// @file Project.h
// @brief The project: every definition it uses or authors, and the root block.
#pragma once

#include "model/Definition.h"
#include <QDateTime>
#include <array>
#include <memory>
#include <tuple>

namespace CircuitSimulator
{
	// Properties of the project (01, title block H2). Empty values are not written (04 section 2).
	struct ProjectProperties
	{
		QString title;
		QString author;
		QDateTime modified;	// UTC, whole seconds; set by file.save (not by the writer), invalid = never saved
		// Title-block fields (T-095, D-045 Q3).
		QString company;
		QString customer;
		QString drawingNumber;
		QString documentRevision;
		QString plant;
		QString location;
		QString checkedBy;
		std::map<QString, QString> fields;	// custom title-block fields: key -> text
		// T-218: the title block layout of the project's sheets (a sheet can override it) and the fields of the compact
		// layout. A file without `titleBlock` is ISO (older files keep their look); file.new chooses compact.
		TitleBlockStyle titleBlock = TitleBlockStyle::Iso;
		bool headerStrip = false;	// compact only: the 10 mm header strip at the top (logo, topic, subject, page)
		QString address;			// the company's address, under its name
		QString plantSection;		// Anlageteil (the plant is `plant`)
		QString project;			// Projekt
		QString topic;				// Thema (header strip)
		QString subject;			// Fach (header strip)
		static constexpr int kRevisionRows = 3;
		struct Revision
		{
			QString index;
			QString date;
			QString name;

			bool empty() const { return index.isEmpty() && date.isEmpty() && name.isEmpty(); }
			bool operator==(const Revision& other) const { return std::tie(index, date, name) == std::tie(other.index, other.date, other.name); }
		};
		std::array<Revision, kRevisionRows> revisions;	// the revision table of the compact layout, top row first
		Resource logo;				// the logo of the header strip (id unused); empty data = none
		QJsonObject extra;	// unknown keys (T-022)

		bool operator==(const ProjectProperties& other) const
		{
			return std::tie(title, author, modified, company, customer, drawingNumber, documentRevision, plant, location, checkedBy, fields, titleBlock,
							headerStrip, address, plantSection, project, topic, subject, revisions, logo, extra)
				== std::tie(other.title, other.author, other.modified, other.company, other.customer, other.drawingNumber, other.documentRevision,
							other.plant, other.location, other.checkedBy, other.fields, other.titleBlock, other.headerStrip, other.address,
							other.plantSection, other.project, other.topic, other.subject, other.revisions, other.logo, other.extra);
		}
		bool operator!=(const ProjectProperties& other) const { return !(*this == other); }
	};

	// When a device designation shows the aspects (D-045 Q1, deviceDesignation()).
	enum class TagAspects
	{
		Auto,	// only the device's own aspects that differ from the sheet's
		Always,	// the device's aspects, else the sheet's
		Never	// the tag only
	};

	// How device tags are shown (settings `tags`, T-095).
	struct TagScheme
	{
		bool prefixSign = true;					// tags shown with the IEC 81346 prefix sign: -Q1
		TagAspects aspects = TagAspects::Auto;
		QJsonObject extra;						// unknown keys (T-022)

		bool operator==(const TagScheme& other) const
		{
			return prefixSign == other.prefixSign && aspects == other.aspects && extra == other.extra;
		}
	};

	// Severity an ERC finding is reported with (settings `erc`, D-045 gap defaults); Off drops it.
	enum class ErcSeverity
	{
		Off,
		Info,
		Warning,
		Error
	};

	// Project settings that travel with the file (A16). Defaults as in the web app and 04 section 2; a setting at its
	// default is not written.
	struct ProjectSettings
	{
		static constexpr double maxGridMm = 100.0;
		static constexpr double maxSimulationStepMs = 1000.0;

		QString symbolStandard = QStringLiteral("IEC");	// key of Definition::symbols; not empty
		double gridMm = 2.5;							// grid pitch on paper, 0 < gridMm <= maxGridMm
		double simulationStepMs = 1.0;					// fixed simulation step (sim.start default), 0 < step <= maxSimulationStepMs
		TagScheme tags;
		QString defaultSheetFormat = QStringLiteral("A3-landscape");	// format of a new sheet, isSheetFormat()
		std::map<QString, ErcSeverity> erc;				// diagnostic code -> severity override; empty = the codes' own
		QJsonObject extra;								// unknown keys (T-022)

		static bool validGridMm(double value) { return value > 0 && value <= maxGridMm; }	// false for NaN
		static bool validSimulationStepMs(double value) { return value > 0 && value <= maxSimulationStepMs; }

		bool operator==(const ProjectSettings& other) const
		{
			return std::tie(symbolStandard, gridMm, simulationStepMs, tags, defaultSheetFormat, erc, extra)
				== std::tie(other.symbolStandard, other.gridMm, other.simulationStepMs, other.tags, other.defaultSheetFormat, other.erc, other.extra);
		}
		bool operator!=(const ProjectSettings& other) const { return !(*this == other); }
	};

	// One signal of a bus type (01 BusType).
	struct BusMember
	{
		QString name;									// unique in its bus type (case-insensitive), not empty
		QString domain = QStringLiteral("electrical");	// Keys::kElectrical, logic, pneumatic, ... (01)
		QJsonObject extra;								// unknown keys (T-022)

		bool operator==(const BusMember& other) const { return name == other.name && domain == other.domain && extra == other.extra; }
	};

	// A named group of signals, e.g. 3P+N+PE = L1, L2, L3, N, PE (01 BusType, T-079). A pin carries it by id
	// (PinDecl::busType, the Port parameter busType: the id text without braces). Every bus type has one generated
	// fan-out part (model/Bus.h).
	struct BusType
	{
		QUuid id;
		QString name;					// unique in the project (case-insensitive), not empty
		std::vector<BusMember> members;	// in order; the fan-out's member pins follow it
		QJsonObject extra;				// unknown keys (T-022)

		bool operator==(const BusType& other) const
		{
			return id == other.id && name == other.name && members == other.members && extra == other.extra;
		}
	};

	// One lane of the saved Scope (T-174): a signal by ids, not by notation (03 section 6: bindings store ids, so a
	// rename keeps them). The fields are those of SignalRef (simulation/SignalNotation.h): a signal or action value
	// `name` of the part `instance`, the command `name` of `device`, the potential or current of `pin` of `instance`,
	// the measured quantity `name` (p q s pf u i) of the part `instance` (I-043). `alias` (T-229, D-071) is the lane's
	// name in the panel and the exports when not empty; the notation is used otherwise.
	struct ScopeTrace
	{
		enum class Kind
		{
			Signal,
			Command,
			Potential,
			Current,
			Measure,
			Net		// T-232: the net of the wire or label `instance` (SignalRef::Kind::Net)
		};

		std::vector<Id> path;	// block instances from the root; empty = inside the root
		Kind kind = Kind::Signal;
		Id device = 0;
		Id instance = 0;
		Id pin = 0;
		QString name;
		QString alias;		// empty: the notation (T-229)
		QJsonObject extra;	// unknown keys (T-022)

		bool operator==(const ScopeTrace& other) const
		{
			return std::tie(path, kind, device, instance, pin, name, alias, extra)
				== std::tie(other.path, other.kind, other.device, other.instance, other.pin, other.name, other.alias, other.extra);
		}
		// The same signal (alias and unknown keys aside).
		bool sameSignal(const ScopeTrace& other) const
		{
			return std::tie(path, kind, device, instance, pin, name) == std::tie(other.path, other.kind, other.device, other.instance, other.pin, other.name);
		}
	};

	// The Scope panel's lanes and time window as saved with the project (T-174, optional key `scope`). Written only
	// when not at its default (no lanes, 10 s window).
	struct ProjectScope
	{
		static constexpr double defaultWindow = 10.0;

		std::vector<ScopeTrace> traces;	// in lane order
		double window = defaultWindow;	// shown time in s; 0 = all
		QJsonObject extra;				// unknown keys (T-022)

		bool isDefault() const { return traces.empty() && window == defaultWindow && extra.isEmpty(); }
		bool operator==(const ProjectScope& other) const
		{
			return traces == other.traces && window == other.window && extra == other.extra;
		}
		bool operator!=(const ProjectScope& other) const { return !(*this == other); }
	};

	// A scenario test kept in the project (T-203, D-065 Q10/Q15, optional key `tests`): a JavaScript test script run by
	// test.run / test.runAll or CircuitSimCli --test, never on open.
	struct ProjectTest
	{
		QString name;		// unique in the project (case-insensitive), not empty after trimming
		QString code;		// the script
		QJsonObject extra;	// unknown keys (T-022)

		bool operator==(const ProjectTest& other) const { return name == other.name && code == other.code && extra == other.extra; }
	};

	class Project
	{
	public:
		QUuid id;	// stable across saves; loadProject and file.save give a project without one a new id
		QUuid root;	// the top-level block definition
		ProjectProperties properties;
		ProjectSettings settings;
		ProjectScope scope;	// saved Scope lanes (T-174); not an undo step, the Scope panel keeps it current
		std::vector<BusType> busTypes;	// ids unique; the file writes them sorted by id (T-079)
		// Embedded scenario tests (T-203): names unique (case-insensitive); the file writes them sorted by name, and only
		// when there is at least one. Like the Scope, test.add / test.remove are no undo step.
		std::vector<ProjectTest> tests;
		QJsonObject extra;	// unknown top-level keys (T-022)

		// nullptr when the project has no test of that name (case-insensitive).
		const ProjectTest* test(const QString& name) const
		{
			const auto it = std::find_if(tests.begin(), tests.end(), [&name](const ProjectTest& test) { return test.name.compare(name, Qt::CaseInsensitive) == 0; });
			return it == tests.end() ? nullptr : &*it;
		}

		// nullptr when the project has no bus type with that id.
		const BusType* busType(const QUuid& busTypeId) const
		{
			const auto it = std::find_if(busTypes.begin(), busTypes.end(), [&busTypeId](const BusType& bus) { return bus.id == busTypeId; });
			return it == busTypes.end() ? nullptr : &*it;
		}

		// Refused (false) when the id is null or already used.
		bool addDefinition(const Definition& definition)
		{
			return !definition.id().isNull() && m_definitions.emplace(definition.id(), definition).second;
		}
		// False when the project has no such definition. Instances of it become placeholders.
		bool removeDefinition(const QUuid& id) { return m_definitions.erase(id) != 0; }

		// nullptr when the project has no such definition; instances of it are kept as placeholders (rule 9).
		const Definition* definition(const QUuid& id) const
		{
			const auto it = m_definitions.find(id);
			return it == m_definitions.end() ? nullptr : &it->second;
		}
		Definition* definition(const QUuid& id)
		{
			const auto it = m_definitions.find(id);
			return it == m_definitions.end() ? nullptr : &it->second;
		}

		const std::map<QUuid, Definition>& definitions() const { return m_definitions; }

		// The definition `instance` places as it shows it: definition(instance.definition), or for an instance with a
		// contact list (T-221, Instance::contacts) on a part that takes one, that part with those contacts (withContacts():
		// the same id, its own pins and symbol); for an instance with an input count (T-234, Instance::inputs) on a gate
		// that takes one, that gate with those inputs (withInputs()). The latter is made on first use and kept until the part's content changes
		// (its stamp); it is not in definitions() and never written. nullptr when the project has no such definition.
		CIRCUIT_SIMULATOR_API const Definition* definitionOf(const Instance& instance) const;

	private:
		std::map<QUuid, Definition> m_definitions;
		// definitionOf(): (part id, contacts, inputs) -> (stamp of the part it was made from, the part those make). One of
		// contacts and inputs is set: a contact list (T-221) or a gate's input count (T-234).
		using DerivedKey = std::tuple<QUuid, std::vector<bool>, int>;
		mutable std::map<DerivedKey, std::pair<quint64, std::shared_ptr<const Definition>>> m_derived;
	};
}
