// @file BlockParameterCommands.h
// @brief Block parameter declarations and the parameter view of an instance (T-073; A9, 02 section 3, 06 section 2).
// Registered by addStandardCommands.
#pragma once

#include "commands/CommandRegistry.h"
#include <optional>

namespace CircuitSimulator
{
	// Adds:
	//   block.setParameters {definition, parameters}
	//     Replaces the parameter declarations of a block (setBlockParameters) in one undo step: `parameters` is the new
	//     list in its order, so one call declares, edits, reorders and removes. Each record is
	//     {key, type?, default?, tunable?, exposure?, label?, unit?, min?, max?, choices?}. A key the block declares
	//     already starts from its declaration (fields not given stay, choices and unknown keys included); a new key starts empty with a
	//     default of its type (number and integer 0, boolean false, text and choice ""). type: number, integer, boolean,
	//     choice or text; default: a bool, number or text, text starting with '=' a formula; exposure: editable, readOnly
	//     or hidden; label: English text (other languages dropped) or an object {language: text}; min and max: a number,
	//     null removes the bound; choices (T-097): the suggested values, a list of {value (bool, number or text, no
	//     formula), label? (as label)} that replaces them (a value declared before keeps its unknown keys). A removed or
	//     renamed key leaves the instance values as orphans
	//     (erc.orphanedParameterValue).
	//   query.parameters {instance?} -> [{key, type, tunable, exposure, value, source, resolved, error?, orphan}]
	//     The parameters of an instance of the current block (default: the only selected instance), declared ones in
	//     declaration order, then the orphaned instance values sorted by key (orphan true; only key, value, source,
	//     orphan). value: the literal or "=formula"; source: "instance" or "default"; resolved: the value a literal has
	//     or a formula gives, null with `error` ("<kind> at <1-based position in the entry>: <token or name>", kind
	//     syntax, unknownName, divisionByZero or notFinite; "notInteger: <value>"; "unresolved" otherwise) when it
	//     cannot be resolved. The value is resolvedParameters() of the instance (T-080): below the project root along
	//     the command context's instance path when it leads to the current block, so formulas resolve through every
	//     level; else (a block opened without an instance) below the current block compiled standalone, its defaults.
	// Refusals: edit.unknownDefinition (the text) for a definition that is not found; edit.unknownParameterType (key,
	// text) for an unknown type; setBlockParameters' refusals (edit.notBlock, edit.badParameterKey,
	// edit.duplicateParameterKey, edit.badParameterValue, edit.badFormula, edit.badParameterRange); a record that is not
	// as above (non-text key, unknown field, wrong field type) is command.badArgument (block.setParameters,
	// parameters). query.parameters: an instance that names nothing is command.badArgument (query.parameters,
	// instance); an instance of a missing definition gives edit.unknownDefinition (its id).
	void addBlockParameterCommands(CommandRegistry& registry);

	// One parameter record as block.setParameters reads it, on top of `decl` (the definition's declaration of the key,
	// or the one a new key starts from; `isNew`: a default of the type when the record has none). Shared with
	// definition.setParameters (T-106). nullopt with `error` set when refused: command.badArgument (command,
	// parameters), edit.unknownParameterType (key, text).
	std::optional<ParameterDecl> parameterDeclarationOf(const QString& command, const QVariantMap& record, const ParameterDecl& decl, bool isNew,
														CommandResult& error);
	// A localized text as the commands take a label: English text, or an object {language: text}; empty texts are left
	// out. nullopt for anything else.
	std::optional<LocalizedText> localizedTextArgument(const QVariant& value);
}
