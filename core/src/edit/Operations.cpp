// @file Operations.cpp
// @brief Edit operations on a transaction.
#include "edit/Operations.h"

namespace CircuitSimulator
{
	namespace
	{
		void refuseUnknownElement(Transaction& transaction, Id id)
		{
			transaction.refuse(QStringLiteral("edit.unknownElement"), { QString::number(id) });
		}

		void refuseUnknownDefinition(Transaction& transaction, const QUuid& id)
		{
			transaction.refuse(QStringLiteral("edit.unknownDefinition"), { id.toString(QUuid::WithoutBraces) });
		}

		// The block to change; nullptr (refused with edit.unknownDefinition) when the project has no such definition.
		Definition* edited(Transaction& transaction, const QUuid& block)
		{
			Definition* target = transaction.edit(block);
			if (!target)
				refuseUnknownDefinition(transaction, block);
			return target;
		}

		// The instance in `block` to change, and the definition it places; nullptr (refused) when either is missing.
		std::pair<Instance*, const Definition*> placed(Transaction& transaction, const QUuid& block, Id instance)
		{
			Definition* target = edited(transaction, block);
			if (!target)
				return {};
			Instance* i = target->instance(instance);
			if (!i)
			{
				refuseUnknownElement(transaction, instance);
				return {};
			}
			const Definition* definition = transaction.project().definition(i->definition);
			if (!definition)
			{
				refuseUnknownDefinition(transaction, i->definition);	// a placeholder
				return {};
			}
			return { i, definition };
		}

		// Whether the definition declares `key` editable on the instance; refused otherwise.
		bool editable(Transaction& transaction, const QString& key, const Exposure* exposure)
		{
			if (!exposure)
				transaction.refuse(QStringLiteral("edit.unknownKey"), { key });
			else if (*exposure != Exposure::Editable)
				transaction.refuse(QStringLiteral("edit.notEditable"), { key });
			return exposure && *exposure == Exposure::Editable;
		}

		QString valueText(const ParameterValue& value)
		{
			if (const bool* on = std::get_if<bool>(&value))
				return *on ? QStringLiteral("true") : QStringLiteral("false");
			if (const double* number = std::get_if<double>(&value))
				return QString::number(*number);
			return std::get<QString>(value);
		}

		// Tag letter plus the lowest number no device of the block uses.
		QString freeTag(const Definition& block, const QString& letter)
		{
			for (int number = 1;; ++number)
			{
				const QString tag = letter + QString::number(number);
				if (std::none_of(block.devices().begin(), block.devices().end(),
								 [&tag](const Device& d) { return d.tag.compare(tag, Qt::CaseInsensitive) == 0; }))
					return tag;
			}
		}
	}

	Id placeInstance(Transaction& transaction, const QUuid& block, Id sheet, const Instance& instance)
	{
		if (instance.rotation % 90 != 0 || instance.rotation < 0 || instance.rotation > 270)
		{
			transaction.refuse(QStringLiteral("edit.badRotation"), { QString::number(instance.rotation) });
			return 0;
		}
		const Definition* placedDefinition = transaction.project().definition(instance.definition);
		if (!placedDefinition)
		{
			refuseUnknownDefinition(transaction, instance.definition);
			return 0;
		}
		Definition* target = edited(transaction, block);
		if (!target)
			return 0;
		if (!target->sheet(sheet) || (instance.device() != 0 && !target->device(instance.device())))
		{
			refuseUnknownElement(transaction, !target->sheet(sheet) ? sheet : instance.device());
			return 0;
		}
		const Id id = target->addInstance(sheet, instance);
		if (id != 0 && instance.device() == 0 && !placedDefinition->tagLetter.isEmpty())
			target->setDevice(id, target->addDevice(freeTag(*target, placedDefinition->tagLetter)));
		return id;
	}

