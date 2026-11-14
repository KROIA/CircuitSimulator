// @file SheetContentOperations.cpp
// @brief Labels and graphics of a sheet (T-099): place, rename, add, change, drawing order.
#include "edit/SheetContentOperations.h"
#include <algorithm>
#include <functional>

namespace CircuitSimulator
{
	namespace
	{
		void refuseUnknownElement(Transaction& transaction, Id id)
		{
			transaction.refuse(QStringLiteral("edit.unknownElement"), { QString::number(id) });
		}

		// The block to change; nullptr (refused with edit.unknownDefinition) when the project has no such definition.
		Definition* edited(Transaction& transaction, const QUuid& block)
		{
			Definition* target = transaction.edit(block);
			if (!target)
				transaction.refuse(QStringLiteral("edit.unknownDefinition"), { block.toString(QUuid::WithoutBraces) });
			return target;
		}

		// The sheet of `block` to add to; nullptr after refusing a missing sheet or one of an unknown kind (T-069).
		const Sheet* editableSheet(Transaction& transaction, const Definition& block, Id sheet)
		{
			const Sheet* target = block.sheet(sheet);
			if (!target)
			{
				refuseUnknownElement(transaction, sheet);
				return nullptr;
			}
			if (target->kind != Sheet::Kind::Schematic)
			{
				transaction.refuse(QStringLiteral("edit.unsupportedSheet"), { QString::number(sheet), target->unknownKind() });
				return nullptr;
			}
			return target;
		}

		// A trimmed, not empty label name; nullopt after refusing (edit.badLabelName).
		std::optional<QString> labelName(Transaction& transaction, const QString& name)
		{
			const QString trimmed = name.trimmed();
			if (trimmed.isEmpty())
			{
				transaction.refuse(QStringLiteral("edit.badLabelName"), { name });
				return std::nullopt;
			}
			return trimmed;
		}

		bool hasResource(const Definition& block, const QString& id)
		{
			return std::any_of(block.resources.begin(), block.resources.end(), [&id](const Resource& r) { return r.id == id; });
		}

		// Embeds `image` (an empty id gets the lowest free image<n>) and lets the image shapes of `shape` without a
		// resource show it. False after refusing a taken id (edit.resourceIdTaken).
		bool embedImage(Transaction& transaction, Definition& block, SymbolShape& shape, const Resource& image)
		{
			Resource resource = image;
			if (resource.id.isEmpty())
			{
				for (int number = 1; resource.id.isEmpty(); ++number)
					if (!hasResource(block, QStringLiteral("image%1").arg(number)))
						resource.id = QStringLiteral("image%1").arg(number);
			}
			else if (hasResource(block, resource.id))
			{
				transaction.refuse(QStringLiteral("edit.resourceIdTaken"), { resource.id });
				return false;
			}
			block.resources.push_back(resource);
			const std::function<void(SymbolShape&)> show = [&](SymbolShape& s) {
				if (s.type == SymbolShape::Type::Image && s.resource.isEmpty())
					s.resource = resource.id;
				for (SymbolShape& child : s.shapes)
					show(child);
			};
			show(shape);
			return true;
		}

		// True when `shape` can be a graphic of `block`: every type known, every image resource present. Otherwise
		// refuses with edit.badShape (JSON pointer of the shape) or edit.unknownResource.
		bool checkShape(Transaction& transaction, const Definition& block, const SymbolShape& shape, const QString& pointer = QString())
		{
			if (shape.type == SymbolShape::Type::Unknown)
			{
				transaction.refuse(QStringLiteral("edit.badShape"), { pointer });
				return false;
			}
			if (shape.type == SymbolShape::Type::Image && !hasResource(block, shape.resource))
			{
				transaction.refuse(QStringLiteral("edit.unknownResource"), { shape.resource });
				return false;
			}
			for (std::size_t k = 0; k < shape.shapes.size(); ++k)
				if (!checkShape(transaction, block, shape.shapes[k], pointer + QStringLiteral("/shapes/%1").arg(k)))
					return false;
			return true;
		}

		// The shape with `image` embedded, checked; nullopt after refusing. On refusal the block is as before.
		std::optional<SymbolShape> preparedShape(Transaction& transaction, Definition& block, const SymbolShape& shape,
												 const std::optional<Resource>& image)
		{
			const std::vector<Resource> before = block.resources;
			SymbolShape prepared = shape;
			if ((image && !embedImage(transaction, block, prepared, *image)) || !checkShape(transaction, block, prepared))
			{
				block.resources = before;
				return std::nullopt;
			}
			return prepared;
		}
	}

	Id placeLabel(Transaction& transaction, const QUuid& block, Id sheet, const Label& label)
	{
		const std::optional<QString> name = labelName(transaction, label.name);
		if (!name)
			return 0;
		if (label.rotation != 0 && label.rotation != 90 && label.rotation != 180 && label.rotation != 270)
		{
			transaction.refuse(QStringLiteral("edit.badRotation"), { QString::number(label.rotation) });
			return 0;
		}
		Definition* target = edited(transaction, block);
		if (!target || !editableSheet(transaction, *target, sheet))
			return 0;
		Label placed = label;
		placed.name = *name;
		if (placed.kind == Label::Kind::Unknown)	// a new label always has a kind this app knows
			placed.kind = Label::Kind::Net;
		placed.raw = QJsonObject();
		return target->addLabel(sheet, placed);
	}

