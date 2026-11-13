// @file InstancePaths.cpp
// @brief instancePathsOf and instancePathText (T-075, T-087).
#include "commands/InstancePaths.h"
#include <QStringList>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		std::vector<const Instance*> instancesById(const Definition& block)
		{
			std::vector<const Instance*> instances;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					instances.push_back(&instance);
			std::sort(instances.begin(), instances.end(), [](const Instance* a, const Instance* b) { return a->id() < b->id(); });
			return instances;
		}

		void collectPaths(const Project& project, const Definition& block, const QUuid& definition, InstancePath& path, std::vector<QUuid>& open,
						  std::vector<InstancePath>& found)
		{
			open.push_back(block.id());
			for (const Instance* instance : instancesById(block))
			{
				path.push_back(instance->id());
				if (instance->definition == definition)
					found.push_back(path);
				const Definition* inner = project.definition(instance->definition);
				if (inner && inner->kind() == Definition::Kind::Block && std::find(open.begin(), open.end(), inner->id()) == open.end())
					collectPaths(project, *inner, definition, path, open, found);
				path.pop_back();
			}
			open.pop_back();
		}
	}

	std::vector<InstancePath> instancePathsOf(const Project& project, const QUuid& definition)
	{
		std::vector<InstancePath> found;
		const Definition* root = project.definition(project.root);
		if (!root || definition == project.root)
			return found;
		InstancePath path;
		std::vector<QUuid> open;
		collectPaths(project, *root, definition, path, open, found);
		return found;
	}

	QString instancePathText(const Project& project, const InstancePath& path)
	{
		QStringList steps;
		QUuid at = project.root;
		for (Id id : path)
		{
			const Definition* block = project.definition(at);
			const Instance* instance = block ? block->instance(id) : nullptr;
			const Device* device = instance ? block->device(instance->device()) : nullptr;
			steps.append(device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(id));
			at = instance ? instance->definition : QUuid();
		}
		return steps.join(QLatin1Char('/'));
	}
}
