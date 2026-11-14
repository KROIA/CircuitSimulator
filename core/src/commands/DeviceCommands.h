// @file DeviceCommands.h
// @brief Device documentation data (T-095; C1, C6, D-045 Q1): device.setArticle and device.setAspects; device.renumber
// and the edit.unusualTag note (T-102). Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"
#include <optional>

namespace CircuitSimulator
{
	// Adds (`device` of the current block: its id, or its tag, case-insensitive, a leading `-` ignored; arguments not
	// given stay; one undo step, none when nothing changes):
	//   device.setArticle {device, manufacturer?, orderNumber?, description?, contactsNo?, contactsNc?, contactsMain?}
	//     (texts one line; counts whole numbers 0..999, 0 = not stated)
	//   device.setAspects {device, function?, location?}
	//     (IEC 81346 aspects without their sign; empty = the sheet's; one line without `=`, `+` or `-`)
	//   device.renumber {scope, letters?, start?, sheet?} -> [{device, from, to}] (the devices whose tag changed)
	//     Renumbers the devices of the current block, scope `block`, or those with a part on one sheet, scope `sheet`
	//     (`sheet`, default the current one), one undo step. Numbered are tags of letters and an optional number
	//     ("Q12", "Q"); `letters` ("Q, K"; case-insensitive; default all) limits them to those letter codes. Per letter
	//     code (case-insensitive; each tag keeps its letters as written) the devices get start, start + 1, ... (start
	//     default 1, 0..999999) in reading order of their first part: sheet list position, zone column, zone row
	//     (sheetLayout, zoneOf; on a `none` sheet kNoneZoneSize zones), then x, y and instance id. Numbers held by
	//     the block's other devices of the same letters are skipped, so no tag is used twice. A device without parts
	//     is not numbered and keeps its number.
	// Refused: command.badArgument (command id, argument name) for an unknown device or a bad value,
	// edit.readOnlyDefinition for a library block (Transaction::commit).
	void addDeviceCommands(CommandRegistry& registry);

	// The note edit.unusualTag (Info, source Edit; argument the tag; location: `device` of `block`) for a tag that is
	// not empty and does not follow the IEC 81346-2 scheme (isSchemeTag); nullopt otherwise. edit.setTag and
	// edit.replace add it to their (successful) result.
	std::optional<Diagnostic> unusualTag(const QUuid& block, Id device, const QString& tag);
}
