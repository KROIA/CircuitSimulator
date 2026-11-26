// @file ParameterCheck.cpp
// @brief erc.orphanedParameterValue (T-073) and erc.parameterOutOfRange (I-040).
#include "simulation/ParameterCheck.h"
#include <algorithm>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		class ParameterValueCheck
		{
		public:
			ParameterValueCheck(const Project& project, std::vector<Diagnostic>& findings)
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
					for (const auto& [key, value] : instance->parameters)
					{
						const ParameterDecl* decl = definition->parameter(key);
						if (!decl)
						{
							report(block, *instance, QStringLiteral("erc.orphanedParameterValue"), { key });
							continue;
						}
						const double* number = std::get_if<double>(&value);
						if (number && ((decl->minimum && *number < *decl->minimum) || (decl->maximum && *number > *decl->maximum)))
							report(block, *instance, QStringLiteral("erc.parameterOutOfRange"),
								   { key, QString::number(*number), decl->minimum ? QString::number(*decl->minimum) : QString(),
									 decl->maximum ? QString::number(*decl->maximum) : QString() });
					}
					if (definition->kind() == Definition::Kind::Block)
						visit(*definition);
				}
			}

		private:
			void report(const Definition& block, const Instance& instance, const QString& code, const QStringList& arguments)
			{
				const Device* device = instance.device() != 0 ? block.device(instance.device()) : nullptr;
				const QString name = device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(instance.id());
				Diagnostic finding;
				finding.source = Diagnostic::Source::Erc;
				finding.severity = Diagnostic::Severity::Warning;
				finding.code = code;
				finding.arguments = QStringList{ name } + arguments;
				finding.locations = { { block.id(), instance.id(), {} } };
				m_findings.push_back(finding);
			}

			const Project& m_project;
			std::vector<Diagnostic>& m_findings;
			std::set<QUuid> m_checked;
		};
	}

	std::vector<Diagnostic> parameterValueFindings(const Project& project, const QUuid& root)
	{
		std::vector<Diagnostic> findings;
		const Definition* block = project.definition(root);
		if (block && block->kind() == Definition::Kind::Block)
			ParameterValueCheck(project, findings).visit(*block);
		return findings;
	}
}