	bool renameLabel(Transaction& transaction, const QUuid& block, Id label, const QString& name)
	{
		const std::optional<QString> trimmed = labelName(transaction, name);
		if (!trimmed)
			return false;
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		Label* renamed = target->label(label);
		if (!renamed)
		{
			refuseUnknownElement(transaction, label);
			return false;
		}
		if (renamed->kind == Label::Kind::Unknown)
		{
			transaction.refuse(QStringLiteral("edit.unsupportedLabel"), { QString::number(label), renamed->raw.value(QStringLiteral("kind")).toString() });
			return false;
		}
		renamed->name = *trimmed;
		return true;
	}

	Id addGraphic(Transaction& transaction, const QUuid& block, Id sheet, const Graphic& graphic, const std::optional<Resource>& image)
	{
		Definition* target = edited(transaction, block);
		if (!target || !editableSheet(transaction, *target, sheet))
			return 0;
		const std::optional<SymbolShape> shape = preparedShape(transaction, *target, graphic.shape, image);
		if (!shape)
			return 0;
		Graphic added = graphic;
		added.shape = *shape;
		return target->addGraphic(sheet, added);
	}

	bool setGraphic(Transaction& transaction, const QUuid& block, Id graphic, const SymbolShape& shape, const std::optional<Resource>& image)
	{
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		if (!target->graphic(graphic))
		{
			refuseUnknownElement(transaction, graphic);
			return false;
		}
		const std::optional<SymbolShape> prepared = preparedShape(transaction, *target, shape, image);
		if (!prepared)
			return false;
		Graphic* changed = target->graphic(graphic);
		const std::vector<QString> old = imageResources(changed->shape);
		changed->shape = *prepared;
		for (const QString& resource : old)
			dropUnusedResource(*target, resource);
		return true;
	}

	bool setGraphicOrder(Transaction& transaction, const QUuid& block, const std::vector<Id>& graphics, GraphicOrder to)
	{
		if (graphics.empty())
		{
			transaction.refuse(QStringLiteral("edit.noElements"));
			return false;
		}
		Definition* target = edited(transaction, block);
		if (!target)
			return false;
		const Sheet* sheet = nullptr;
		for (Id id : graphics)
		{
			if (!target->graphic(id))
			{
				refuseUnknownElement(transaction, id);
				return false;
			}
			const Sheet* of = target->sheetOf(id);
			if (sheet && of != sheet)
			{
				transaction.refuse(QStringLiteral("edit.notMovable"), { QString::number(id) });
				return false;
			}
			sheet = of;
		}
		if (sheet->kind != Sheet::Kind::Schematic)
		{
			transaction.refuse(QStringLiteral("edit.unsupportedSheet"), { QString::number(sheet->id()), sheet->unknownKind() });
			return false;
		}
		const auto listed = [&graphics](Id id) { return std::find(graphics.begin(), graphics.end(), id) != graphics.end(); };
		std::vector<Id> order;
		for (const Graphic& graphic : sheet->graphics())
			order.push_back(graphic.id());
		switch (to)
		{
			case GraphicOrder::Front:
				(void)std::stable_partition(order.begin(), order.end(), [&listed](Id id) { return !listed(id); });
				break;
			case GraphicOrder::Back:
				(void)std::stable_partition(order.begin(), order.end(), listed);
				break;
			case GraphicOrder::Forward:
				// From the top down: a listed graphic swaps with the unlisted one above it.
				for (std::size_t k = order.size(); k-- > 1;)
					if (listed(order[k - 1]) && !listed(order[k]))
					{
						const Id unlisted = order[k];
						std::size_t first = k - 1;
						while (first > 0 && listed(order[first - 1]))
							--first;
						std::move_backward(order.begin() + std::ptrdiff_t(first), order.begin() + std::ptrdiff_t(k), order.begin() + std::ptrdiff_t(k + 1));
						order[first] = unlisted;
						k = first + 1;
					}
				break;
			case GraphicOrder::Backward:
				// From the bottom up: a listed graphic swaps with the unlisted one below it.
				for (std::size_t k = 0; k + 1 < order.size(); ++k)
					if (listed(order[k + 1]) && !listed(order[k]))
					{
						const Id unlisted = order[k];
						std::size_t last = k + 1;
						while (last + 1 < order.size() && listed(order[last + 1]))
							++last;
						std::move(order.begin() + std::ptrdiff_t(k + 1), order.begin() + std::ptrdiff_t(last + 1), order.begin() + std::ptrdiff_t(k));
						order[last] = unlisted;
						k = last;
					}
				break;
		}
		return target->setGraphicOrder(sheet->id(), order);
	}
}
