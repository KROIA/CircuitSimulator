// @file Definition.h
// @brief Definitions (parts and blocks) with their pins, parameters, actions, sheets, instances, wires and devices.
//
// Domain model: 01-domain-model.md; definition format: 02-definition-format.md sections 1-6.
// UI metadata (labels, units, ranges, choices, category, description) per 02 sections 3, 4 and 8; symbols per 02
// section 7 (Symbol.h). Block interface (T-063): pin domain and bus type, block appearance, embedded resources, and the
// derived pins of a block (pinsOf). Parameters (T-071): a value is a literal or a Formula (model/Formula.h); a
// declaration has a type and a tunable flag, and block definitions declare theirs with the same struct. Bus types
// (T-079) live in the project (Project.h, model/Bus.h); variables come with their milestone.
//
// Unknown content (T-022): every object the file reader parses keeps the keys it does not know in `extra` (a newer
// app version or a plug-in wrote them); the writer merges them back, known keys win. An empty `extra` costs one null
// pointer. The extras belong to their element: deleting the element drops them, a C++ copy of the element (so any
// future duplicate or paste that copies it) carries them along. An element created new (placed, drawn, or the second
// piece of a wire split by a placed pin) starts without extras.
// Unknown kind (T-061, 04 section 5): a definition whose `kind` this app does not know keeps its whole JSON object in
// `raw` and is written back unchanged. Only its id is read; it has no pins, sheets or devices and cannot be edited.
// Identity (T-069, 04 sections 2 and 6): `revision` counts content changes (file.save bumps it), `changeNotes` describe
// revisions, `origin` names the library a definition was embedded from. A sheet of an unknown kind (A14) is kept like
// an unknown definition: raw JSON, id and name read, no content, not editable.
// Lock (T-085, 04 section 8, A17): a locked block's body (its sheets, devices and id counter) is written to the file as
// one compressed base64 blob (`protected`); everything else stays readable. Compile sees the full body. Opening its
// sheets is refused (edit.locked); block.lock and block.unlock change the flag.
// Sheet content (T-099, D-045 Q7/Q9): besides instances and wires a sheet holds labels (net label, page reference,
// potential; their point connects like a pin, same names join across the block's sheets in nets()) and graphics (one
// symbol shape each, image included; drawing order = list order). Both are numbered from the definition's counter.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Formula.h"
#include "model/Symbol.h"
#include <QByteArray>
#include <QPoint>
#include <QSize>
#include <QString>
#include <QUuid>
#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <tuple>
#include <variant>
#include <vector>

namespace CircuitSimulator
{
	class Project;

	// Number of an element inside one definition, from the definition's counter (rule 7). 0 = none.
	using Id = std::uint32_t;

	// Language code -> text; "en" is the fallback.
	using LocalizedText = std::map<QString, QString>;

	// The text in `language`, else the English one, else empty (02 section 8).
	inline QString localized(const LocalizedText& text, const QString& language)
	{
		auto it = text.find(language);
		if (it == text.end())
			it = text.find(QStringLiteral("en"));
		return it == text.end() ? QString() : it->second;
	}

	// A literal value in the base unit; also the value of a signal (Runtime.h SignalValue).
	using LiteralValue = std::variant<bool, double, QString>;

	// A parameter value: a literal in the base unit, or a formula over the enclosing block's parameters (T-071),
	// resolved per instance when compiling (T-072).
	using ParameterValue = std::variant<bool, double, QString, Formula>;

	// The literal held by `value`; nullopt for a formula.
	inline std::optional<LiteralValue> literalOf(const ParameterValue& value)
	{
		if (const bool* on = std::get_if<bool>(&value))
			return LiteralValue(*on);
		if (const double* number = std::get_if<double>(&value))
			return LiteralValue(*number);
		if (const QString* text = std::get_if<QString>(&value))
			return LiteralValue(*text);
		return std::nullopt;
	}

	// `value` as a parameter value.
	inline ParameterValue parameterValueOf(const LiteralValue& value)
	{
		return std::visit([](const auto& literal) { return ParameterValue(literal); }, value);
	}

	// What a parameter holds (02 section 3). Number and Integer take literal numbers and formulas; Boolean a bool;
	// Choice and Text a literal of the default's type.
	enum class ParameterType
	{
		Number,
		Integer,	// a whole number
		Boolean,
		Choice,		// one of the choices is expected (other values stay allowed, like ParameterDecl::choices)
		Text
	};

	// How a parameter or action shows on the instances.
	enum class Exposure
	{
		Editable,	// each instance has its own value
		ReadOnly,	// shown, fixed by the definition
		Hidden		// fixed by the definition, not shown
	};

	// A suggested value of a parameter, e.g. a rated voltage of 24 V or the timing "on-delay".
	struct ParameterChoice
	{
		ParameterValue value;
		LocalizedText label;	// empty: the UI shows the value with the unit
		QJsonObject extra;		// unknown keys (T-022)
	};

