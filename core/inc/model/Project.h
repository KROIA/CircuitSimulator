// @file Project.h
// @brief The project: every definition it uses or authors, and the root block.
#pragma once

#include "model/Definition.h"
#include <QDateTime>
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
		QJsonObject extra;	// unknown keys (T-022)

		bool operator==(const ProjectProperties& other) const
		{
			return std::tie(title, author, modified, company, customer, drawingNumber, documentRevision, plant, location, checkedBy, fields, extra)
				== std::tie(other.title, other.author, other.modified, other.company, other.customer, other.drawingNumber, other.documentRevision,
							other.plant, other.location, other.checkedBy, other.fields, other.extra);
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

	class Project
	{
	public:
		QUuid id;	// stable across saves; loadProject and file.save give a project without one a new id
		QUuid root;	// the top-level block definition
		ProjectProperties properties;
		ProjectSettings settings;
		std::vector<BusType> busTypes;	// ids unique; the file writes them sorted by id (T-079)
		QJsonObject extra;	// unknown top-level keys (T-022)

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

	private:
		std::map<QUuid, Definition> m_definitions;
	};
}
