// @file PartCommands.h
// @brief Part authoring commands (T-106; 02 sections 1-4 and 7, D-045 Q6): the headless core of the symbol editor.
// Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// Adds (each edit is one undo step; definitions are named by id text or English name; edit/PartOperations.h does
	// the work):
	//   part.new {name, behaviour?, from?} -> new definition id
	//     A new part with the English name `name` in the category `custom`, listed by the Library under "This project".
	//     From `behaviour` (query.behaviours) it starts with the behaviour's parameters, actions, pins, tag letter and
	//     drive and a plain IEC symbol; `from` (a part of the project or of a library) copies that part under a new id
	//     without origin. One of them is needed (command.missingArgument behaviour); with both, `behaviour` must be the
	//     part's (command.badArgument).
	//   definition.setSymbol {definition, symbol?, standard?}
	//     Replaces the symbol of `standard` (IEC (default) or ANSI) with `symbol`, one object as the file stores it
	//     ({bounds, shapes, texts}, 04 section 2b; shapes and texts may be left out when empty). Without `symbol` that
	//     standard's symbol goes (a part keeps its IEC one). Refused with edit.badSymbol (JSON pointer in the symbol) for
	//     a symbol that does not read, a text field without key or a repeated key, and a rule of a part that reads a
	//     signal its behaviour does not set; edit.unknownResource for an image naming a resource the definition lacks.
	//   part.setPins {definition, pins, symbol?, standard?}
	//     The new pin list in its order: [{id?, name?, x?, y?, designation?, domain?, busType?}]. A pin with the id of
	//     one the part has keeps that id and the fields not given; a pin without id is new and needs x and y (name
	//     default: the designation, else its 1-based place in the list). Wire ends on moved pins follow in every block
	//     that places the part. Refusals: edit.unknownElement, edit.pinPositionTaken (x, y), edit.badPinCount
	//     (behaviour, count, allowed counts), edit.unknownBusType; a record that is not as above is command.badArgument.
	//     With `symbol` (as definition.setSymbol; `standard` IEC (default) or ANSI) the symbol changes in the same step,
	//     with its refusals (T-118: the symbol editor moves pins and shapes with one gesture).
	//   definition.setParameters {definition, parameters}
	//     block.setParameters for parts and blocks: the same records. A new key of a part starts from its behaviour's
	//     declaration; every key must be one the behaviour reads (edit.behaviourParameter (key, behaviour)).
	//   definition.setActions {definition, actions}
	//     The new action list of a part in its order: [{key, label?, required?, exposure?, default?}], default a list of
	//     sources {kind: mouse|key|device, mode?: hold|toggle, key?}. A key the part declares keeps the fields not
	//     given; a new one starts from the behaviour's declaration. Refusals: edit.behaviourAction (key, behaviour),
	//     edit.badDrives (drives).
	//     Analog actions (T-192; 02 section 4a): a record may also give type (boolean|analog, it must be the behaviour's:
	//     edit.actionType (key, behaviour, type)), min, max, step (numbers, null clears) and unit (empty clears); a key
	//     source may give keyDown, the key that lowers the value. Refusals: edit.notAnalogAction (key) for a range, unit
	//     or keyDown on a boolean action; edit.badAnalogRange (key, min, max) unless min < max (unset: 0 and max(min, 1));
	//     edit.badAnalogStep (key, step, max - min) unless 0 < step <= max - min; edit.badKeyPair (key, key text) when
	//     both keys of a pair are the same. The range is checked when the record gives type, min, max or step.
	//   definition.setInfo {definition, name?, description?, category?, categoryName?, tagLetter?, drives?}
	//     name, description, categoryName: {language: text}, name with "en"; tagLetter: letters (upper-cased) or empty;
	//     drives (part only): a signal of the behaviour, an action of the part, or empty (edit.badDrives otherwise).
	//   query.behaviours -> [{key, name, authorable, pins, pinCounts, tagLetter, drives, signals, parameters, actions}]
	//     The behaviours a part can be built on (BehaviourInfo): pins is the pin rule as text, pinCounts the counts of a
	//     new part (Source: per kind dc), parameters [{key, type, default, unit, exposure}], actions [{key, required}],
	//     signals the ones it sets (compile's behaviourSignals).
	// Common refusals: edit.unknownDefinition (text), edit.readOnlyDefinition for a library definition embedded here,
	// edit.notPart for a part-only command on a block.
	void addPartCommands(CommandRegistry& registry);
}
