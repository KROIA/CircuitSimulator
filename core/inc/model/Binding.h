// @file Binding.h
// @brief Which parts bind to a device and how (02-definition-format section 5, 01 rule 3; T-043): drivers (coil,
// timer, pushbutton, switch) hold the device, followers (aux and main contacts) are bound to it.
#pragma once

#include "model/Definition.h"
#include <vector>

namespace CircuitSimulator
{
	// A driver: a part that drives its device's command (Definition::drives is set).
	CIRCUIT_SIMULATOR_API bool isDriver(const Definition& definition);
	// A hand-operated driver (T-162): a pushbutton or switch, which drives its device with `switchManual`. Separate
	// contacts linked to it (followers bound to its device) switch with it.
	CIRCUIT_SIMULATOR_API bool isManualDriver(const Definition& definition);
	// A follower: a part without tag letter that drives nothing and has an action that follows its device by default
	// (an action source of kind Device). It starts unbound and is bound to an existing device.
	CIRCUIT_SIMULATOR_API bool isFollower(const Definition& definition);

	enum class BindRole
	{
		None,		// not bindable (a lamp, a source, a missing definition, a driver without device)
		Driver,		// a driver with a device: its device's followers are its links
		Follower	// a follower, bound or not
	};

	// The role of an instance in binding.
	CIRCUIT_SIMULATOR_API BindRole bindRole(const Project& project, const Instance& instance);
	// Whether the bind tool armed with `source` can bind `target`: a driver binds followers, a follower binds to a
	// driver; never the instance itself. A target already bound to the source's device counts (binding it again
	// changes nothing).
	CIRCUIT_SIMULATOR_API bool canBind(const Project& project, const Instance& source, const Instance& target);
	// The instances of `block` linked to `instance` through its device: for a driver the followers bound to its
	// device, for a bound follower the drivers of its device; empty otherwise. In sheet order.
	CIRCUIT_SIMULATOR_API std::vector<Id> linkedInstances(const Project& project, const Definition& block, Id instance);
	// A follower without a device (the renderer marks it "unbound").
	CIRCUIT_SIMULATOR_API bool isUnboundFollower(const Project& project, const Instance& instance);
}
