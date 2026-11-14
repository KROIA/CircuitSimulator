// @file DeviceCommands.h
// @brief Device documentation data (T-095; C1, C6, D-045 Q1): device.setArticle and device.setAspects. Registered by
// addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (`device` of the current block: its id, or its tag, case-insensitive, a leading `-` ignored; arguments not
	// given stay; one undo step, none when nothing changes):
	//   device.setArticle {device, manufacturer?, orderNumber?, description?, contactsNo?, contactsNc?, contactsMain?}
	//     (texts one line; counts whole numbers 0..999, 0 = not stated)
	//   device.setAspects {device, function?, location?}
	//     (IEC 81346 aspects without their sign; empty = the sheet's; one line without `=`, `+` or `-`)
	// Refused: command.badArgument (command id, argument name) for an unknown device or a bad value,
	// edit.readOnlyDefinition for a library block (Transaction::commit).
	void addDeviceCommands(CommandRegistry& registry);
}
