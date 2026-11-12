// @file Fragment.cpp
// @brief Clipboard fragments: build one from a selection, write and read it with the project file format.
#include "file/Fragment.h"
#include "file/ProjectFile.h"
#include <algorithm>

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
		for (const Sheet& from : source->sheets())
		{
			for (const Instance& instance : from.instances())
				if (listed(elements, instance.id()))
					instances.push_back(&instance);
			for (const Wire& wire : from.wires())
				if (listed(elements, wire.id()))
					wires.push_back(&wire);
			if (sheet == 0 && (!instances.empty() || !wires.empty()))
				sheet = root.addSheet(from.name, from.id());
		}
		if (sheet == 0)
			return Project();

		Project fragment;
		// Devices first: an instance may only be bound to a device of its block. Ids stay as in the source block.
		for (const Instance* instance : instances)
			if (const Device* device = source->device(instance->device()); device && !root.device(device->id()))
			{
				root.addDevice(device->tag, device->id());
				root.device(device->id())->extra = device->extra;
			}
		for (const Instance* instance : instances)
		{
			root.addInstance(sheet, *instance, instance->id());
			addNeeded(project, instance->definition, fragment);
		}
		for (const Wire* wire : wires)
			root.addWire(sheet, *wire, wire->id());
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
		return anchor;
	}
}
