// @file SignalNotation.cpp
// @brief Signal notation: text to ids and back (03-simulation-engine, section 6).
#include "simulation/SignalNotation.h"
#include "simulation/Compile.h"
#include "simulation/Measurements.h"
#include "model/Binding.h"
#include "model/Keys.h"
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		// Names match case-insensitively (D-037).
		bool same(const QString& a, const QString& b)
		{
			return a.compare(b, Qt::CaseInsensitive) == 0;
		}

		// A leading `-` (EPLAN device prefix, `-Q1`) is accepted and ignored (D-037).
		QString withoutPrefix(const QString& name)
		{
			return name.startsWith(QLatin1Char('-')) ? name.mid(1) : name;
		}

		// The signals of a part are its behaviour's signals and its action values (03 section 6).
		// Returns the declared spelling of `name`; empty when the part has no such signal.
		QString signalName(const Project& project, const Instance& instance, const QString& name)
		{
			const Definition* part = project.definitionOf(instance);
			if (!part || part->kind() != Definition::Kind::Part)
				return {};
			if (const QStringList* declared = behaviourSignals(part->behaviour))
				for (const QString& signal : *declared)
					if (same(signal, name))
						return signal;
			for (const ActionDecl& action : part->actions)
				if (same(action.key, name))
					return action.key;
			return {};
		}

		// The measurement quantity `name` names for `instance` (T-176), lower-case: p, q, s, pf and i need a part with pins,
		// u a part with exactly two; `afterTerminal` (`K1.A1.p`) takes p, q, s and pf only (`.u` and `.i` there are the
		// terminal's potential and current). Logic pins are not measured (T-197): a part with logic pins only has no
		// quantity. Empty when it names none.
		QString measureName(const Project& project, const Instance& instance, const QString& name, bool afterTerminal)
		{
			const QString quantity = measurementName(name);
			const Definition* part = project.definitionOf(instance);
			if (quantity.isEmpty() || !part || part->kind() != Definition::Kind::Part)
				return {};
			const std::vector<PinDecl> decls = pinsOf(project, *part);
			const std::size_t pins = decls.size();
			if (std::all_of(decls.begin(), decls.end(), [](const PinDecl& pin) { return pin.domain == Keys::kLogic; }))
				return {};
			const bool pinQuantity = quantity == MeasureNames::kU || quantity == MeasureNames::kI;
			if (pins == 0 || (afterTerminal && pinQuantity) || (quantity == MeasureNames::kU && pins != 2))
				return {};
			return quantity;
		}

		// The pin of `instance` is a logic pin (T-196).
		bool isLogicPin(const Project& project, const Instance& instance, Id pin)
		{
			const Definition* part = project.definitionOf(instance);
			if (!part)
				return false;
			for (const PinDecl& decl : pinsOf(project, *part))
				if (decl.id() == pin)
					return decl.domain == Keys::kLogic;
			return false;
		}

		// `#17` -> 17; 0 when the rest is not a number.
		Id number(const QString& name)
		{
			bool ok = false;
			const uint value = name.mid(1).toUInt(&ok);
			return ok ? Id(value) : 0;
		}

		bool isBlock(const Project& project, const Instance& instance)
		{
			const Definition* definition = project.definitionOf(instance);
			return definition && definition->kind() == Definition::Kind::Block;
		}

		// The block instances inside `scope` that one level of a path (`A1`, `-A1` or `#5`) names.
		std::vector<const Instance*> blockInstances(const Project& project, const Definition& scope, const QString& level)
		{
			const QString name = withoutPrefix(level);
			std::vector<const Instance*> found;
			if (name.startsWith(QLatin1Char('#')))
			{
				const Instance* numbered = scope.instance(number(name));
				if (numbered && isBlock(project, *numbered))
					found.push_back(numbered);
				return found;
			}
			for (const Sheet& sheet : scope.sheets())
				for (const Instance& instance : sheet.instances())
					if (const Device* device = scope.device(instance.device()))
						if (same(device->tag, name) && isBlock(project, instance))
							found.push_back(&instance);
			return found;
		}

		// The block definition at `path` below `root`; nullptr when an id is no instance of the block it is looked up in.
		const Definition* definitionAt(const Project& project, const QUuid& root, const std::vector<Id>& path)
		{
			const Definition* scope = project.definition(root);
			for (Id id : path)
			{
				const Instance* block = scope ? scope->instance(id) : nullptr;
				scope = block ? project.definitionOf(*block) : nullptr;
			}
			return scope;
		}

		// The net (Definition::nets()) of the wire or label `element` (T-232); nullptr for a label of an unknown kind or
		// anything else.
		const Net* netOf(const std::vector<Net>& nets, const Definition& scope, Id element)
		{
			const Label* label = scope.label(element);
			if (!scope.wire(element) && (!label || label->kind == Label::Kind::Unknown))
				return nullptr;
			for (const Net& net : nets)
				if (std::find(net.wires.begin(), net.wires.end(), element) != net.wires.end()
					|| std::find(net.labels.begin(), net.labels.end(), element) != net.labels.end())
					return &net;
			return nullptr;
		}

		// The net labels (Label::Kind::Net) of `net`, by id.
		std::vector<const Label*> netLabels(const Definition& scope, const Net& net)
		{
			std::vector<Id> ids = net.labels;
			std::sort(ids.begin(), ids.end());
			std::vector<const Label*> found;
			for (Id id : ids)
				if (const Label* label = scope.label(id); label && label->kind == Label::Kind::Net)
					found.push_back(label);
			return found;
		}

		// The element netSignal() names `net` by: its first net label, else its first wire, else `element`.
		Id netElement(const Definition& scope, const Net& net, Id element)
		{
			const std::vector<const Label*> labels = netLabels(scope, net);
			if (!labels.empty())
				return labels.front()->id();
			if (!net.wires.empty())
				return *std::min_element(net.wires.begin(), net.wires.end());
			return element;
		}

		// Designation of the first pin of a part that has one; empty when none has.
		QString firstTerminal(const Project& project, const Definition& scope, const Instance& part)
		{
			if (const Definition* definition = project.definitionOf(part))
				for (const PinDecl& pin : pinsOf(project, *definition))
				{
					const QString designation = scope.terminal(project, { part.id(), pin.id() });
					if (!designation.isEmpty())
						return designation;
				}
			return {};
		}
	}

	SignalLookup signalFromText(const Project& project, const QUuid& root, const QString& text)
	{
		SignalLookup result;
		const Definition* scope = project.definition(root);

		// One error that names the failing part of the text. More than one candidate makes it ambiguous.
		auto fail = [&](const QString& name, const std::vector<Id>& candidates)
		{
			Diagnostic error;
			error.code = candidates.size() > 1 ? QStringLiteral("notation.ambiguousName") : QStringLiteral("notation.unknownName");
			error.arguments = QStringList{ text, name };
			error.source = Diagnostic::Source::Compile;
			const QUuid where = scope ? scope->id() : root;
			if (candidates.size() > 1)
				for (Id candidate : candidates)
					error.locations.push_back({ where, candidate, {} });
			else
				error.locations.push_back({ where, 0, {} });
			SignalLookup failed;
			failed.diagnostics.push_back(error);
			return failed;
		};
		if (!scope)
			return fail(text, {});

		// A net (T-232): `@NAME` or `@#17`, after the block levels; the rest of the text is the name.
		const qsizetype at = text.indexOf(QLatin1Char('@'));
		if (at == 0 || (at > 0 && text[at - 1] == QLatin1Char('/')))
		{
			const QStringList netLevels = at == 0 ? QStringList() : text.left(at - 1).split(QLatin1Char('/'));
			for (const QString& level : netLevels)
			{
				const std::vector<const Instance*> found = blockInstances(project, *scope, level);
				if (found.size() != 1)
				{
					std::vector<Id> candidates;
					for (const Instance* instance : found)
						candidates.push_back(instance->id());
					return fail(level, candidates);
				}
				result.ref.path.push_back(found.front()->id());
				scope = project.definition(found.front()->definition);
				if (!scope)
					return fail(level, {});
			}
			const QString name = text.mid(at + 1).trimmed();
			Id element = 0;
			if (name.startsWith(QLatin1Char('#')) && number(name) != 0)
				element = number(name);
			else
			{
				// Net labels of that name: exactly, else case-insensitively (one spelling).
				std::vector<const Label*> exact;
				std::vector<const Label*> loose;
				for (const Sheet& sheet : scope->sheets())
					for (const Label& label : sheet.labels())
						if (label.kind == Label::Kind::Net)
						{
							if (label.name.trimmed() == name)
								exact.push_back(&label);
							else if (same(label.name.trimmed(), name))
								loose.push_back(&label);
						}
				const std::vector<const Label*>& named = exact.empty() ? loose : exact;
				QStringList spellings;
				for (const Label* label : named)
					if (!spellings.contains(label->name.trimmed()))
						spellings.append(label->name.trimmed());
				if (spellings.size() != 1)
				{
					std::vector<Id> candidates;
					for (const Label* label : named)
						candidates.push_back(label->id());
					return fail(name, candidates);
				}
				element = named.front()->id();
			}
			const std::optional<SignalRef> net = netSignal(project, root, result.ref.path, element);
			if (!net)
				return fail(name, {});
			result.ref = *net;
			return result;
		}

		QStringList levels = text.split(QLatin1Char('/'));
		const QStringList names = levels.takeLast().split(QLatin1Char('.'));
		for (const QString& level : levels)
		{
			const std::vector<const Instance*> found = blockInstances(project, *scope, level);
			if (found.size() != 1)
			{
				std::vector<Id> candidates;
				for (const Instance* instance : found)
					candidates.push_back(instance->id());
				return fail(level, candidates);
			}
			result.ref.path.push_back(found.front()->id());
			scope = project.definition(found.front()->definition);
		}
		if (names.size() < 2 || names.size() > 3)
			return fail(text, {});

		// The owner: a device by its tag, or a part by its number.
		const QString owner = withoutPrefix(names[0]);
		const QString& name = names[1];
		Id device = 0;
		std::vector<const Instance*> parts;
		std::map<PinRef, QString> terminals;
		if (owner.startsWith(QLatin1Char('#')))
		{
			const Instance* numbered = scope->instance(number(owner));
			if (!numbered)
				return fail(owner, {});
			parts.push_back(numbered);
			if (const Definition* definition = project.definitionOf(*numbered))
				for (const PinDecl& pin : pinsOf(project, *definition))
					terminals[{ numbered->id(), pin.id() }] = scope->terminal(project, { numbered->id(), pin.id() });
		}
		else
		{
			std::vector<Id> tagged;
			for (const Device& candidate : scope->devices())
				if (same(candidate.tag, owner))
					tagged.push_back(candidate.id());
			if (tagged.size() != 1)
				return fail(owner, tagged);
			device = tagged.front();
			for (const Sheet& sheet : scope->sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.device() == device)
						parts.push_back(&instance);
			terminals = scope->terminals(project, device);
		}

		// 1. Terminal: its potential, `.u`, `.i`, or a signal of the part that owns it. A logic terminal (T-197) names its
		// net value (`G1.OUT`, kind Potential); `.u`, `.i` and measurements do not apply to it.
		std::vector<PinRef> pins;
		for (const auto& [pin, designation] : terminals)
			if (!designation.isEmpty() && same(designation, name))
				pins.push_back(pin);
		if (pins.size() > 1)
		{
			std::vector<Id> candidates;
			for (const PinRef& pin : pins)
				candidates.push_back(pin.instance);
			return fail(name, candidates);
		}
		if (pins.size() == 1)
		{
			result.ref.instance = pins.front().instance;
			const Instance& holder = *scope->instance(pins.front().instance);
			const bool logic = isLogicPin(project, holder, pins.front().pin);
			if (names.size() == 2 || same(names[2], QStringLiteral("u")) || same(names[2], QStringLiteral("i")))
			{
				if (logic && names.size() == 3)
					return fail(names[2], {});
				result.ref.kind = names.size() == 3 && same(names[2], QStringLiteral("i")) ? SignalRef::Kind::Current : SignalRef::Kind::Potential;
				result.ref.pin = pins.front().pin;
				return result;
			}
			const QString signal = signalName(project, holder, names[2]);
			if (!signal.isEmpty())
			{
				result.ref.kind = SignalRef::Kind::Signal;
				result.ref.name = signal;
				return result;
			}
			const QString quantity = logic ? QString() : measureName(project, holder, names[2], true);
			if (quantity.isEmpty())
				return fail(names[2], {});
			result.ref.kind = SignalRef::Kind::Measure;
			result.ref.name = quantity;
			return result;
		}
		if (names.size() == 3)
			return fail(name, {});

		// 2. Device command.
		if (device != 0 && same(name, Keys::kActuated))
		{
			result.ref.kind = SignalRef::Kind::Command;
			result.ref.device = device;
			result.ref.name = Keys::kActuated;
			return result;
		}

		// 3. Signal of a part of the device.
		std::vector<Id> owners;
		QString signal;
		for (const Instance* part : parts)
		{
			const QString declared = signalName(project, *part, name);
			if (!declared.isEmpty())
			{
				owners.push_back(part->id());
				signal = declared;
			}
		}
		// Contacts linked to a pushbutton or switch (T-162) share its tag and its signals: the part that drives the
		// device (the pushbutton) answers for the tag, so S1.switchManual stays the button.
		if (owners.size() > 1)
		{
			std::vector<Id> drivers;
			for (Id id : owners)
				if (const Instance* part = scope->instance(id); part && project.definitionOf(*part) && isDriver(*project.definitionOf(*part)))
					drivers.push_back(id);
			if (drivers.size() == 1)
			{
				owners = drivers;
				signal = signalName(project, *scope->instance(drivers.front()), name);
			}
		}
		if (owners.empty())
		{
			// 4. Measurement quantity (T-176, D-060 Q8) of the one part of the device with pins.
			QString quantity;
			for (const Instance* part : parts)
			{
				const QString measured = measureName(project, *part, name, false);
				if (!measured.isEmpty())
				{
					owners.push_back(part->id());
					quantity = measured;
				}
			}
			if (owners.size() != 1)
				return fail(name, owners);
			result.ref.kind = SignalRef::Kind::Measure;
			result.ref.instance = owners.front();
			result.ref.name = quantity;
			return result;
		}
		if (owners.size() != 1)
			return fail(name, owners);
		result.ref.kind = SignalRef::Kind::Signal;
		result.ref.instance = owners.front();
		result.ref.name = signal;
		return result;
	}

	QString signalToText(const Project& project, const QUuid& root, const SignalRef& ref)
	{
		const Definition* scope = project.definition(root);
		QString prefix;
		for (Id id : ref.path)
		{
			const Instance* block = scope ? scope->instance(id) : nullptr;
			if (!block)
				return {};
			const Device* device = scope->device(block->device());
			const bool byTag = device && !device->tag.isEmpty()
				&& blockInstances(project, *scope, device->tag) == std::vector<const Instance*>{ block };
			prefix += (byTag ? device->tag : QLatin1Char('#') + QString::number(id)) + QLatin1Char('/');
			scope = project.definitionOf(*block);
		}
		if (!scope)
			return {};

		// Candidates from short to long; the first that resolves back to `ref` wins.
		QStringList candidates;
		if (ref.kind == SignalRef::Kind::Net)
		{
			// T-232: by the net's first net label, else the element; any text that resolves to the same net will do.
			const std::vector<Net> nets = scope->nets(project);
			const Net* net = netOf(nets, *scope, ref.instance);
			if (!net)
				return {};
			for (const Label* label : netLabels(*scope, *net))
				candidates << QLatin1Char('@') + label->name.trimmed();
			candidates << QStringLiteral("@#") + QString::number(ref.instance);
			for (const QString& candidate : candidates)
			{
				const SignalLookup back = signalFromText(project, root, prefix + candidate);
				if (back.ok() && back.ref.kind == SignalRef::Kind::Net && back.ref.path == ref.path && netOf(nets, *scope, back.ref.instance) == net)
					return prefix + candidate;
			}
			return {};
		}
		if (ref.kind == SignalRef::Kind::Command)
		{
			if (const Device* device = scope->device(ref.device))
				candidates << device->tag + QLatin1Char('.') + ref.name;
		}
		else if (const Instance* part = scope->instance(ref.instance))
		{
			QStringList owners;
			if (const Device* device = scope->device(part->device()))
				owners << device->tag;
			owners << QLatin1Char('#') + QString::number(part->id());
			for (const QString& owner : owners)
			{
				if (ref.kind == SignalRef::Kind::Signal || ref.kind == SignalRef::Kind::Measure)
				{
					candidates << owner + QLatin1Char('.') + ref.name;
					const QString terminal = firstTerminal(project, *scope, *part);
					if (!terminal.isEmpty())
						candidates << owner + QLatin1Char('.') + terminal + QLatin1Char('.') + ref.name;
				}
				else
				{
					candidates << owner + QLatin1Char('.') + scope->terminal(project, { part->id(), ref.pin })
						+ (ref.kind == SignalRef::Kind::Current ? QStringLiteral(".i") : QString());
				}
			}
		}
		for (const QString& candidate : candidates)
		{
			const SignalLookup back = signalFromText(project, root, prefix + candidate);
			if (back.ok() && back.ref == ref)
				return prefix + candidate;
		}
		return {};
	}

	std::optional<SignalRef> netSignal(const Project& project, const QUuid& root, const std::vector<Id>& path, Id element)
	{
		const Definition* scope = definitionAt(project, root, path);
		if (!scope || scope->kind() != Definition::Kind::Block)
			return std::nullopt;
		const std::vector<Net> nets = scope->nets(project);
		const Net* net = netOf(nets, *scope, element);
		if (!net)
			return std::nullopt;
		SignalRef ref;
		ref.path = path;
		ref.kind = SignalRef::Kind::Net;
		ref.instance = netElement(*scope, *net, element);
		return ref;
	}

	bool scopeable(const Project& project, const QUuid& root, const SignalRef& ref)
	{
		if (ref.kind == SignalRef::Kind::Current || ref.kind == SignalRef::Kind::Measure)
			return false;
		const Definition* scope = definitionAt(project, root, ref.path);
		if (!scope)
			return false;
		if (ref.kind == SignalRef::Kind::Net)
		{
			// T-232: a logic net, by its first pin (a Port by its domain and bus); a bus net or a net without pins is not.
			const std::vector<Net> nets = scope->nets(project);
			const Net* net = netOf(nets, *scope, ref.instance);
			if (!net || net->pins.empty())
				return false;
			const PinRef& first = net->pins.front();
			const Instance* holder = scope->instance(first.instance);
			const Definition* part = holder ? project.definitionOf(*holder) : nullptr;
			if (!part)
				return false;
			std::optional<PinDecl> pin;
			if (part->kind() == Definition::Kind::Part && part->behaviour == Keys::kPort)
				pin = pinOf(project, *scope, first.instance);	// the block's pin of that port: its domain and bus
			else
				pin = pinOf(project, *part, first.pin);
			return pin && pin->domain == Keys::kLogic && pin->busType.isEmpty();
		}
		if (ref.kind == SignalRef::Kind::Command)
			return scope->device(ref.device) != nullptr;	// `actuated`: a boolean
		const Instance* instance = scope->instance(ref.instance);
		const Definition* part = instance ? project.definitionOf(*instance) : nullptr;
		if (!part)
			return false;
		if (ref.kind == SignalRef::Kind::Potential)
		{
			const std::optional<PinDecl> pin = pinOf(project, *part, ref.pin);
			return pin && pin->domain == Keys::kLogic;	// a logic pin's net; an electrical potential is analog
		}
		if (part->kind() != Definition::Kind::Part)
			return false;
		if (const QStringList* declared = behaviourSignals(part->behaviour))
			if (declared->contains(ref.name, Qt::CaseInsensitive))
				return !behaviourSignalAnalog(part->behaviour, ref.name);
		for (const ActionDecl& action : part->actions)
			if (same(action.key, ref.name))
				return action.type == ActionType::Boolean;
		return false;
	}
}
