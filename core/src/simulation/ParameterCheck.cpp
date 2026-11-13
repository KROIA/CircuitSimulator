// @file ParameterCheck.cpp
// @brief erc.orphanedParameterValue (T-073).
#include "simulation/ParameterCheck.h"
#include <algorithm>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		class OrphanCheck
		{
		public:
			OrphanCheck(const Project& project, std::vector<Diagnostic>& findings)
				: m_project(project)
				, m_findings(findings)
			{}

			void visit(const Definition& block)
			{
				if (!m_checked.insert(block.id()).second)
					return;	// checked once per definition; this also ends a recursion
				std::vector<const Instance*> instances;
				for (const Sheet& sheet : block.sheets())
					for (const Instance& instance : sheet.instances())
						instances.push_back(&instance);
				std::sort(instances.begin(), instances.end(), [](const Instance* a, const Instance* b) { return a->id() < b->id(); });
				for (const Instance* instance : instances)
				{
					const Definition* definition = m_project.definition(instance->definition);
					if (!definition || definition->kind() == Definition::Kind::Unknown)
						continue;
					for (const auto& entry : instance->parameters)
						if (!definition->parameter(entry.first))
							report(block, *instance, entry.first);
					if (definition->kind() == Definition::Kind::Block)
						visit(*definition);
				}
			}

		private:
			void report(const Definition& block, const Instance& instance, const QString& key)
			{
				const Device* device = instance.device() != 0 ? block.device(instance.device()) : nullptr;
				const QString name = device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(instance.id());
				Diagnostic finding;
				finding.source = Diagnostic::Source::Erc;
				finding.severity = Diagnostic::Severity::Warning;
				finding.code = QStringLiteral("erc.orphanedParameterValue");
				finding.arguments = QStringList{ name, key };
				finding.locations = { { block.id(), instance.id(), {} } };
				m_findings.push_back(finding);
			}

			const Project& m_project;
			std::vector<Diagnostic>& m_findings;
			std::set<QUuid> m_checked;
		};
	}

	std::vector<Diagnostic> orphanedParameterValues(const Project& project, const QUuid& root)
	{
		std::vector<Diagnostic> findings;
		const Definition* block = project.definition(root);
		if (block && block->kind() == Definition::Kind::Block)
			OrphanCheck(project, findings).visit(*block);
		return findings;
	}
}
