// @file LibraryUpdateCommands.h
// @brief Update from library (T-084; 01 rule 4, 04 sections 2f and 6, A10): list the embedded library definitions
// whose library has a newer revision, and replace them by it. Registered by addLibraryCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// An embedded definition (it has an origin) is outdated when one of the session's libraries (CommandContext::
	// libraries: the standard library and the user libraries the component browser loads) has the origin's library id and
	// offers (LibraryCommands.h) a definition of the same id at a higher revision than the origin's (an origin without
	// a revision: the definition's own). Of several libraries with that id the highest revision counts.
	// Adds:
	//   query.outdatedDefinitions -> [{id, name, library, libraryName, revision, offered, notes}]
	//     The outdated definitions of the project, sorted by id: name in English; library id text and the library's
	//     title; revision = the embedded one, offered = the library's; notes = the library definition's change notes
	//     of the revisions above `revision` up to `offered`: [{revision, text: {language: text}}], by revision.
	//   library.update {definitions?} -> updated and added definition ids, sorted
	//     One undoable step: each named outdated definition (default: every outdated one) and every definition the
	//     library's revision places, directly or nested, is taken from the library: a missing one is added, one
	//     embedded from the same origin library at a lower revision is replaced whole (content, revision, change notes,
	//     lock) with the library's revision as origin; others stay (a local copy, one already up to date). Instances,
	//     wires and their parameter values stay as they are: a value whose key the new revision no longer declares
	//     stays as an orphan (erc.orphanedParameterValue). A definition the old revision placed, directly or nested,
	//     that is embedded from the same library and that no definition of the project places after the update is
	//     removed in the same step (T-096; undo puts it back); one being updated, an authored one and one still placed
	//     stay. A location the update removed (sheet, viewed instance, shown block) falls back to the block's first
	//     sheet, or to the root (the selection is cleared); the selection inside an updated block is cleared. Nothing
	//     outdated: no step, empty list. The returned list holds no removed ids. Refused: edit.unknownDefinition (the text), library.upToDate (id, English name) for a named definition
	//     that is not outdated.
	void addLibraryUpdateCommands(CommandRegistry& registry);
}
