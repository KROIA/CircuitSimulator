// @file Operations.h
// @brief Edit operations: functions on a transaction that commands call (05-editor-architecture section 3).
//
// `block` is the id of the block definition that holds the sheet. Each operation returns 0 / false when it is refused;
// a refused operation leaves the document unchanged (the transaction may still hold an unchanged copy). Every refusal
// records its reason with Transaction::refuse(). Common to all operations:
//   edit.unknownDefinition (uuid): the block, the placed definition or an instance's definition (a placeholder) is missing;
//   edit.unknownElement (id): a sheet, instance, wire, device or pin id that the block (or the instance's definition)
//   does not have. A part has no sheets, so placing into one is refused this way.
// Commit checks the rules that span the whole block (Transaction::commit): the frame (edit.outsideFrame) and one signal
// type per logic net (edit.logicTypeMismatch, T-233: Transaction::logicTypeMismatch, the one check for every edit).
#pragma once

#include "edit/Transaction.h"
#include <optional>

namespace CircuitSimulator
{
	// Places an instance of a definition of the project. A part or block with a tag letter that is placed without a
	// device gets a new device tagged with the letter and the lowest free number (K1, K2, ...) (02 section 5).
	// A wire with a pin of the new instance inside it is split there (B2): a wire passing through two pins loses the
	// piece between them. The sheet's wires are then brought into segment form (normalizeWires, model/Wires.h).
	// Returns the new instance id. Refused (edit.badRotation) for a rotation other than 0, 90, 180 or 270.
	// A terminal of a terminal strip (isStripTerminal, T-164) placed without a device joins the strip (device) of the
	// newest strip terminal of the block, else a new strip X<n>, and gets the next number of that strip (the highest
	// number + 1) as its terminal designation: X1:1, X1:2, ...
	CIRCUIT_SIMULATOR_API Id placeInstance(Transaction& transaction, const QUuid& block, Id sheet, const Instance& instance);

	// Adds a definition of `library` to the project (project-level unit), with the definitions its sheets place that
	// the project lacks. True when the project has it already. Refused (edit.unknownDefinition) when the library
	// lacks it. Each added definition without an origin gets the library's id and title and its revision as origin
	// (T-069); pasteFragment embeds without setting one.
	// placeInstance, pasteFragment and addWire refuse a sheet of an unknown kind with edit.unsupportedSheet (T-069).
	CIRCUIT_SIMULATOR_API bool embedDefinition(Transaction& transaction, const Project& library, const QUuid& definition);

	// Pastes a clipboard fragment (file/Fragment.h: its root block's first sheet) into `sheet`, every point shifted
	// by `offset`; returns the new ids, instances first, then wires (the segments the sheet lacked before; the sheet
	// is brought into segment form at the end, T-129), labels and graphics (T-099). Definitions the fragment places that the project
	// lacks are embedded from it (an instance of a definition neither has stays a placeholder). Each device of the
	// fragment becomes a new device of the block with its tag; a tag the block uses already gets the next free number
	// of its letters (K1 -> the lowest free K<n>), and the instances pasted with it stay bound to it (D-039 Q9). Only
	// a device whose pasted instances are all followers (their definition has no tag letter: contacts) binds to the
	// block's device of the same tag instead, as in the web app. Pasted pins split the block's wires as placing does.
	// An image graphic shows the block's resource of the same id when it has the same type and bytes, else a copy of
	// the fragment's resource (under the lowest free "image<n>" when the id is taken).
	// Refused for an empty fragment (edit.noElements), a missing sheet (edit.unknownElement) and
	// a wire that addWire refuses.
	CIRCUIT_SIMULATOR_API std::vector<Id> pasteFragment(Transaction& transaction, const QUuid& block, Id sheet, const Project& fragment,
														const QPoint& offset);

