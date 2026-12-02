// @file PartOperations.h
// @brief Part authoring (T-106; 02 sections 1-4 and 7, D-045 Q6): the behaviours a part can be authored on, their pin
// rules, and the edit operations of the symbol editor's core: new part, symbol, pins, parameters, actions and metadata.
//
// The operations work on a transaction like those of edit/Operations.h and refuse with a reason. Common refusals:
//   edit.unknownDefinition (uuid): the project has no such definition, or it is of an unknown kind;
//   edit.readOnlyDefinition (id, English name, library name): a library definition embedded here (Definition::readOnly);
//     make a local copy (definition.makeLocal) or a new part from it (newPart with `from`);
//   edit.notPart (id): a part-only operation on a block.
#pragma once

#include "edit/Transaction.h"
#include <optional>

namespace CircuitSimulator
{
	// The pin counts a behaviour reads (02 sections 1 and 2). A count fits when it is one of `counts`, or even and at
	// least `evenFrom` when that is set. Neither set: no count fits (a Port's pin is not authored).
	struct PinRule
	{
		std::vector<int> counts;
		int evenFrom = 0;

		bool allows(int count) const;
		// "2", "3, 4 or 7", "even, at least 2", "none"; in the UI language (context CircuitSimulator::PinRule, I-021),
		// or in English with `translated` false (query and script output, I-023).
		QString text(bool translated = true) const;
		// The rule an English text(false) describes (the edit.badPinCount argument, shown translated in the UI, I-024);
		// nullopt for any other text.
		static std::optional<PinRule> fromText(const QString& english);
	};

	// What a behaviour declares (02 section 1): the parameters it reads and the actions it takes, each with the
	// declaration a new part starts from, and the defaults of a new part: pin layout, tag letter and what drives the
	// device. The signals it sets are compile's behaviourSignals(). Parts are authored on the behaviours with
	// `authorable` set; Port is listed for its parameters only.
	struct BehaviourInfo
	{
		QString key;	// Keys::kSource, ...
		LocalizedText name;
		std::vector<ParameterDecl> parameters;
		std::vector<ActionDecl> actions;
		std::vector<PinDecl> pins;	// pin layout of a new part (ids follow the list)
		QString tagLetter;			// of a new part; empty = it starts unbound (a follower)
		QString drives;				// of a new part
		bool authorable = true;
	};

	// Every behaviour of the core in the order the symbol editor offers them; FanOut (generated per bus type) is not
	// listed.
	CIRCUIT_SIMULATOR_API const std::vector<BehaviourInfo>& behaviourInfos();
	// The behaviour `key`; nullptr when the list does not have it.
	CIRCUIT_SIMULATOR_API const BehaviourInfo* behaviourInfo(const QString& key);

	// The pin counts the behaviour of `part` works with (gap default of D-045): Contact and Protection even and at least 2 (pins
	// pairwise, one pole each); Coil and Load 2; Motor3 3 or 4 (three windings in delta, PE optional) or 7 (six winding
	// ends and PE, which the behaviour reads as six terminals); Source by the default of its `kind` parameter: dc 2,
	// ac1 3, ac3 5; Transformer 4 or 7; Earth 1; Port and FanOut none; logic (T-198): Gate 2 to 9 (1 to 8 inputs and OUT, T-234),
	// Clock 1 or 2 (OUT, optional EN), Constant, LogicSwitch, Indicator and Display 1; Bridge 3 or 4 (T-200: the electrical pins and
	// the logic pin); IEC blocks (T-199): Timer 3 (IN, Q, ET), Counter 4 (CU/CD, R/LD, Q, CV), FlipFlop 3, Edge 2, Compare
	// and Arithmetic 3 (IN1, IN2, OUT), Convert 2. nullopt for a block or an unknown behaviour (no rule known: any count).
	CIRCUIT_SIMULATOR_API std::optional<PinRule> behaviourPinRule(const Definition& part);

