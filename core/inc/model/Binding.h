// @file Binding.h
// @brief Which parts bind to a device and how (02-definition-format section 5, 01 rule 3; T-043): drivers (coil,
// timer, pushbutton, switch) hold the device, followers (aux and main contacts) are bound to it.
#pragma once

#include "model/Definition.h"
#include <map>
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

	// The delay a timer gives the contacts of its device (D-061 G3, T-190): they draw the IEC delay mark.
	enum class ContactDelay
	{
		None,
		OnDelay,	// the contacts switch late when the timer is energised
		OffDelay	// the contacts switch back late when it is de-energised
	};

	// The delay of a driver instance: a coil (a timer) whose timing (the instance's value, else the default) is on-delay
	// or off-delay; None for any other instance.
	CIRCUIT_SIMULATOR_API ContactDelay driverDelay(const Project& project, const Instance& instance);
	// The devices of `block` with a timer driver and its delay; the first timer in sheet order counts.
	CIRCUIT_SIMULATOR_API std::map<Id, ContactDelay> deviceDelays(const Project& project, const Definition& block);
	// The delay a follower of `block` draws: its device's (deviceDelays()); None when it is no follower, unbound, or its
	// device has no timer driver (a coil, a pushbutton).
	CIRCUIT_SIMULATOR_API ContactDelay contactDelay(const Project& project, const Definition& block, const Instance& instance);
}
