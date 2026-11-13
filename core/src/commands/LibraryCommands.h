// @file LibraryCommands.h
// @brief Library commands (T-082; A10, 01 rule 4, 04 sections 2f and 6, D-042 Q3): make a local copy of an embedded
// library definition, export definitions into a library file, list what a library file offers. Registered by
// addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"

namespace CircuitSimulator
{
	// A library is a project file used as a source of definitions (A10); it is read with loadLibrary (a stable id and
	// title). It offers every definition authored in it: not its root, none with an origin (D-042 Q3).
	// A definition embedded from a library (it has an origin) is read-only in the project: Transaction::commit refuses
	// a change of its content with edit.readOnlyDefinition (id, English name, library name).
	// Adds (definitions are named by id text or English name):
	//   definition.makeLocal {definition} -> new definition id
	//     One undoable step: a copy under a new id without origin replaces the library definition. Every instance of it
	//     in an editable definition is re-pointed to the copy; the library definition is removed unless a read-only
	//     definition still places it. The current block follows the copy. Refused: edit.unknownDefinition (the text),
	//     edit.notLibraryDefinition (id) for a definition without origin.
	//   library.export {definition, file} -> {library, added, replaced}
	//     Adds or replaces the definition and every definition it places (directly or nested) in the library file, by
	//     id; a missing file is created (new id, title = its base name, no root). Per definition:
	//       - authored in the project: added as it is; or, when the library's differs (revision and origin aside),
	//         replaced with revision = the library's + 1; an equal one stays;
	//       - embedded from this library: stays when the library has it, else is added back with the origin's revision
	//         and without origin;
	//       - embedded from another library: added or replaced as it is (with its origin; the library does not offer it).
	//     The file is written like a project (deterministic, atomic, one .bak); the project does not change.
	//     library: the library's id text; added, replaced: id texts, sorted.
	//     Refused: edit.unknownDefinition (the text), library.foreignDefinition (id, library name) for a definition
	//     embedded from another library, library.projectFile (path) for the open project's own file, and the file
	//     errors of loadLibrary and saveProject.
	//   query.libraryDefinitions {file} -> [{id, name, kind, revision, category}]
	//     The definitions the library file offers, sorted by id; name in English; kind part, block or the unknown
	//     kind's text. File errors as loadLibrary.
	// Also adds query.outdatedDefinitions and library.update (T-084, LibraryUpdateCommands.h).
	void addLibraryCommands(CommandRegistry& registry);
}