	// Move, rotate and mirror act on instances, wires, labels and graphics of the block (B2), per sheet (a drag in
	// KiCad's sense, T-129):
	//   - a wire in the list, or one whose ends all sit on moved pins or moved wires, moves as a whole;
	//   - an end of such a wire that sits on a pin or label that stays, stays there: the end segment moves to its new
	//     line and a new straight piece joins it to the pin or label (an L when the end segment is not orthogonal);
	//   - a label of a known kind on a wire that moves as a whole moves with it, unless a pin that stays or another
	//     wire is at its point;
	//   - an end of any other wire that sits on a moved pin, label or wire follows it; a bend keeps the wire orthogonal;
	//   - a wire that a moved pin lands inside is split there, as on placing.
	// With `detach` (edit.move {detach: true}) only the listed elements move: no wire grows into the move, follows it
	// or is kept attached, and no label rides along; landing pins still split wires.
	// Afterwards the sheet's wires are brought into segment form (normalizeWires, model/Wires.h), so a listed wire id
	// may be gone (merged into a lower id) or be one segment of several.
	// Rotate and mirror turn about the origin of the sheet's listed instance with the lowest id (no instance: the
	// first point of the listed wire with the lowest id); that point stays, so four quarter turns or two mirrors give
	// the elements back. Rotation is clockwise in 90 degree steps (negative: counter-clockwise); mirror flips x.
	// Instance texts keep their offsets. A label point connects like a pin (wire ends on it follow it); its rotation
	// turns and mirrors along. A graphic's points move; arcs and texts turn with them, an image stays upright (T-099).
	// The pivot without instances and wires is the lowest-id label's point, else the lowest-id graphic's first point.
	// Refused for an empty list (edit.noElements) and for an id that is not an instance, wire, label or graphic, or a
	// label of an unknown kind (edit.notMovable, the id).
	CIRCUIT_SIMULATOR_API bool moveElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, const QPoint& offset,
											bool detach = false);
	CIRCUIT_SIMULATOR_API bool rotateElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements, int steps);
	CIRCUIT_SIMULATOR_API bool mirrorElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements);

	// Moves a wire point (T-093; "move the point" since T-129): the point `vertex` (index into the wire's points) of
	// `wire` goes to `to`, and with it the end of every segment of the sheet that ends there (the sheet is in segment
	// form first; a segment running straight through the point is broken there). Each such segment keeps its
	// direction (D-037). Its other end slides across when it is a free corner (exactly one other segment ends there,
	// at right angles, and no pin or label sits there), so that segment only gets longer or shorter; any other end
	// stays put and gets a bend, so the segment becomes an L. Pins and labels at the point stay: dragging a wire end
	// off a pin disconnects it (T-129 decision 6). Afterwards the sheet is in segment form again (normalizeWires).
	// `from == to` changes nothing. Refused for a wire the block lacks (edit.unknownElement), an index out of range
	// (edit.badWireVertex, wire id and index) and a move after which no wire reaches `to` any more, because every
	// segment at the point shrank to nothing (edit.wireTooShort, 1). An end that merged with a collinear segment at
	// `to` is fine: `to` lies inside that segment then (T-129b).
	CIRCUIT_SIMULATOR_API bool moveWireVertex(Transaction& transaction, const QUuid& block, Id wire, int vertex, const QPoint& to);

	// Adds a wire chain (one undo step, T-129) and brings the sheet into segment form (normalizeWires): the chain
	// becomes 2-point segments, an end of it that lies inside an existing wire breaks that wire there (a junction), and
	// collinear pieces merge. Returns the id of the segment that holds the start of the chain's first segment with a
	// length (it may be an existing wire the chain merged into). Where the chain overlaps an existing collinear wire,
	// the overlap is kept once (T-131); a chain that lies fully on existing wires changes nothing (no undo step) and
	// returns the wire under its start. Refused for fewer than two points
	// (edit.wireTooShort, the point count), for a chain without length (edit.wireTooShort, 1) and for a segment that
	// is neither horizontal nor vertical (edit.wireNotOrthogonal, its x1, y1, x2, y2) (D-037).
	CIRCUIT_SIMULATOR_API Id addWire(Transaction& transaction, const QUuid& block, Id sheet, const Wire& wire);

	// Deletes a sheet (with its content), an instance, a wire, a label, a graphic or a device. A device that instances
	// are bound to unbinds them first (D-032); ERC then reports them. An image resource that nothing shows any more
	// goes with its graphic (dropUnusedResource). The sheet of a deleted instance, wire or label is brought into
	// segment form afterwards: wires may merge where the element was (T-129). Refused (edit.unknownElement) for an id
	// the block lacks.
	CIRCUIT_SIMULATOR_API bool deleteElement(Transaction& transaction, const QUuid& block, Id element);
	// Deletes each element as above, the segment form restored once at the end. Refused for an empty list
	// (edit.noElements) or when one delete is refused.
	CIRCUIT_SIMULATOR_API bool deleteElements(Transaction& transaction, const QUuid& block, const std::vector<Id>& elements);

	// Binds an instance to a device of the same block; device 0 unbinds.
	CIRCUIT_SIMULATOR_API bool bindToDevice(Transaction& transaction, const QUuid& block, Id instance, Id device);

	// Renames a device and thereby every instance bound to it. Duplicate tags are an ERC finding, not a refusal.
	CIRCUIT_SIMULATOR_API bool setTag(Transaction& transaction, const QUuid& block, Id device, const QString& tag);

	// A terminal of a terminal strip (T-164): a part of behaviour Terminal with one pin. Its device is the strip (X1),
	// its pin's designation the terminal number.
	CIRCUIT_SIMULATOR_API bool isStripTerminal(const Project& project, const Definition& definition);
	// The next terminal number of strip `device`: the highest number its terminals show + 1 (1 for an empty strip).
	CIRCUIT_SIMULATOR_API QString nextStripNumber(const Project& project, const Definition& block, Id device);
	// Moves strip terminals to the strip tagged `strip` (trimmed; case-insensitive), in one step: a block device of that
	// tag, else a new one. Each moved terminal gets the next number of that strip (in list order); one that is on it
	// already stays as it is. A strip
	// left without terminals is removed. Refused for an instance that is no strip terminal (edit.notTerminal, the id),
	// an empty tag (edit.badStrip) and a tag of a device that has other instances than strip terminals (edit.stripTaken,
	// the tag).
	CIRCUIT_SIMULATOR_API bool setStrip(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, const QString& strip);

	// Sets the instance's value of an editable parameter of its definition; nullopt returns to the default.
	// Refused for an unknown (edit.unknownKey, the key) or not editable (edit.notEditable, the key) parameter and for a
	// value that does not fit the parameter type (edit.badParameterValue, the key and the value): a literal of another
	// type than the default's (a number for a formula default), a non-whole number for an integer, a formula on a
	// parameter that is not a number or integer. A formula that does not parse is refused with edit.badFormula (key,
	// entry "=text", 1-based character position in the entry, offending token or empty at the end); the names it reads
	// are not checked here (T-071; resolved per instance when compiling, T-072). A colour parameter (format "colour",
	// T-163) takes a text "#rrggbb" only, stored in lower case; anything else is refused with edit.badColour (key, value).
	CIRCUIT_SIMULATOR_API bool setParameter(Transaction& transaction, const QUuid& block, Id instance, const QString& key,
											const std::optional<ParameterValue>& value);
	// The same for several instances (B4). Refused for an empty list (edit.noElements) or when one of them refuses.
	CIRCUIT_SIMULATOR_API bool setParameter(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, const QString& key,
											const std::optional<ParameterValue>& value);

	// Contact variants (T-162, D-058; 02 section 7b): a contact family is a base Contact part and the Contact parts whose
	// variantOf names it; each member has its own pole count (pins / 2). One member per count: the project's definition
	// first, then each library in order.
	struct ContactVariant
	{
		int contacts = 0;						// poles
		const Definition* definition = nullptr;
		const Project* source = nullptr;		// the project or the library it is listed from
	};
	// The poles of a part: pins / 2 (pinsOf).
	CIRCUIT_SIMULATOR_API int contactCount(const Project& project, const Definition& part);
	// The contact family of `part`, by count ascending; empty when `part` is no Contact part or is alone in its family.
	CIRCUIT_SIMULATOR_API std::vector<ContactVariant> contactVariants(const Project& project, const std::vector<Project>& libraries,
																	  const Definition& part);
	// edit.setContacts: each instance places the member of its family with `count` contacts instead of its own (from
	// the project, else embedded from the library that offers it, as placing does). The instance keeps its id, place,
	// device, values, bindings and texts; the pins it shares with the new member by id keep their wires (the members
	// put them in the same place); terminal overrides of pins that go are dropped; a wire that a new pin lands inside
	// is split there, as on placing. An instance that already has `count` is left alone. Refused:
	//   edit.noElements: an empty list;
	//   edit.noContactVariant (English part name, count): the family has no member with that count;
	//   edit.contactWired (device tag or part name, terminal): a pin that would go is connected (a wire, a label or
	//     another pin on it). Removing a wired pole is refused rather than leaving a dangling wire (D-058).
	CIRCUIT_SIMULATOR_API bool setContactCount(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, int count,
											   const std::vector<Project>& libraries);

	// Contact lists (T-221, Review 3 item 12): a pushbutton, switch or position switch (takesContactList()) lists its own
	// contacts in its one symbol (Instance::contacts, Project::definitionOf()); its definition stays.
	// edit.setContactTypes: each instance gets the contacts `contacts` (true = NO), 1 to kMaxContacts. Poles are added
	// and removed at the right end; the poles that stay keep their pins, wires and terminal overrides; a wire that a new
	// pin lands inside is split there; a list equal to the part's own contacts is stored as none (old files keep their
	// bytes). An instance that already shows `contacts` is left alone. Refused:
	//   edit.noElements: an empty list;
	//   edit.noContactList (tag or English part name): the part takes no contact list;
	//   edit.contactCount (tag or part name, kMaxContacts): none or more than kMaxContacts contacts;
	//   edit.contactWired (tag or part name, terminal): a pole that would go is connected.
	CIRCUIT_SIMULATOR_API bool setContactTypes(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances,
											   const std::vector<bool>& contacts);
	// edit.addContact: each instance gets one more contact at the right end, of the type of its last one. Refused as
	// setContactTypes(); at kMaxContacts with edit.contactCount.
	CIRCUIT_SIMULATOR_API bool addContact(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances);
	// edit.removeContact: each instance loses its last contact. Refused as setContactTypes(); with one contact left with
	// edit.lastContact (tag or part name).
	CIRCUIT_SIMULATOR_API bool removeContact(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances);

	// Setting-range variants (I-040; 02 section 7d): a family as for contacts (a base part and the parts whose variantOf
	// names it, same behaviour, same pins), whose members differ in the range (min..max) of the current setting Ir
	// (Keys::kCurrentSetting), e.g. the motor protection switch in the ranges of a real series. A member is known by its
	// maximum; one member per maximum: the project's definition first, then each library in order.
	struct SettingRangeVariant
	{
		double minimum = 0;
		double maximum = 0;
		const Definition* definition = nullptr;
		const Project* source = nullptr;		// the project or the library it is listed from
	};
	// The setting-range family of `part`, by maximum ascending; empty for a Contact part (contactVariants), for a part
	// without a current setting bounded on both sides and for a part alone in its family.
	CIRCUIT_SIMULATOR_API std::vector<SettingRangeVariant> settingRangeVariants(const Project& project, const std::vector<Project>& libraries,
																				const Definition& part);
	// edit.setSettingRange: each instance places the member of its family whose range ends at `maximum` (from the
	// project, else embedded from the library that offers it). The instance keeps its id, place, device, values,
	// bindings, texts and wires (the members share their pins); a literal current setting outside the new range is
	// limited to it. An instance that already has that member is left alone. Refused:
	//   edit.noElements: an empty list;
	//   edit.noSettingRange (English part name, maximum): the family has no member with that maximum.
	CIRCUIT_SIMULATOR_API bool setSettingRange(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, double maximum,
											   const std::vector<Project>& libraries);

	// Input variants (T-201; D-065 Q4, 08 section 3.8): a gate family is a base Gate part and the Gate parts whose
	// variantOf names it (AND with 2, 3 and 4 inputs); each member has its own number of inputs (inputCount()). The
	// members put IN1, IN2 and OUT in the same place. One member per count: the project's definition first, then each
	// library in order.
	struct InputVariant
	{
		int inputs = 0;
		const Definition* definition = nullptr;
		const Project* source = nullptr;		// the project or the library it is listed from
	};
	// The inputs of a gate: its logic pins but the one output (pinsOf).
	CIRCUIT_SIMULATOR_API int inputCount(const Project& project, const Definition& part);
	// The gate family of `part`, by count ascending; empty when `part` is no Gate part or is alone in its family.
	CIRCUIT_SIMULATOR_API std::vector<InputVariant> inputVariants(const Project& project, const std::vector<Project>& libraries,
																  const Definition& part);
	// edit.setInputs: each instance places the member of its gate family with `count` inputs instead of its own, as
	// setContactCount() does for contacts (id, place, device, values, texts kept; the shared pins keep their wires).
	// Refused:
	//   edit.noElements: an empty list;
	//   edit.noInputVariant (English part name, count): the family has no member with that count;
	//   edit.inputWired (device tag or part name, pin): an input that would go is connected.
	CIRCUIT_SIMULATOR_API bool setInputCount(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, int count,
											 const std::vector<Project>& libraries);

	// Whether `value` fits the type of `parameter` as setParameter checks it: a formula only on a number or integer
	// parameter; a literal of the default's literal type (a number for a formula default); an integer a whole number.
	CIRCUIT_SIMULATOR_API bool parameterValueFits(const ParameterDecl& parameter, const ParameterValue& value);

	// Replaces the parameter declarations of a block (T-073; A9, 02 section 3): `parameters` is the new list in its
	// order, so one call declares, edits, reorders and removes. Instance values are not touched: a value whose key is
	// no longer declared stays as an orphan (ERC: erc.orphanedParameterValue; 04 section 5). Refused for a definition
	// that is not a block (edit.notBlock, its id) and, for the first declaration that breaks a rule, with:
	//   edit.badParameterKey (key): empty or not a formula name (isFormulaName);
	//   edit.duplicateParameterKey (key): a key declared twice;
	//   edit.badParameterValue (key, default): the default does not fit the declared type (number and integer take a
	//     number or formula, boolean a bool, text a text, choice a literal; an integer a whole number);
	//   edit.badFormula (key, "=text", 1-based position in the entry, token): a formula default does not parse;
	//   edit.badParameterRange (key, min, max): a minimum above the maximum.
	CIRCUIT_SIMULATOR_API bool setBlockParameters(Transaction& transaction, const QUuid& block, const std::vector<ParameterDecl>& parameters);

	// Replaces the binding of an editable action of the instance's definition; nullopt returns to the default binding.
	// Refused like setParameter for an unknown or not editable action (edit.unknownKey, edit.notEditable).
	CIRCUIT_SIMULATOR_API bool setActionBinding(Transaction& transaction, const QUuid& block, Id instance, const QString& key,
												const std::optional<ActionBinding>& binding);
	// The same for several instances (B4). Refused for an empty list (edit.noElements) or when one of them refuses.
	CIRCUIT_SIMULATOR_API bool setActionBinding(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, const QString& key,
												const std::optional<ActionBinding>& binding);

	// The starting value of an editable analog action of the instance's definition (Instance::analogValues, C3; T-193):
	// the simulation starts the action at it. nullopt removes it (the action starts at its minimum). Refused like
	// setActionBinding for an unknown or not editable action (edit.unknownKey, edit.notEditable), for an on/off action
	// (edit.notAnalogAction, the key) and for a value outside the action's range (analogRange) or not finite
	// (edit.analogOutOfRange: key, value, minimum, maximum). A value between steps is kept as given.
	CIRCUIT_SIMULATOR_API bool setAnalogValue(Transaction& transaction, const QUuid& block, Id instance, const QString& key, std::optional<double> value);
	// The same for several instances (B4). Refused for an empty list (edit.noElements) or when one of them refuses.
	CIRCUIT_SIMULATOR_API bool setAnalogValue(Transaction& transaction, const QUuid& block, const std::vector<Id>& instances, const QString& key,
											  std::optional<double> value);

	// Overrides a pin's terminal designation; empty removes the override. Refused when the designation collides with
	// one the device shows (D-031) (edit.terminalCollision, the designation and the device tag, empty if unbound).
	CIRCUIT_SIMULATOR_API bool setTerminalOverride(Transaction& transaction, const QUuid& block, PinRef pin, const QString& designation);

	// A partial change of a block's appearance: the fields that are set replace the block's ones; `pins` replaces the
	// placements of the ports it names and keeps the others.
	struct AppearanceChange
	{
		std::optional<QSize> size;					// grid units; a side of 0 is sized from the ports
		std::optional<LocalizedText> title;
		std::optional<LocalizedText> description;
		std::optional<QString> image;				// a resource id of the block; empty removes the image
		std::map<Id, PinPlacement> pins;			// port instance id -> placement
	};

	// Changes the appearance of a block (01 BlockAppearance). An image that is replaced or removed takes its resource
	// with it when nothing else of the block uses it. Commit writes the placement of every port that has none, so the
	// pins do not shift later. Refused for a definition that is not a block (edit.notBlock, its id), a pin id that is no
	// port of the block (edit.unknownElement), an image id the block has no resource for (edit.unknownResource, the id),
	// a negative size or offset (edit.badAppearance, "size" or "offset"), and a pin of `pins` on the side and offset of
	// another port's outer pin (edit.pinPositionTaken, the side "left", "right", "top" or "bottom" and the offset).
	CIRCUIT_SIMULATOR_API bool setAppearance(Transaction& transaction, const QUuid& block, const AppearanceChange& change);

	// Embeds `image` as a resource of the block and makes it the appearance image; the image it replaces goes as in
	// setAppearance. An empty resource id gets "image<n>", the lowest n the block does not use; returns the id, empty
	// when refused. Refused for a definition that is not a block (edit.notBlock) and a used id (edit.resourceIdTaken,
	// the id). The caller keeps the caps of the file format (kMaxResourceBytes, kMaxImagePixels; block.setImage).
	CIRCUIT_SIMULATOR_API QString setImage(Transaction& transaction, const QUuid& block, const Resource& image);
}
