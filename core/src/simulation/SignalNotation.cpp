// @file SignalNotation.cpp
// @brief Signal notation: text to ids and back (03-simulation-engine, section 6).
#include "simulation/SignalNotation.h"

namespace CircuitSimulator
{
	namespace
	{
		const QString kActuated = QStringLiteral("actuated");	// the one device command for now (02 section 5)

		// ponytail: signal names per behaviour key copied from 02 section 1; read them from the behaviours once they
		// declare them (T-015, T-016).
		bool behaviourHasSignal(const QString& behaviour, const QString& name)
		{
			static const std::map<QString, QStringList> signalsOf = {
				{ QStringLiteral("Source"), { QStringLiteral("tripped") } },
				{ QStringLiteral("Contact"), { QStringLiteral("closed") } },
				{ QStringLiteral("Coil"), { QStringLiteral("on"), QStringLiteral("output"), QStringLiteral("progress") } },
				{ QStringLiteral("Load"), { QStringLiteral("on"), QStringLiteral("warning") } },
				{ QStringLiteral("Motor3"), { QStringLiteral("on"), QStringLiteral("speed"), QStringLiteral("mode"), QStringLiteral("warning") } },
			};
			const auto it = signalsOf.find(behaviour);
			return it != signalsOf.end() && it->second.contains(name);
		}

		// The signals of a part are its behaviour's signals and its action values (03 section 6).
		bool hasSignal(const Project& project, const Instance& instance, const QString& name)
		{
			const Definition* part = project.definition(instance.definition);
			if (!part || part->kind() != Definition::Kind::Part)
				return false;
			if (behaviourHasSignal(part->behaviour, name))
				return true;
			return std::any_of(part->actions.begin(), part->actions.end(), [&name](const ActionDecl& action) { return action.key == name; });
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
			const Definition* definition = project.definition(instance.definition);
			return definition && definition->kind() == Definition::Kind::Block;
		}

		// The block instances inside `scope` that one level of a path (`A1` or `#5`) names.
		std::vector<const Instance*> blockInstances(const Project& project, const Definition& scope, const QString& name)
		{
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
						if (device->tag == name && isBlock(project, instance))
							found.push_back(&instance);
			return found;
		}

		// Designation of the first pin of a part that has one; empty when none has.
		QString firstTerminal(const Project& project, const Definition& scope, const Instance& part)
		{
			if (const Definition* definition = project.definition(part.definition))
				for (const PinDecl& pin : definition->pins())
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
		const QString& owner = names[0];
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
			if (const Definition* definition = project.definition(numbered->definition))
				for (const PinDecl& pin : definition->pins())
					terminals[{ numbered->id(), pin.id() }] = scope->terminal(project, { numbered->id(), pin.id() });
		}
		else
		{
			std::vector<Id> tagged;
			for (const Device& candidate : scope->devices())
				if (candidate.tag == owner)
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

		// 1. Terminal: its potential, `.u`, `.i`, or a signal of the part that owns it.
		std::vector<PinRef> pins;
		for (const auto& [pin, designation] : terminals)
			if (!designation.isEmpty() && designation == name)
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
			if (names.size() == 2 || names[2] == QLatin1String("u") || names[2] == QLatin1String("i"))
			{
				result.ref.kind = names.size() == 3 && names[2] == QLatin1String("i") ? SignalRef::Kind::Current : SignalRef::Kind::Potential;
				result.ref.pin = pins.front().pin;
				return result;
			}
			if (!hasSignal(project, *scope->instance(pins.front().instance), names[2]))
				return fail(names[2], {});
			result.ref.kind = SignalRef::Kind::Signal;
			result.ref.name = names[2];
			return result;
		}
		if (names.size() == 3)
			return fail(name, {});

		// 2. Device command.
		if (device != 0 && name == kActuated)
		{
			result.ref.kind = SignalRef::Kind::Command;
			result.ref.device = device;
			result.ref.name = name;
			return result;
		}

		// 3. Signal of a part of the device.
		std::vector<Id> owners;
		for (const Instance* part : parts)
			if (hasSignal(project, *part, name))
				owners.push_back(part->id());
		if (owners.size() != 1)
			return fail(name, owners);
		result.ref.kind = SignalRef::Kind::Signal;
		result.ref.instance = owners.front();
		result.ref.name = name;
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
			scope = project.definition(block->definition);
		}
		if (!scope)
			return {};

		// Candidates from short to long; the first that resolves back to `ref` wins.
		QStringList candidates;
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
				if (ref.kind == SignalRef::Kind::Signal)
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
}