	// Adds a new part to the project (02 section 1) and returns its id; null when refused. Without `from` it starts
	// from the behaviour's declaration (BehaviourInfo): its parameters, actions, pins, tag letter and drive, and a plain
	// IEC symbol (a rectangle body, a lead to each pin and the text field {tag}). With `from` (a part of the project or
	// of a library) it is a copy of that part under a new id with the same counter, without origin, change notes and
	// contact family (variantOf), at revision 1. Either way it gets the English name `name` and the category `custom` ("Custom" /
	// "Eigene"), so the Library lists it under "This project". Refused:
	//   edit.unknownBehaviour (behaviour): not in behaviourInfos() or not authorable (without `from`);
	//   edit.notPart (id): `from` is no part.
	CIRCUIT_SIMULATOR_API QUuid newPart(Transaction& transaction, const QString& name, const QString& behaviour, const Definition* from = nullptr);

	// Replaces the symbol of `standard` ("IEC", "ANSI") of a part or block; nullopt removes it (a block then draws its
	// appearance again; a part keeps at least its IEC symbol: edit.badSymbol "/" when that is to go). Refused with
	// edit.badSymbol (JSON pointer in the symbol, e.g. "/texts/1/key") for a text field without key or with the key of
	// another one, and edit.unknownResource (id) for an image shape naming a resource the definition does not have.
	CIRCUIT_SIMULATOR_API bool setSymbol(Transaction& transaction, const QUuid& definition, const QString& standard, const std::optional<Symbol>& symbol);

	// Replaces the pins of a part (02 section 2): `pins` is the new list in its order, (id, pin) with the id of a pin
	// the part has (it keeps it) or 0 for a new one. Every block that places the part and can be edited follows: a wire
	// end on a pin that moved goes with it (a bend keeps the wire orthogonal), and terminal overrides of removed pins
	// go. Wires on removed pins stay (ERC: dangling ends). Those blocks' sheets are then brought into segment form
	// (normalizeWires, T-129). Refused:
	//   edit.unknownElement (id): an id that is no pin of the part, or one listed twice;
	//   edit.pinPositionTaken (x, y): two pins on one grid point;
	//   edit.badPinCount (behaviour, count, rule text in English): the count does not fit behaviourPinRule();
	//   edit.unknownBusType (id): a bus type the project does not have.
	CIRCUIT_SIMULATOR_API bool setPins(Transaction& transaction, const QUuid& part, const std::vector<std::pair<Id, PinDecl>>& pins);

	// Replaces the parameter declarations of a part or block (02 section 3); `parameters` is the new list in its order.
	// A block: setBlockParameters (edit/Operations.h) with its refusals. A part: the same checks (edit.badParameterKey,
	// edit.duplicateParameterKey, edit.badParameterValue, edit.badFormula, edit.badParameterRange), and every key must be
	// one its behaviour reads, with a default of the kind it reads (number or formula, bool, text), else
	// edit.behaviourParameter (key, behaviour); one left out takes the behaviour's built-in value. A change that makes
	// the pins no longer fit (a Source's `kind`) is refused with edit.badPinCount. Instance values stay (orphans: ERC).
	CIRCUIT_SIMULATOR_API bool setDefinitionParameters(Transaction& transaction, const QUuid& definition, const std::vector<ParameterDecl>& parameters);

	// Replaces the action declarations of a part (02 section 4): `actions` is the new list in its order, each with its
	// label, default binding, required flag and exposure. Refused: edit.behaviourAction (key, behaviour) for a key its
	// behaviour does not take or a key listed twice; edit.badDrives (drives) when the action the part drives its device
	// with goes. Instance bindings of removed keys stay unused.
	CIRCUIT_SIMULATOR_API bool setDefinitionActions(Transaction& transaction, const QUuid& part, const std::vector<ActionDecl>& actions);

	// A partial change of a definition's metadata (02 sections 1, 5 and 8): the fields that are set replace the
	// definition's ones.
	struct DefinitionInfo
	{
		std::optional<LocalizedText> name;	// "en" required
		std::optional<LocalizedText> description;
		std::optional<QString> category;	// key, e.g. "custom"
		std::optional<LocalizedText> categoryName;
		std::optional<QString> tagLetter;	// empty: a part starts unbound
		std::optional<QString> drives;		// part only: a signal or action; empty = drives nothing
	};
	// Changes the metadata of a part or block. The caller checks that `drives` names a signal of the behaviour or an
	// action of the part. Refused: edit.notPart for `drives` on a block.
	CIRCUIT_SIMULATOR_API bool setDefinitionInfo(Transaction& transaction, const QUuid& definition, const DefinitionInfo& info);
}
