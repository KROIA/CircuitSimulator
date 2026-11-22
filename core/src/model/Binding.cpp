// @file Binding.cpp
// @brief Driver and follower roles, bind targets and the links of an instance through its device.
#include "model/Binding.h"
#include "model/Keys.h"
#include "model/Project.h"
#include <algorithm>

namespace CircuitSimulator
{
	bool isDriver(const Definition& definition)
	{
		return definition.kind() == Definition::Kind::Part && !definition.drives.isEmpty();
	}

	bool isManualDriver(const Definition& definition)
	{
		return isDriver(definition) && definition.drives == Keys::kSwitchManual;
	}

	bool isFollower(const Definition& definition)
	{
		if (definition.kind() != Definition::Kind::Part || !definition.tagLetter.isEmpty() || !definition.drives.isEmpty())
			return false;
		return std::any_of(definition.actions.begin(), definition.actions.end(), [](const ActionDecl& action) {
			return std::any_of(action.defaultBinding.begin(), action.defaultBinding.end(),
							   [](const ActionSource& source) { return source.kind == ActionSource::Kind::Device; });
		});
	}

	BindRole bindRole(const Project& project, const Instance& instance)
	{
		const Definition* definition = project.definition(instance.definition);
		if (!definition)
			return BindRole::None;
		if (isFollower(*definition))
			return BindRole::Follower;
		if (isDriver(*definition) && instance.device() != 0)
			return BindRole::Driver;
		return BindRole::None;
	}

	bool canBind(const Project& project, const Instance& source, const Instance& target)
	{
		if (source.id() == target.id())
			return false;
		const BindRole from = bindRole(project, source);
		const BindRole to = bindRole(project, target);
		return (from == BindRole::Driver && to == BindRole::Follower) || (from == BindRole::Follower && to == BindRole::Driver);
	}

	std::vector<Id> linkedInstances(const Project& project, const Definition& block, Id instance)
	{
		std::vector<Id> linked;
		const Instance* self = block.instance(instance);
		if (!self || self->device() == 0)
			return linked;
		const BindRole role = bindRole(project, *self);
		if (role == BindRole::None)
			return linked;
		const BindRole other = role == BindRole::Driver ? BindRole::Follower : BindRole::Driver;
		for (const Sheet& sheet : block.sheets())
			for (const Instance& candidate : sheet.instances())
				if (candidate.id() != instance && candidate.device() == self->device() && bindRole(project, candidate) == other)
					linked.push_back(candidate.id());
		return linked;
	}

	bool isUnboundFollower(const Project& project, const Instance& instance)
	{
		return instance.device() == 0 && bindRole(project, instance) == BindRole::Follower;
	}
}
