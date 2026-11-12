// @file Definition.h
// @brief Definitions (parts and blocks) with their pins, parameters, actions, sheets, instances, wires and devices.
//
// Domain model: 01-domain-model.md; definition format: 02-definition-format.md sections 1-6.
// UI metadata (labels, units, ranges, choices, category, description) per 02 sections 3, 4 and 8; symbols per 02
// section 7 (Symbol.h). Buses, variables, block appearance and formulas come with their milestone.
//
// Unknown content (T-022): every object the file reader parses keeps the keys it does not know in `extra` (a newer
// app version or a plug-in wrote them); the writer merges them back, known keys win. An empty `extra` costs one null
// pointer. The extras belong to their element: deleting the element drops them, a C++ copy of the element (so any
// future duplicate or paste that copies it) carries them along. An element created new (placed, drawn, or the second
// piece of a wire split by a placed pin) starts without extras.
// Unknown kind (T-061, 04 section 5): a definition whose `kind` this app does not know keeps its whole JSON object in
// `raw` and is written back unchanged. Only its id is read; it has no pins, sheets or devices and cannot be edited.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Symbol.h"
#include <QPoint>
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

	// A literal parameter value in the base unit. Formulas come with M3.
	using ParameterValue = std::variant<bool, double, QString>;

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

	struct ParameterDecl
	{
		QString key;
		ParameterValue defaultValue;
		Exposure exposure = Exposure::Editable;
		LocalizedText label;
		QString unit;					// base unit symbol shown with the value ("V", "s"); empty = none
		std::optional<double> minimum;	// numbers only; nullopt = unbounded
		std::optional<double> maximum;
		std::vector<ParameterChoice> choices;	// suggested values; other values stay allowed
		QJsonObject extra;						// unknown keys (T-022)
	};

	// One source of a boolean action. Variable sources come with M3, analog actions with M5.
	struct ActionSource
	{
		enum class Kind
		{
			Mouse,	// left mouse button on the symbol
			Key,	// a key
			Device	// the command of the instance's own device
		};
		enum class Mode
		{
			Hold,	// on while pressed
			Toggle	// every press flips it
		};

		Kind kind = Kind::Device;
		QString key;			// Key only: key sequence text, e.g. "F5"
		Mode mode = Mode::Hold;	// Mouse and Key only
		QJsonObject extra;		// unknown keys (T-022)
	};

	// The sources of one action; the action is on while any source is on.
	using ActionBinding = std::vector<ActionSource>;

	struct ActionDecl
	{
		QString key;
		ActionBinding defaultBinding;
		bool required = false;	// an instance without a source is an ERC error
		Exposure exposure = Exposure::Editable;
		LocalizedText label;
		QJsonObject extra;	// unknown keys (T-022)
	};

	// Base of everything numbered inside a definition. Only the definition sets the id.
	class Element
	{
	public:
		Id id() const { return m_id; }

		QJsonObject extra;	// unknown keys of the element's JSON object (T-022)

	private:
		friend class Definition;
		Id m_id = 0;
	};

	struct PinDecl : Element
	{
		QString name;
		QPoint position;		// grid point relative to the symbol origin
		QString designation;	// default terminal designation; empty = numbered from the device
	};

	// Holds the tag. Coil and contacts of one relay are instances bound to the same device (rule 3).
	struct Device : Element
	{
		QString tag;
	};

	struct Wire : Element
	{
		std::vector<QPoint> points;	// polyline on the grid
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

	class Sheet : public Element
	{
	public:
		QString name;

		const std::vector<Instance>& instances() const { return m_instances; }
		const std::vector<Wire>& wires() const { return m_wires; }

	private:
		friend class Definition;
		std::vector<Instance> m_instances;
		std::vector<Wire> m_wires;
	};

	// A pin is addressed as (instance id, pin id) (rule 7).
	struct PinRef
	{
		Id instance = 0;
		Id pin = 0;

		bool operator<(const PinRef& other) const { return std::tie(instance, pin) < std::tie(other.instance, other.pin); }
		bool operator==(const PinRef& other) const { return instance == other.instance && pin == other.pin; }
	};

	// Pins and wires joined by the drawing of one sheet. Derived, never stored (rule 2).
	struct Net
	{
		std::vector<PinRef> pins;
		std::vector<Id> wires;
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
		QJsonObject extra;	// unknown keys (T-022), e.g. busTypes or variables of a newer version
		QJsonObject raw;	// Kind::Unknown only: the definition's JSON object as read (T-061)

		// The `kind` text of an unknown definition, as in the file; empty for a part or block.
		QString unknownKind() const { return m_kind == Kind::Unknown ? raw.value(QStringLiteral("kind")).toString() : QString(); }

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
		// Not part of operator==.
		quint64 revision() const { return m_revision; }

		// The add functions return the new id, or 0 when the change is refused.
		// `id` 0 takes the next number; any other id must not be in use in this definition.
		Id addPin(const PinDecl& pin, Id id = 0);			// part only
		Id addSheet(const QString& name, Id id = 0);		// block only
		Id addDevice(const QString& tag, Id id = 0);		// block only
		Id addWire(Id sheet, const Wire& wire, Id id = 0);
		// Refused when the instance carries a device that is not in this block.
		Id addInstance(Id sheet, const Instance& instance, Id id = 0);
		// Removes a sheet (with its content), an instance, a wire, or a device no instance is bound to.
		bool remove(Id id);
		// Binds an instance to a device of this block; device 0 unbinds.
		bool setDevice(Id instance, Id device);

		const std::vector<PinDecl>& pins() const { return m_pins; }
		const std::vector<Sheet>& sheets() const { return m_sheets; }
		const std::vector<Device>& devices() const { return m_devices; }

		// Lookup by id; nullptr when not found.
		const PinDecl* pin(Id id) const;
		const Sheet* sheet(Id id) const;
		const Device* device(Id id) const;
		const Instance* instance(Id id) const;
		const Wire* wire(Id id) const;
		Sheet* sheet(Id id);
		Device* device(Id id);
		Instance* instance(Id id);
		Wire* wire(Id id);

		// Connectivity (rule 1): the nets of every sheet, by union-find over pins and wires.
		// Pins and wire points connect on the same grid point; a point inside a segment connects (T-junction);
		// segments that only cross do not. Instances of missing definitions have no pins.
		std::vector<Net> nets(const Project& project) const;

		// Terminal designations (02 section 6) of the pins of every instance bound to `device`.
		// Override, else the pin's default, else for Contact parts numbered from the device: contact ordinal
		// (in instance id order) plus NO 3-4 / NC 1-2, or NO 7-8 / NC 5-6 when a timer coil drives the device.
		// Ordinals that would collide with an override or default are skipped. Pins without a designation are left out.
		std::map<PinRef, QString> terminals(const Project& project, Id device) const;
		// Designation of one pin; empty when it has none.
		QString terminal(const Project& project, PinRef pin) const;
		// Overrides the designation of a pin. Refused when the pin is unknown or another pin of the same device
		// shows `designation`. An empty designation removes the override.
		bool setTerminalOverride(const Project& project, PinRef pin, const QString& designation);

	private:
		static quint64 newRevision();
		void touch() { m_revision = newRevision(); }
		bool isUsed(Id id) const;
		Id claim(Id id);

		QUuid m_id;
		Kind m_kind;
		Id m_nextId = 1;
		std::vector<PinDecl> m_pins;
		std::vector<Sheet> m_sheets;
		std::vector<Device> m_devices;
		quint64 m_revision = newRevision();
	};

	// Field-wise equality of the model entities, all in one place (a transaction drops definitions it did not change).
	// Every field counts, the id counter and the order of the lists included.
	inline bool operator==(const ParameterChoice& a, const ParameterChoice& b)
	{
		return std::tie(a.value, a.label, a.extra) == std::tie(b.value, b.label, b.extra);
	}
	inline bool operator==(const ParameterDecl& a, const ParameterDecl& b)
	{
		return std::tie(a.key, a.defaultValue, a.exposure, a.label, a.unit, a.minimum, a.maximum, a.choices, a.extra)
			== std::tie(b.key, b.defaultValue, b.exposure, b.label, b.unit, b.minimum, b.maximum, b.choices, b.extra);
	}
	inline bool operator==(const ActionSource& a, const ActionSource& b)
	{
		return std::tie(a.kind, a.key, a.mode, a.extra) == std::tie(b.kind, b.key, b.mode, b.extra);
	}
	inline bool operator==(const ActionDecl& a, const ActionDecl& b)
	{
		return std::tie(a.key, a.defaultBinding, a.required, a.exposure, a.label, a.extra)
			== std::tie(b.key, b.defaultBinding, b.required, b.exposure, b.label, b.extra);
	}
	inline bool operator==(const PinDecl& a, const PinDecl& b)
	{
		return a.id() == b.id() && std::tie(a.name, a.position, a.designation, a.extra) == std::tie(b.name, b.position, b.designation, b.extra);
	}
	inline bool operator==(const Device& a, const Device& b)
	{
		return a.id() == b.id() && a.tag == b.tag && a.extra == b.extra;
	}
	inline bool operator==(const Wire& a, const Wire& b)
	{
		return a.id() == b.id() && a.points == b.points && a.extra == b.extra;
	}
	inline bool operator==(const Instance& a, const Instance& b)
	{
		return a.id() == b.id() && a.device() == b.device() && a.terminalOverrides() == b.terminalOverrides()
			&& std::tie(a.definition, a.position, a.rotation, a.mirrored, a.parameters, a.actions, a.texts, a.extra)
				   == std::tie(b.definition, b.position, b.rotation, b.mirrored, b.parameters, b.actions, b.texts, b.extra);
	}
	inline bool operator==(const Sheet& a, const Sheet& b)
	{
		return a.id() == b.id() && a.name == b.name && a.instances() == b.instances() && a.wires() == b.wires() && a.extra == b.extra;
	}
	inline bool operator==(const Definition& a, const Definition& b)
	{
		return a.id() == b.id() && a.kind() == b.kind() && a.nextId() == b.nextId() && a.pins() == b.pins() && a.sheets() == b.sheets()
			&& a.devices() == b.devices()
			&& std::tie(a.name, a.parameters, a.actions, a.tagLetter, a.behaviour, a.drives, a.category, a.categoryName, a.description,
						   a.symbols, a.extra, a.raw)
				   == std::tie(b.name, b.parameters, b.actions, b.tagLetter, b.behaviour, b.drives, b.category, b.categoryName, b.description,
							   b.symbols, b.extra, b.raw);
	}
}