	Id addWire(Transaction& transaction, const QUuid& block, Id sheet, const Wire& wire)
	{
		// D-037: at least two points, every segment horizontal or vertical.
		if (wire.points.size() < 2)
		{
			transaction.refuse(QStringLiteral("edit.wireTooShort"), { QString::number(wire.points.size()) });
			return 0;
		}
		for (std::size_t k = 1; k < wire.points.size(); ++k)
		{
			const QPoint& a = wire.points[k - 1];
			const QPoint& b = wire.points[k];
			if (a.x() != b.x() && a.y() != b.y())
			{
				transaction.refuse(QStringLiteral("edit.wireNotOrthogonal"),
								   { QString::number(a.x()), QString::number(a.y()), QString::number(b.x()), QString::number(b.y()) });
				return 0;
			}
		}
		Definition* target = edited(transaction, block);
		if (!target)
			return 0;
		if (!target->sheet(sheet))
		{
			refuseUnknownElement(transaction, sheet);
			return 0;
		}
		return target->addWire(sheet, wire);
	}

	bool deleteElement(Transaction& transaction, const QUuid& block, Id element)
	{
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		if (element != 0 && target->device(element))
			for (const Sheet& s : target->sheets())
				for (const Instance& i : s.instances())
					if (i.device() == element)
						target->setDevice(i.id(), 0);
		// The model's other refusal, a device in use, cannot happen after unbinding.
		if (target->remove(element))
			return true;
		refuseUnknownElement(transaction, element);
		return false;
	}

	bool bindToDevice(Transaction& transaction, const QUuid& block, Id instance, Id device)
	{
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		if (target->setDevice(instance, device))
			return true;
		refuseUnknownElement(transaction, target->instance(instance) ? device : instance);
		return false;
	}

	bool setTag(Transaction& transaction, const QUuid& block, Id device, const QString& tag)
	{
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		Device* d = target->device(device);
		if (!d)
		{
			refuseUnknownElement(transaction, device);
			return false;
		}
		d->tag = tag;
		return true;
	}

	bool setParameter(Transaction& transaction, const QUuid& block, Id instance, const QString& key,
					  const std::optional<ParameterValue>& value)
	{
		const auto [i, definition] = placed(transaction, block, instance);
		if (!definition)
			return false;
		const ParameterDecl* decl = definition->parameter(key);
		if (!editable(transaction, key, decl ? &decl->exposure : nullptr))
			return false;
		if (value && value->index() != decl->defaultValue.index())
		{
			transaction.refuse(QStringLiteral("edit.badParameterValue"), { key, valueText(*value) });
			return false;
		}
		if (value)
			i->parameters[key] = *value;
		else
			i->parameters.erase(key);
		return true;
	}

	bool setActionBinding(Transaction& transaction, const QUuid& block, Id instance, const QString& key,
						  const std::optional<ActionBinding>& binding)
	{
		const auto [i, definition] = placed(transaction, block, instance);
		if (!definition)
			return false;
		const auto decl = std::find_if(definition->actions.begin(), definition->actions.end(),
									   [&key](const ActionDecl& action) { return action.key == key; });
		if (!editable(transaction, key, decl != definition->actions.end() ? &decl->exposure : nullptr))
			return false;
		if (binding)
			i->actions[key] = *binding;
		else
			i->actions.erase(key);
		return true;
	}

	bool setTerminalOverride(Transaction& transaction, const QUuid& block, PinRef pin, const QString& designation)
	{
		const auto [i, definition] = placed(transaction, block, pin.instance);
		if (!definition)
			return false;
		if (!definition->pin(pin.pin))
		{
			refuseUnknownElement(transaction, pin.pin);
			return false;
		}
		Definition* target = transaction.edit(block);
		if (target->setTerminalOverride(transaction.project(), pin, designation))
			return true;
		const Device* device = target->device(i->device());
		transaction.refuse(QStringLiteral("edit.terminalCollision"), { designation, device ? device->tag : QString() });
		return false;
	}
}
