// @file Operations.cpp
// @brief Edit operations on a transaction.
#include "edit/Operations.h"

namespace CircuitSimulator
{
	namespace
	{
		// The instance in `block` to change, and the definition it places; nullptr when either is missing.
		std::pair<Instance*, const Definition*> placed(Transaction& transaction, const QUuid& block, Id instance)
		{
			Definition* target = transaction.edit(block);
			Instance* i = target ? target->instance(instance) : nullptr;
			const Definition* definition = i ? transaction.project().definition(i->definition) : nullptr;
			return { definition ? i : nullptr, definition };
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
		Definition* target = placedDefinition ? transaction.edit(block) : nullptr;
		if (!target)
			return 0;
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
		Definition* target = transaction.edit(block);
		return target ? target->addWire(sheet, wire) : 0;
	}

	bool deleteElement(Transaction& transaction, const QUuid& block, Id element)
	{
		Definition* target = transaction.edit(block);
		if (!target)
			return false;
		if (element != 0 && target->device(element))
			for (const Sheet& s : target->sheets())
				for (const Instance& i : s.instances())
					if (i.device() == element)
						target->setDevice(i.id(), 0);
		return target->remove(element);
	}

	bool bindToDevice(Transaction& transaction, const QUuid& block, Id instance, Id device)
	{
		Definition* target = transaction.edit(block);
		return target && target->setDevice(instance, device);
	}

	bool setTag(Transaction& transaction, const QUuid& block, Id device, const QString& tag)
	{
		Definition* target = transaction.edit(block);
		Device* d = target ? target->device(device) : nullptr;
		if (!d)
			return false;
		d->tag = tag;
		return true;
	}

	bool setParameter(Transaction& transaction, const QUuid& block, Id instance, const QString& key,
					  const std::optional<ParameterValue>& value)
	{
		const auto [i, definition] = placed(transaction, block, instance);
		const ParameterDecl* decl = definition ? definition->parameter(key) : nullptr;
		if (!decl || decl->exposure != Exposure::Editable || (value && value->index() != decl->defaultValue.index()))
			return false;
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
		if (decl == definition->actions.end() || decl->exposure != Exposure::Editable)
			return false;
		if (binding)
			i->actions[key] = *binding;
		else
			i->actions.erase(key);
		return true;
	}

	bool setTerminalOverride(Transaction& transaction, const QUuid& block, PinRef pin, const QString& designation)
	{
		Definition* target = transaction.edit(block);
		return target && target->setTerminalOverride(transaction.project(), pin, designation);
	}
}
