// @file FindCommands.h
// @brief Find (T-087; B9, 06 section 2, D-042 Q7): query.find; replace (T-102): edit.replace. Registered by
// addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds:
	//   query.find {text} -> [{kind, text, definition, sheet, element, elements, locked, paths: [{path, text}]}]
	// Searches every block of the project (the root, the blocks it reaches, then the others) for `text`, a
	// case-insensitive substring (surrounding blanks ignored; empty text finds nothing). Per block, sheet by sheet: the
	// sheet's name, then the sheet's instances in order. An instance is one hit at most, the first that matches of:
	//   tag         the tag of its device
	//   notation    the device's notation at an instance path of the block ("A1/K1"; only those paths are listed)
	//   definition  a name (any language) of its definition, e.g. "Lamp"
	// and a sheet is one hit of kind `sheet` (element 0). After the instances of a sheet come its labels (T-102; kind
	// `label`, element the label id, text its name; labels of an unknown kind are left out), then its graphics in
	// drawing order (kind `text`, element the graphic id, text the first text shape, also inside a group, that matches). A device with several parts (a coil and its contacts) is one
	// tag or notation hit (I-012), at its first part in sheet order. Fields: `text` the matched text (for notation: the
	// first listed path's notation), `definition` the id of the block that holds the hit, `sheet` its sheet id,
	// `element` the instance id (of a device: its first part), `elements` the hit's instances on that sheet (of a
	// device: its parts there, in sheet order; empty for a sheet), `locked` whether that block is locked (T-085: its
	// sheets cannot be opened; hits inside it are listed all the same). `paths` lists where the block is shown, from
	// the root in walk order (instancePathsOf): `path` the instance ids, `text` the short form (instancePathText; empty
	// for the root, which has the one empty path). A block the root does not reach has no paths.
	//   edit.replace {find, replace, scopes?, caseSensitive?, wholeWord?, element?, definition?}
//     -> [{kind, text, definition, sheet, element}]
	// Replaces every match of `find` (not empty; case-insensitive unless caseSensitive; with wholeWord a match has no
	// letter, digit or underscore right before or after it) by `replace` (one line, may be empty) in one undo step,
	// in every block query.find searches except library (read-only) and locked ones. `scopes` (comma-separated, default
	// all): `tags` the device tags, `labels` the label names (trimmed; unknown kinds left out), `texts` the text
	// shapes of the sheets' graphics (also inside groups). The result lists what changed: kind tag (element the device,
	// sheet the one of its first part, 0 without parts), label or text (element the label or graphic), `text` the new
	// tag, name or first text. A new tag off the IEC 81346-2 scheme adds the note edit.unusualTag (DeviceCommands.h).
	// With `element` (T-117, the find bar's Replace) only that element of block `definition` (default the current
	// block) changes, within the scopes: an instance (its device's tag; query.find's `element` of a tag hit), a label or a
	// graphic; command.badArgument (definition | element) for an unknown or library block or an id it lacks, edit.locked
	// (block id, English name) for a locked block.
	// Refused, nothing changed: command.badArgument (edit.replace, find | replace | scopes) for an empty find, a
	// replace with a line break, an unknown scope, or a tag that would become empty; edit.duplicateTag (the tag) when
	// a new tag equals another tag of its block (ignoring case); edit.badLabelName when a label name would become empty.
	void addFindCommands(CommandRegistry& registry);
}