	// A parameter of a part (declared by its behaviour) or of a block (declared by the block, T-071).
	struct ParameterDecl
	{
		QString key;
		ParameterValue defaultValue;	// a formula default reads the parameters of the block the instance sits in
		Exposure exposure = Exposure::Editable;
		LocalizedText label;
		QString unit;					// base unit symbol shown with the value ("V", "s"); empty = none
		std::optional<double> minimum;	// numbers only; nullopt = unbounded
		std::optional<double> maximum;
		std::vector<ParameterChoice> choices;	// suggested values; other values stay allowed
		std::optional<ParameterType> type;		// nullopt = from the default value (parameterType())
		bool tunable = false;					// may change while the simulation runs (A9; live formulas, M5)
		// How a text value is edited and read (T-163): empty = plain text; "colour" = a colour "#rrggbb" that symbols
		// read through the colour tokens "tint" and "tintLit" (02 section 7; the first colour parameter of the part) and
		// Properties edits with presets from the choices. Older readers keep it as an unknown key and see a text parameter.
		QString format;
		QJsonObject extra;						// unknown keys (T-022)
	};

	// ParameterDecl::format of a colour parameter (T-163).
	inline const QString kColourFormat = QStringLiteral("colour");

	// `text` is a value of a colour parameter: "#rrggbb", hex digits in either case.
	inline bool isColourValue(const QString& text)
	{
		if (text.size() != 7 || text.front() != QLatin1Char('#'))
			return false;
		for (qsizetype k = 1; k < text.size(); ++k)
		{
			const char16_t c = text[k].unicode();
			if (!((c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F')))
				return false;
		}
		return true;
	}

	// The type of `parameter`: its own, else from its default value (bool: Boolean, number or formula: Number,
	// text: Text).
	inline ParameterType parameterType(const ParameterDecl& parameter)
	{
		if (parameter.type)
			return *parameter.type;
		if (std::holds_alternative<bool>(parameter.defaultValue))
			return ParameterType::Boolean;
		if (std::holds_alternative<QString>(parameter.defaultValue))
			return ParameterType::Text;
		return ParameterType::Number;
	}

	// One source of an action (02 section 4). Its meaning follows the action's type: for a boolean action a mouse button
	// or a key (hold or toggle) or the device command; for an analog action (T-180) the mouse wheel over the symbol
	// (Mouse), a key pair (Key: `key` raises it by one step, `keyDown` lowers it) or a value of the device (none exists
	// yet, so the value stays). Analog sources keep the old kinds so that a reader before T-180 still loads the file.
	struct ActionSource
	{
		enum class Kind
		{
			Mouse,	// left mouse button on the symbol; analog: the mouse wheel over it
			Key,	// a key; analog: a key pair
			Device	// the command of the instance's own device
		};
		enum class Mode
		{
			Hold,	// on while pressed
			Toggle	// every press flips it
		};

		Kind kind = Kind::Device;
		QString key;			// Key only: key sequence text, e.g. "F5"; analog: the key that raises the value
		Mode mode = Mode::Hold;	// Mouse and Key only; no meaning for an analog action
		QJsonObject extra;		// unknown keys (T-022)
		QString keyDown;		// Key of an analog action only: the key that lowers the value (T-180)
	};

	// The sources of one action; the action is on while any source is on.
	using ActionBinding = std::vector<ActionSource>;

	// The type of an action (02 section 4, D-019): on or off, or a number within a range (T-180).
	enum class ActionType
	{
		Boolean,
		Analog
	};

	struct ActionDecl
	{
		QString key;
		ActionBinding defaultBinding;
		bool required = false;	// an instance without a source is an ERC error
		Exposure exposure = Exposure::Editable;
		LocalizedText label;
		QJsonObject extra;	// unknown keys (T-022)
		// Analog actions (T-180): the range, the change of one wheel notch or key press, and the unit of the value.
		// Unset: minimum 0, maximum 1, step a hundredth of the range (analogRange()).
		ActionType type = ActionType::Boolean;
		std::optional<double> minimum;
		std::optional<double> maximum;
		std::optional<double> step;
		QString unit;
	};

	// The range of an analog action with its defaults filled in.
	struct AnalogRange
	{
		double minimum = 0;
		double maximum = 1;
		double step = 0.01;

		double clamped(double value) const { return std::clamp(value, minimum, std::max(minimum, maximum)); }
	};

	inline AnalogRange analogRange(const ActionDecl& decl)
	{
		AnalogRange range;
		range.minimum = decl.minimum.value_or(0.0);
		range.maximum = std::max(range.minimum, decl.maximum.value_or(std::max(range.minimum, 1.0)));
		range.step = decl.step && *decl.step > 0 ? *decl.step : (range.maximum > range.minimum ? (range.maximum - range.minimum) / 100 : 1.0);
		return range;
	}

	// Base of everything numbered inside a definition. Only the definition sets the id.
	class Element
	{
	public:
		Id id() const { return m_id; }

		QJsonObject extra;	// unknown keys of the element's JSON object (T-022)

	private:
		friend class Definition;
		friend struct ElementIds;	// pinsOf() numbers the derived pins of a block
		Id m_id = 0;
	};

	struct PinDecl : Element
	{
		QString name;
		QPoint position;		// grid point relative to the symbol origin
		QString designation;	// default terminal designation; empty = numbered from the device
		QString domain = QStringLiteral("electrical");	// Keys::kElectrical, logic, pneumatic, ... (01)
		QString busType;		// id of a bus type of the project; empty = a single conductor
		// Signal type of a logic pin (T-196, D-065 Q2): Keys::kBit, kInt or kReal; ignored on the other domains
		// (signalTypeOf()).
		QString signalType = QStringLiteral("bit");
	};

	// The signal type a pin carries: its signalType on a logic pin (bit when empty), empty on the other domains.
	inline QString signalTypeOf(const PinDecl& pin)
	{
		if (pin.domain != QLatin1String("logic"))
			return QString();
		return pin.signalType.isEmpty() ? QStringLiteral("bit") : pin.signalType;
	}

	// Side of the block symbol an outer pin sits on.
	enum class PinSide
	{
		Left,
		Right,
		Top,
		Bottom
	};

	// Where the outer pin of one port sits on the block symbol (01 rule 5).
	struct PinPlacement
	{
		PinSide side = PinSide::Left;
		int offset = 0;		// grid units along the side, from the top (left, right) or the left (top, bottom) corner
		QJsonObject extra;	// unknown keys (T-022)
	};

	// How a block looks where it is placed (01 BlockAppearance). The body is the rectangle (0, 0) to (width, height) in
	// grid units from the symbol origin (its top-left corner); each outer pin ends one grid outside the body, at its
	// side and offset. Ports without a placement are placed automatically (pinsOf()).
	struct BlockAppearance
	{
		QSize size{ 0, 0 };			// body in grid units; a side of 0 is sized from the ports
		LocalizedText title;		// shown on the body; empty = the definition's name
		LocalizedText description;
		QString image;				// id of a resource of the definition; empty = none
		std::map<Id, PinPlacement> pins;	// port instance id -> placement of its outer pin
		QJsonObject extra;			// unknown keys (T-022)

		bool empty() const
		{
			return size.width() == 0 && size.height() == 0 && title.empty() && description.empty() && image.isEmpty() && pins.empty()
				&& extra.isEmpty();
		}
	};

	// Binary data embedded in a definition, e.g. a block image (04 section 2). Kept inside the definition, so it stays
	// self-contained. The file reader refuses one above the I6 caps (ProjectFile.h).
	struct Resource
	{
		QString id;			// unique in the definition
		QString type;		// media type, e.g. "image/png"
		QByteArray data;
		QJsonObject extra;	// unknown keys (T-022)
	};

	// The contacts an article offers (C1): the contact mirror and erc.tooManyContacts compare them with the placed
	// ones. 0 = not stated.
	struct DeviceContacts
	{
		int no = 0;			// normally open auxiliary contacts
		int nc = 0;			// normally closed auxiliary contacts
		int main = 0;		// main (power) contacts
		QJsonObject extra;	// unknown keys (T-022)

		static constexpr int maxCount = 999;

		bool empty() const { return no == 0 && nc == 0 && main == 0 && extra.isEmpty(); }
	};

	// Article data of a device (C1, H1): what the BOM lists. Empty texts and counts of 0 are not written.
	struct DeviceArticle
	{
		QString manufacturer;
		QString orderNumber;
		QString description;
		DeviceContacts contacts;
		QJsonObject extra;	// unknown keys (T-022)

		bool empty() const { return manufacturer.isEmpty() && orderNumber.isEmpty() && description.isEmpty() && contacts.empty() && extra.isEmpty(); }
	};

	// Holds the tag. Coil and contacts of one relay are instances bound to the same device (rule 3).
	struct Device : Element
	{
		QString tag;
		// IEC 81346 aspects (D-045 Q1) without their sign: function `=` and location `+`. Empty = the sheet's.
		QString function;
		QString location;
		DeviceArticle article;
	};

	struct Wire : Element
	{
		std::vector<QPoint> points;	// polyline on the grid
	};

	// A named connection point on a sheet (01 Label, B3; T-099). Its point connects like a pin (rule 1): to a pin, a
	// wire point or the inside of a wire segment there. Labels of a known kind with the same name join their nets
	// within the block definition, across its sheets (Definition::nets(); D-045 Q9). The name is trimmed and
	// case-sensitive; edits refuse an empty one (edit.badLabelName).
	struct Label : Element
	{
		enum class Kind
		{
			Net,			// net label: joins the same-name nets of the block
			PageReference,	// page reference: the same, drawn as a sheet-to-sheet arrow; ERC wants a partner (T-108)
			Potential,		// global potential (PE, N, L1..L3): joins across the instance tree in compile (T-103)
			Unknown			// kind this app does not know: `raw` is kept, the label connects nothing and stays put
		};

		QString name;
		Kind kind = Kind::Net;
		QPoint position;	// grid point that connects
		int rotation = 0;	// degrees clockwise: 0, 90, 180, 270 (where the text goes)
		QJsonObject raw;	// Unknown only: the label's JSON object as read, without its id
	};

	// Static drawing on a sheet (B7, D-045 Q7; T-099): one symbol shape (line, polyline, rect, circle, arc, text, group,
	// image) in sheet grid units. No electrical meaning, no animation (rules are kept, not evaluated). The sheet's list
	// is the drawing order (first = bottom).
	struct Graphic : Element
	{
		SymbolShape shape;
	};

	class Instance : public Element
	{
	public:
		QUuid definition;			// may name a missing definition: the instance is then kept as a placeholder
		QPoint position;			// grid point of the symbol origin
		int rotation = 0;			// degrees clockwise on the sheet: 0, 90, 180, 270
		bool mirrored = false;		// symbol x flipped before rotating
		std::map<QString, ParameterValue> parameters;
		std::map<QString, ActionBinding> actions;	// replace the definition's default bindings
		std::map<QString, InstanceText> texts;		// symbol text field key -> moved or hidden (B4)
		std::map<QString, double> analogValues;		// starting value of an analog action (C3, T-180); absent: its minimum
		// T-221: the contacts of a pushbutton, switch or position switch (takesContactList()) in this one symbol, left to
		// right, true = normally open; empty = the definition's own. Project::definitionOf() gives the part these make.
		std::vector<bool> contacts;
		// T-234: the number of inputs of an AND, OR, NAND or NOR gate (takesInputCount()) in this one symbol; 0 = the
		// definition's own. Project::definitionOf() gives the part it makes.
		int inputs = 0;

		Id device() const { return m_device; }
		const std::map<Id, QString>& terminalOverrides() const { return m_terminalOverrides; }	// pin id -> designation
		// Restores saved overrides unchecked (file load); editing goes through Definition::setTerminalOverride.
		void restoreTerminalOverrides(const std::map<Id, QString>& overrides) { m_terminalOverrides = overrides; }

		// Grid point of a pin of this instance's definition.
		QPoint pinPosition(const PinDecl& pin) const
		{
			QPoint p = pin.position;
			if (mirrored)
				p.setX(-p.x());
			for (int turns = ((rotation / 90) % 4 + 4) % 4; turns > 0; --turns)
				p = QPoint(-p.y(), p.x());
			return position + p;
		}

	private:
		friend class Definition;
		Id m_device = 0;
		std::map<Id, QString> m_terminalOverrides;
	};

	// The title block layout of a sheet with paper (T-218): fixed layouts, chosen per project with an override per
	// sheet. File texts: "none", "compact", "iso".
	enum class TitleBlockStyle
	{
		None,		// no title block; the frame stays
		Compact,	// a full-width strip at the bottom (20 mm), optionally a header strip at the top (10 mm)
		Iso			// the ISO 7200-like 180 x 40 mm block in the bottom-right corner (the default of older files)
	};

	class Sheet : public Element
	{
	public:
		enum class Kind
		{
			Schematic,
			Unknown	// placeholder of a newer kind (T-069, A14); the data is in `raw`, the sheet has no content
		};

		QString name;
		Kind kind = Kind::Schematic;
		QJsonObject raw;	// Kind::Unknown only: the sheet's JSON object as read
		QString format = QStringLiteral("none");	// paper (D-045 Q3), isSheetFormat(); `none` = no paper, no frame
		QString function;					// IEC 81346 aspects of the sheet without their sign (`=`, `+`); its devices
		QString location;					// inherit them
		std::map<QString, QString> fields;	// custom title-block fields of the sheet: key -> text
		std::optional<TitleBlockStyle> titleBlock;	// T-218: overrides the project's layout; nullopt = the project's
		QString circuit;					// T-218: the circuit (current paths) the sheet shows, compact title block

		// The `kind` text of an unknown sheet, as in the file; empty for a schematic.
		QString unknownKind() const { return kind == Kind::Unknown ? raw.value(QStringLiteral("kind")).toString() : QString(); }

		const std::vector<Instance>& instances() const { return m_instances; }
		const std::vector<Wire>& wires() const { return m_wires; }
		const std::vector<Label>& labels() const { return m_labels; }
		const std::vector<Graphic>& graphics() const { return m_graphics; }	// drawing order

	private:
		friend class Definition;
		std::vector<Instance> m_instances;
		std::vector<Wire> m_wires;
		std::vector<Label> m_labels;
		std::vector<Graphic> m_graphics;
	};

	// A note on one revision of a definition (04 section 6), shown by the update dialog.
	struct ChangeNote
	{
		int revision = 1;
		LocalizedText text;
		QJsonObject extra;	// unknown keys (T-022)
	};

	// The library a definition was embedded from (01 rule 4, 04 section 2): its id, its name and the definition's
	// revision there. Never a path. Empty for a definition authored in this file.
	struct DefinitionOrigin
	{
		QUuid library;
		QString name;
		int revision = 0;	// 0 = not known
		QJsonObject extra;	// unknown keys (T-022)

		bool empty() const { return library.isNull() && name.isEmpty() && revision == 0 && extra.isEmpty(); }
	};

	// A pin is addressed as (instance id, pin id) (rule 7).
	struct PinRef
	{
		Id instance = 0;
		Id pin = 0;

		bool operator<(const PinRef& other) const { return std::tie(instance, pin) < std::tie(other.instance, other.pin); }
		bool operator==(const PinRef& other) const { return instance == other.instance && pin == other.pin; }
	};

	// Pins, wires and labels joined by the drawing of a block: by geometry on each sheet, and by label names across its
	// sheets (T-099). Derived, never stored (rule 2).
	struct Net
	{
		std::vector<PinRef> pins;
		std::vector<Id> wires;
		std::vector<Id> labels;
	};

	// A part (C++ behaviour, pins) or a block (sheets, devices). Refuses changes that break a hard invariant (rule 9).
	class CIRCUIT_SIMULATOR_API Definition
	{
	public:
		enum class Kind
		{
			Part,
			Block,
			Unknown	// placeholder of a newer kind (T-061); the data is in `raw`
		};

		explicit Definition(Kind kind, const QUuid& id = QUuid::createUuid())
			: m_id(id)
			, m_kind(kind)
		{}

		QUuid id() const { return m_id; }
		Kind kind() const { return m_kind; }

		LocalizedText name;
		std::vector<ParameterDecl> parameters;
		std::vector<ActionDecl> actions;
		QString tagLetter;	// a part with a tag letter creates a device when placed
		QString behaviour;	// part: key of the C++ behaviour
		QString drives;		// part: signal or action that drives the device command; empty = drives nothing
		QString category;			// key of the library category, e.g. "sources"
		LocalizedText categoryName;	// shown name of the category
		LocalizedText description;
		Symbols symbols;	// one symbol per standard; a block without one is drawn from its appearance
		BlockAppearance appearance;			// block only
		std::vector<Resource> resources;	// embedded images; ids unique
		QJsonObject extra;	// unknown keys (T-022), e.g. busTypes or variables of a newer version
		QJsonObject raw;	// Kind::Unknown only: the definition's JSON object as read (T-061)
		int revision = 1;	// content revision (04 section 6), >= 1; file.save bumps it for a changed definition
		std::vector<ChangeNote> changeNotes;	// at most one per revision; written sorted by revision
		DefinitionOrigin origin;				// empty = authored here
		bool locked = false;	// block only (T-085): body protected in the file, its sheets cannot be opened
		// Part only (T-162, D-058): this part is a contact variant of the part `variantOf` (the same contact with more
		// poles side by side, one symbol); null = none. A variant is not listed in the browser or the Insert tab; the
		// contact count of an instance swaps between the variants (edit.setContacts, edit/PartOperations.h).
		QUuid variantOf;

		// The `kind` text of an unknown definition, as in the file; empty for a part or block.
		QString unknownKind() const { return m_kind == Kind::Unknown ? raw.value(QStringLiteral("kind")).toString() : QString(); }

		// A library definition embedded here (it has an origin) is read-only: Transaction::commit refuses any change of
		// its content with edit.readOnlyDefinition (T-082, 01 rule 4). definition.makeLocal gives an editable copy.
		bool readOnly() const { return !origin.empty(); }

		// A copy of everything under another id (counter, content, revision, origin and extras included) with a new
		// stamp. Instances placing this definition are not touched.
		Definition withId(const QUuid& id) const
		{
			Definition copy = *this;
			copy.m_id = id;
			copy.touch();
			return copy;
		}

		const ParameterDecl* parameter(const QString& key) const;

		// Next number of the counter. Numbers are never reused.
		Id nextId() const { return m_nextId; }
		// Restores a saved counter; it only ever goes up.
		void setNextId(Id next)
		{
			m_nextId = std::max(m_nextId, next);
			touch();
		}

		// Content stamp (T-060): renewed by every member function that may change the definition, the non-const
		// accessors included, and copied with it. Stamps are unique across all definitions of the process, so an
		// equal stamp means equal pins, sheets and devices; the public fields (name, symbols, ...) do not renew it.
		// Not part of operator==. Transaction::commit renews it for a definition whose public fields changed, so a
		// committed edit always gives a new stamp (file.save compares them, T-069). It is not the library `revision`
		// above, which file.save, undo and redo set without renewing it.
		quint64 stamp() const { return m_stamp; }
		void renewStamp() { touch(); }

		// The add functions return the new id, or 0 when the change is refused.
		// `id` 0 takes the next number; any other id must not be in use in this definition.
		Id addPin(const PinDecl& pin, Id id = 0);			// part only
		// Replaces the pins of a part (T-106) with `pins` in that order: (id, pin) where id names one of its pins (that
		// pin keeps its id) or is 0 (a new pin, numbered from the counter in list order). Pins left out are removed.
		// Refused (false, nothing changed) for a block or unknown kind, an id that is no pin of the part or one listed
		// twice.
		bool setPins(const std::vector<std::pair<Id, PinDecl>>& pins);
		Id addSheet(const QString& name, Id id = 0);		// block only
		Id addDevice(const QString& tag, Id id = 0);		// block only
		Id addDevice(const Device& device, Id id = 0);		// block only; a copy of everything but the id
		Id addWire(Id sheet, const Wire& wire, Id id = 0);
		// addWire and addInstance are refused on a sheet of an unknown kind.
		// Refused when the instance carries a device that is not in this block.
		Id addInstance(Id sheet, const Instance& instance, Id id = 0);
		// A label or graphic on a sheet (T-099); refused on a sheet of an unknown kind like addWire. A graphic goes on top
		// (the end of the drawing order).
		Id addLabel(Id sheet, const Label& label, Id id = 0);
		Id addGraphic(Id sheet, const Graphic& graphic, Id id = 0);
		// Puts the graphics of `sheet` into the drawing order `order` (first = bottom). Refused unless `order` lists
		// every graphic of the sheet once.
		bool setGraphicOrder(Id sheet, const std::vector<Id>& order);
		// Removes a sheet (with its content), an instance, a wire, a label, a graphic, or a device no instance is bound to.
		bool remove(Id id);
		// Binds an instance to a device of this block; device 0 unbinds.
		bool setDevice(Id instance, Id device);

		// The declared pins of a part. Where the pins of an instance are meant, use pinsOf(), which covers blocks too.
		const std::vector<PinDecl>& pins() const { return m_pins; }
		const std::vector<Sheet>& sheets() const { return m_sheets; }
		const std::vector<Device>& devices() const { return m_devices; }

		// Lookup by id; nullptr when not found.
		const PinDecl* pin(Id id) const;
		const Sheet* sheet(Id id) const;
		const Device* device(Id id) const;
		const Instance* instance(Id id) const;
		const Wire* wire(Id id) const;
		const Label* label(Id id) const;
		const Graphic* graphic(Id id) const;
		Sheet* sheet(Id id);
		Device* device(Id id);
		Instance* instance(Id id);
		Wire* wire(Id id);
		Label* label(Id id);
		Graphic* graphic(Id id);
		// The sheet holding the instance, wire, label or graphic `element`; nullptr when none does.
		const Sheet* sheetOf(Id element) const;

		// Connectivity (rule 1): the nets of the block, by union-find over pins, wires and labels.
		// On each sheet, pins, wire points and label points connect on the same grid point; a point inside a segment
		// connects (T-junction); segments that only cross do not. Instances of missing definitions have no pins.
		// Across the block's sheets, labels of a known kind with the same name join (T-099, D-045 Q9): net labels, page
		// references and potentials share one name space here; potentials join across the instance tree in
		// compile (Compile.cpp, 03 section 2d). Nets come in the order of their first item: sheet by sheet, pins, then wires, then labels.
		std::vector<Net> nets(const Project& project) const;

		// Terminal designations (02 section 6) of the pins of every instance bound to `device`.
		// Override, else the pin's default, else for Contact parts numbered from the device: contact ordinal
		// (in instance id order) plus NO 3-4 / NC 1-2, or NO 7-8 / NC 5-6 when a timer coil drives the device.
		// A device whose drivers are all manual (isManualDriver: pushbutton, switch, position switch) numbers its
		// contact poles in order instead, NO and NC alike: 1-2, 3-4, 5-6 ...; its bound contacts continue the sequence
		// (T-216). A device with a coil keeps the ordinal scheme; fixed designations (main contacts 1-6, protection
		// devices, selector 1-4) are pin defaults and stay as they are.
		// Numbers that would collide with an override or default are skipped. Pins without a designation are left out.
		std::map<PinRef, QString> terminals(const Project& project, Id device) const;
		// Designation of one pin; empty when it has none.
		QString terminal(const Project& project, PinRef pin) const;
		// Overrides the designation of a pin. Refused when the pin is unknown or another pin of the same device
		// shows `designation`. An empty designation removes the override.
		bool setTerminalOverride(const Project& project, PinRef pin, const QString& designation);

	private:
		static quint64 newStamp();
		void touch() { m_stamp = newStamp(); }
		bool isUsed(Id id) const;
		Id claim(Id id);

		QUuid m_id;
		Kind m_kind;
		Id m_nextId = 1;
		std::vector<PinDecl> m_pins;
		std::vector<Sheet> m_sheets;
		std::vector<Device> m_devices;
		quint64 m_stamp = newStamp();
	};

	// The pins of `definition` as its instances show them; the pins of a placed instance are always these.
	//   - Part: its declared pins().
	//   - Block (01 rule 5): one pin per Port instance on its sheets, in instance id order. Id = the port instance id;
	//     name = its `name` parameter (empty: IN<n>, OUT<n> or IO<n> by direction, the lowest n no other port of the
	//     block shows); domain, bus type and signal type (T-196) from its parameters. The position comes from the appearance placement. A
	//     port without one is placed automatically: inputs left, outputs right, bidirectional ones at the bottom; evenly
	//     spaced on a side without placed pins, else on the first free grid offsets. A side of the body that is 0 in the
	//     appearance is sized from the ports: 2 grid per pin plus 2, at least 4, and beyond the farthest placed offset.
	//   - Unknown kind: none.
	CIRCUIT_SIMULATOR_API std::vector<PinDecl> pinsOf(const Project& project, const Definition& definition);
	// The pin `pin` of pinsOf(); nullopt when there is none.
	CIRCUIT_SIMULATOR_API std::optional<PinDecl> pinOf(const Project& project, const Definition& definition, Id pin);

	// Contact lists (T-221, Review 3 item 12): a pushbutton, switch or position switch whose instance lists its own
	// contacts (Instance::contacts) in the one symbol, 1 to kMaxContacts of them, each NO or NC; they all switch together.
	constexpr int kMaxContacts = 8;
	// A part that takes a contact list: a Contact part driven by hand (isManualDriver) whose pins are poles side by side,
	// pin 2k+1 at (2k, -2) and 2k+2 at (2k, 2) without designations, and that has a symbol. The main switch does not.
	CIRCUIT_SIMULATOR_API bool takesContactList(const Definition& part);
	// The contacts the part `part` has of its own: one per pole, each its normallyOpen default.
	CIRCUIT_SIMULATOR_API std::vector<bool> ownContacts(const Definition& part);
	// The contacts `instance` shows: its list, else those of its definition (`part`, the definition it names).
	CIRCUIT_SIMULATOR_API std::vector<bool> contactsOf(const Definition& part, const Instance& instance);
	// The part `part` with the contacts `contacts` (takesContactList(), 1..kMaxContacts): the same id, pins 1..2N in
	// poles 2 grid apart, the normallyOpen default of the first contact, a hidden text parameter contactTypes
	// ("no,nc,...") the Contact behaviour switches by, and every symbol redrawn: its operator and texts kept, a NO or NC
	// blade per contact (08 section 3.1), the dashed linkage to the last blade, the bounds grown by 2 per added pole.
	// Its blades and linkage move with the first contact's `closed` signal, so all of them show "operated" together.
	CIRCUIT_SIMULATOR_API Definition withContacts(const Definition& part, const std::vector<bool>& contacts);
	// The file and script texts of one contact: "no", "nc"; and back (nullopt for any other text).
	CIRCUIT_SIMULATOR_API QString contactTypeName(bool normallyOpen);
	CIRCUIT_SIMULATOR_API std::optional<bool> contactTypeOf(const QString& name);

	// Gate inputs (T-234, D-073, Review 4 item 11): an AND, OR, NAND or NOR gate whose instance sets its own number of
	// inputs (Instance::inputs), kMinInputs to kMaxInputs, in its one symbol.
	constexpr int kMinInputs = 2;
	constexpr int kMaxInputs = 8;
	// A part that takes an input count: a Gate part of kind and, or, nand or nor that has a symbol, whose pins are all
	// logic: its inputs IN1..INn (kMinInputs <= n <= kMaxInputs), INk at (-3, 2k - 3), and one output OUT. XOR ("=1")
	// and NOT do not.
	CIRCUIT_SIMULATOR_API bool takesInputCount(const Definition& part);
	// The inputs the part `part` has of its own (its IN pins); 0 when it takes no input count.
	CIRCUIT_SIMULATOR_API int ownInputs(const Definition& part);
	// The inputs `instance` shows: its count, else those of its definition (`part`, the definition it names); 0 when the
	// part takes no input count.
	CIRCUIT_SIMULATOR_API int inputsOf(const Definition& part, const Instance& instance);
	// The part `part` with `inputs` inputs (takesInputCount(), clamped to kMinInputs..kMaxInputs): the same id; the
	// inputs IN1..INn 2 grid apart down the left side, the ones it keeps with their own pin ids (so their wires stay), a
	// new INk with the id after the part's largest pin id, counted on from its own inputs (an AND's IN3 is pin 4, as on
	// the former 3-input variant); OUT kept. Every symbol is redrawn: the body rectangle (-2,-2)..(2, 2n - 2) and one
	// lead (-3, y)..(-2, y) per input, the bounds grown (or shrunk) by 2 per input; its other shapes and texts stay.
	CIRCUIT_SIMULATOR_API Definition withInputs(const Definition& part, int inputs);
	// The body size of a block as pinsOf() lays it out: the appearance size, a side of 0 sized from the ports.
	CIRCUIT_SIMULATOR_API QSize blockSize(const Project& project, const Definition& block);
	// The placement of every port's outer pin as pinsOf() lays it out, the automatic ones included (stored ones keep
	// their extras); ports only, in instance id order. Empty for a part or unknown kind.
	CIRCUIT_SIMULATOR_API std::map<Id, PinPlacement> pinPlacements(const Project& project, const Definition& block);
	// Default name of a new port of `direction` in `block`: IN<n>, OUT<n> or IO<n> with the lowest n no port of the
	// block shows (D-042).
	CIRCUIT_SIMULATOR_API QString freePortName(const Project& project, const Definition& block, const QString& direction);

	// Whether something of `definition` shows the resource `resource`: the appearance image, an image shape of a symbol
	// (groups included) or an image graphic of a sheet (T-099).
	CIRCUIT_SIMULATOR_API bool usesResource(const Definition& definition, const QString& resource);
	// The resources the image shapes of `shape` show: itself and those inside groups, in drawing order.
	CIRCUIT_SIMULATOR_API std::vector<QString> imageResources(const SymbolShape& shape);
	// Removes the resource `resource` of `definition` unless something still shows it (usesResource).
	CIRCUIT_SIMULATOR_API void dropUnusedResource(Definition& definition, const QString& resource);

	// A paper format name of a sheet (D-045 Q3): `none`, or A0 to A4 with `-portrait` or `-landscape`, e.g. "A3-landscape".
	CIRCUIT_SIMULATOR_API bool isSheetFormat(const QString& name);
	// The file text of a title block layout ("none", "compact", "iso") and back; nullopt for an unknown text.
	CIRCUIT_SIMULATOR_API QString titleBlockStyleName(TitleBlockStyle style);
	CIRCUIT_SIMULATOR_API std::optional<TitleBlockStyle> titleBlockStyleOf(const QString& name);

	// Field-wise equality of the model entities, all in one place (a transaction drops definitions it did not change).
	// Every field counts, the id counter and the order of the lists included.
	inline bool operator==(const ParameterChoice& a, const ParameterChoice& b)
	{
		return std::tie(a.value, a.label, a.extra) == std::tie(b.value, b.label, b.extra);
	}
	inline bool operator==(const ParameterDecl& a, const ParameterDecl& b)
	{
		return std::tie(a.key, a.defaultValue, a.exposure, a.label, a.unit, a.minimum, a.maximum, a.choices, a.type, a.tunable, a.format, a.extra)
			== std::tie(b.key, b.defaultValue, b.exposure, b.label, b.unit, b.minimum, b.maximum, b.choices, b.type, b.tunable, b.format, b.extra);
	}
	inline bool operator==(const ActionSource& a, const ActionSource& b)
	{
		return std::tie(a.kind, a.key, a.mode, a.extra, a.keyDown) == std::tie(b.kind, b.key, b.mode, b.extra, b.keyDown);
	}
	inline bool operator==(const ActionDecl& a, const ActionDecl& b)
	{
		return std::tie(a.key, a.defaultBinding, a.required, a.exposure, a.label, a.extra, a.type, a.minimum, a.maximum, a.step, a.unit)
			== std::tie(b.key, b.defaultBinding, b.required, b.exposure, b.label, b.extra, b.type, b.minimum, b.maximum, b.step, b.unit);
	}
	inline bool operator==(const PinDecl& a, const PinDecl& b)
	{
		return a.id() == b.id()
			&& std::tie(a.name, a.position, a.designation, a.domain, a.busType, a.signalType, a.extra)
				   == std::tie(b.name, b.position, b.designation, b.domain, b.busType, b.signalType, b.extra);
	}
	inline bool operator==(const PinPlacement& a, const PinPlacement& b)
	{
		return std::tie(a.side, a.offset, a.extra) == std::tie(b.side, b.offset, b.extra);
	}
	inline bool operator==(const BlockAppearance& a, const BlockAppearance& b)
	{
		return std::tie(a.size, a.title, a.description, a.image, a.pins, a.extra) == std::tie(b.size, b.title, b.description, b.image, b.pins, b.extra);
	}
	inline bool operator==(const Resource& a, const Resource& b)
	{
		return std::tie(a.id, a.type, a.data, a.extra) == std::tie(b.id, b.type, b.data, b.extra);
	}
	inline bool operator==(const DeviceContacts& a, const DeviceContacts& b)
	{
		return std::tie(a.no, a.nc, a.main, a.extra) == std::tie(b.no, b.nc, b.main, b.extra);
	}
	inline bool operator==(const DeviceArticle& a, const DeviceArticle& b)
	{
		return std::tie(a.manufacturer, a.orderNumber, a.description, a.contacts, a.extra)
			== std::tie(b.manufacturer, b.orderNumber, b.description, b.contacts, b.extra);
	}
	inline bool operator==(const Device& a, const Device& b)
	{
		return a.id() == b.id() && std::tie(a.tag, a.function, a.location, a.article, a.extra) == std::tie(b.tag, b.function, b.location, b.article, b.extra);
	}
	inline bool operator==(const Wire& a, const Wire& b)
	{
		return a.id() == b.id() && a.points == b.points && a.extra == b.extra;
	}
	inline bool operator==(const Instance& a, const Instance& b)
	{
		return a.id() == b.id() && a.device() == b.device() && a.terminalOverrides() == b.terminalOverrides()
			&& std::tie(a.definition, a.position, a.rotation, a.mirrored, a.parameters, a.actions, a.texts, a.extra, a.analogValues, a.contacts, a.inputs)
				   == std::tie(b.definition, b.position, b.rotation, b.mirrored, b.parameters, b.actions, b.texts, b.extra, b.analogValues, b.contacts, b.inputs);
	}
	inline bool operator==(const Label& a, const Label& b)
	{
		return a.id() == b.id() && std::tie(a.name, a.kind, a.position, a.rotation, a.raw, a.extra) == std::tie(b.name, b.kind, b.position, b.rotation, b.raw, b.extra);
	}
	inline bool operator==(const Graphic& a, const Graphic& b)
	{
		return a.id() == b.id() && a.shape == b.shape && a.extra == b.extra;
	}
	inline bool operator==(const Sheet& a, const Sheet& b)
	{
		return a.id() == b.id() && a.name == b.name && a.kind == b.kind && a.raw == b.raw && a.instances() == b.instances() && a.wires() == b.wires()
			&& a.labels() == b.labels() && a.graphics() == b.graphics()
			&& std::tie(a.format, a.function, a.location, a.fields, a.titleBlock, a.circuit, a.extra)
				   == std::tie(b.format, b.function, b.location, b.fields, b.titleBlock, b.circuit, b.extra);
	}
	inline bool operator==(const ChangeNote& a, const ChangeNote& b)
	{
		return std::tie(a.revision, a.text, a.extra) == std::tie(b.revision, b.text, b.extra);
	}
	inline bool operator==(const DefinitionOrigin& a, const DefinitionOrigin& b)
	{
		return std::tie(a.library, a.name, a.revision, a.extra) == std::tie(b.library, b.name, b.revision, b.extra);
	}
	inline bool operator==(const Definition& a, const Definition& b)
	{
		return a.id() == b.id() && a.kind() == b.kind() && a.nextId() == b.nextId() && a.pins() == b.pins() && a.sheets() == b.sheets()
			&& a.devices() == b.devices()
			&& std::tie(a.name, a.parameters, a.actions, a.tagLetter, a.behaviour, a.drives, a.category, a.categoryName, a.description,
						   a.symbols, a.appearance, a.resources, a.extra, a.raw, a.revision, a.changeNotes, a.origin, a.locked, a.variantOf)
				   == std::tie(b.name, b.parameters, b.actions, b.tagLetter, b.behaviour, b.drives, b.category, b.categoryName, b.description,
							   b.symbols, b.appearance, b.resources, b.extra, b.raw, b.revision, b.changeNotes, b.origin, b.locked, b.variantOf);
	}
}
