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

	ContactDelay driverDelay(const Project& project, const Instance& instance)
	{
		const Definition* definition = project.definition(instance.definition);
		if (!definition || !isDriver(*definition) || definition->behaviour != Keys::kCoil)
			return ContactDelay::None;
		const ParameterValue* timing = nullptr;
		if (const auto own = instance.parameters.find(Keys::kTiming); own != instance.parameters.end())
			timing = &own->second;
		else if (const ParameterDecl* decl = definition->parameter(Keys::kTiming))
			timing = &decl->defaultValue;
		const QString* text = timing ? std::get_if<QString>(timing) : nullptr;
		if (text && *text == Keys::kOnDelay)
			return ContactDelay::OnDelay;
		if (text && *text == Keys::kOffDelay)
			return ContactDelay::OffDelay;
		return ContactDelay::None;
	}

	std::map<Id, ContactDelay> deviceDelays(const Project& project, const Definition& block)
	{
		std::map<Id, ContactDelay> delays;
		for (const Sheet& sheet : block.sheets())
			for (const Instance& instance : sheet.instances())
				if (instance.device() != 0 && delays.count(instance.device()) == 0)
					if (const ContactDelay delay = driverDelay(project, instance); delay != ContactDelay::None)
						delays.emplace(instance.device(), delay);
		return delays;
	}

	ContactDelay contactDelay(const Project& project, const Definition& block, const Instance& instance)
	{
		if (instance.device() == 0 || bindRole(project, instance) != BindRole::Follower)
			return ContactDelay::None;
		for (const Sheet& sheet : block.sheets())
			for (const Instance& candidate : sheet.instances())
				if (candidate.device() == instance.device())
					if (const ContactDelay delay = driverDelay(project, candidate); delay != ContactDelay::None)
						return delay;
		return ContactDelay::None;
	}
}
