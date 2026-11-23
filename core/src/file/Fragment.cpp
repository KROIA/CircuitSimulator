// @file Fragment.cpp
// @brief Clipboard fragments: build one from a selection, write and read it with the project file format.
#include "file/Fragment.h"
#include "file/ProjectFile.h"
#include <algorithm>
#include <cmath>
#include <functional>

namespace CircuitSimulator
{
	namespace
	{
		// Adds `definition` of `project` to `fragment`, with the definitions its sheets place; a missing one is left out.
		void addNeeded(const Project& project, const QUuid& definition, Project& fragment)
		{
			const Definition* source = project.definition(definition);
			if (!source || fragment.definition(definition))
				return;
			fragment.addDefinition(*source);
			for (const Sheet& sheet : source->sheets())
				for (const Instance& instance : sheet.instances())
					addNeeded(project, instance.definition, fragment);
		}

		bool listed(const std::vector<Id>& elements, Id id)
		{
			return std::find(elements.begin(), elements.end(), id) != elements.end();
		}
	}

	Project makeFragment(const Project& project, const QUuid& block, const std::vector<Id>& elements)
	{
		const Definition* source = project.definition(block);
		if (!source || source->kind() != Definition::Kind::Block)
			return Project();
		Definition root(Definition::Kind::Block);
		Id sheet = 0;
		std::vector<const Instance*> instances;
		std::vector<const Wire*> wires;
		std::vector<const Label*> labels;
		std::vector<const Graphic*> graphics;	// in drawing order
		for (const Sheet& from : source->sheets())
		{
			for (const Instance& instance : from.instances())
				if (listed(elements, instance.id()))
					instances.push_back(&instance);
			for (const Wire& wire : from.wires())
				if (listed(elements, wire.id()))
					wires.push_back(&wire);
			for (const Label& label : from.labels())
				if (listed(elements, label.id()))
					labels.push_back(&label);
			for (const Graphic& graphic : from.graphics())
				if (listed(elements, graphic.id()))
					graphics.push_back(&graphic);
			if (sheet == 0 && (!instances.empty() || !wires.empty() || !labels.empty() || !graphics.empty()))
				sheet = root.addSheet(from.name, from.id());
		}
		if (sheet == 0)
			return Project();

		Project fragment;
		// Devices first: an instance may only be bound to a device of its block. Ids stay as in the source block; aspects,
		// article and extras travel with them (T-095).
		for (const Instance* instance : instances)
			if (const Device* device = source->device(instance->device()); device && !root.device(device->id()))
				root.addDevice(*device, device->id());
		for (const Instance* instance : instances)
		{
			root.addInstance(sheet, *instance, instance->id());
			addNeeded(project, instance->definition, fragment);
		}
		for (const Wire* wire : wires)
			root.addWire(sheet, *wire, wire->id());
		for (const Label* label : labels)
			root.addLabel(sheet, *label, label->id());
		// Graphics with the resources their images show (T-099).
		for (const Graphic* graphic : graphics)
		{
			root.addGraphic(sheet, *graphic, graphic->id());
			for (const QString& id : imageResources(graphic->shape))
			{
				const auto has = [&id](const Resource& r) { return r.id == id; };
				const auto from = std::find_if(source->resources.begin(), source->resources.end(), has);
				if (from != source->resources.end() && std::none_of(root.resources.begin(), root.resources.end(), has))
					root.resources.push_back(*from);
			}
		}
		root.setNextId(source->nextId());
		fragment.root = root.id();
		fragment.addDefinition(root);
		return fragment;
	}

	QByteArray writeFragment(const Project& project, const QUuid& block, const std::vector<Id>& elements)
	{
		const Project fragment = makeFragment(project, block, elements);
		return fragment.root.isNull() ? QByteArray() : writeProject(fragment);
	}

	bool readFragment(const QByteArray& json, Project& fragment, Diagnostic& error)
	{
		Project read;
		if (!readProject(json, read, error))
			return false;
		if (!fragmentSheet(read))
		{
			error = Diagnostic();
			error.source = Diagnostic::Source::File;
			error.code = QStringLiteral("file.invalid");
			error.arguments = QStringList{ QStringLiteral("/root") };
			return false;
		}
		fragment = std::move(read);
		return true;
	}

	const Sheet* fragmentSheet(const Project& fragment)
	{
		const Definition* root = fragment.definition(fragment.root);
		return root && root->kind() == Definition::Kind::Block && !root->sheets().empty() ? &root->sheets().front() : nullptr;
	}

	std::optional<QPoint> fragmentAnchor(const Project& fragment)
	{
		const Sheet* sheet = fragmentSheet(fragment);
		if (!sheet)
			return std::nullopt;
		std::optional<QPoint> anchor;
		const auto unite = [&anchor](const QPoint& point) {
			anchor = anchor ? QPoint(std::min(anchor->x(), point.x()), std::min(anchor->y(), point.y())) : point;
		};
		for (const Instance& instance : sheet->instances())
			unite(instance.position);
		for (const Wire& wire : sheet->wires())
			for (const QPoint& point : wire.points)
				unite(point);
		for (const Label& label : sheet->labels())
			unite(label.position);
		const std::function<void(const SymbolShape&)> uniteShape = [&](const SymbolShape& shape) {
			const auto floored = [](const QPointF& p) { return QPoint(int(std::floor(p.x())), int(std::floor(p.y()))); };
			for (const QPointF& point : shape.points)
				unite(floored(point));
			if (shape.type == SymbolShape::Type::Text || shape.type == SymbolShape::Type::Circle || shape.type == SymbolShape::Type::Arc)
				unite(floored(shape.position));
			for (const SymbolShape& child : shape.shapes)
				uniteShape(child);
		};
		for (const Graphic& graphic : sheet->graphics())
			uniteShape(graphic.shape);
		return anchor;
	}
}
