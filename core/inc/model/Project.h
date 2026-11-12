// @file Project.h
// @brief The project: every definition it uses or authors, and the root block.
#pragma once

#include "model/Definition.h"
#include <QDateTime>

namespace CircuitSimulator
{
	// Properties of the project (01, title block). Empty values are not written (04 section 2).
	struct ProjectProperties
	{
		QString title;
		QString author;
		QDateTime modified;	// UTC, whole seconds; set by file.save (not by the writer), invalid = never saved
		QJsonObject extra;	// unknown keys (T-022)

		bool operator==(const ProjectProperties& other) const
		{
			return title == other.title && author == other.author && modified == other.modified && extra == other.extra;
		}
		bool operator!=(const ProjectProperties& other) const { return !(*this == other); }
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
		bool tagPrefixSign = true;						// tags shown with the IEC 81346 prefix sign: -Q1
		QJsonObject extra;								// unknown keys (T-022)

		static bool validGridMm(double value) { return value > 0 && value <= maxGridMm; }	// false for NaN
		static bool validSimulationStepMs(double value) { return value > 0 && value <= maxSimulationStepMs; }

		bool operator==(const ProjectSettings& other) const
		{
			return symbolStandard == other.symbolStandard && gridMm == other.gridMm && simulationStepMs == other.simulationStepMs
				   && tagPrefixSign == other.tagPrefixSign && extra == other.extra;
		}
		bool operator!=(const ProjectSettings& other) const { return !(*this == other); }
	};

	// Bus types come with their milestone.
	class Project
	{
	public:
		QUuid id;	// stable across saves; loadProject and file.save give a project without one a new id
		QUuid root;	// the top-level block definition
		ProjectProperties properties;
		ProjectSettings settings;
		QJsonObject extra;	// unknown top-level keys (T-022), e.g. busTypes of a newer version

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
