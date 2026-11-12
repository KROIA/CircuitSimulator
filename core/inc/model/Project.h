// @file Project.h
// @brief The project: every definition it uses or authors, and the root block.
#pragma once

#include "model/Definition.h"

namespace CircuitSimulator
{
	// Properties, settings and bus types come with their milestone.
	class Project
	{
	public:
		QUuid root;	// the top-level block definition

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
