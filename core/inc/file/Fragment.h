// @file Fragment.h
// @brief Clipboard fragments (B8, 04 section 11): instances, wires, the devices they use and the definitions they need,
// in the project file format.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Diagnostic.h"
#include "model/Project.h"
#include <QByteArray>
#include <QPoint>
#include <optional>

namespace CircuitSimulator
{
	// The MIME type of a fragment on the system clipboard, so it pastes into another sheet, project or app instance.
	inline const char* const kFragmentMimeType = "application/x-circuitsimulator+json";

	// A fragment is a project without an id whose root block (a new UUID) has one sheet. The sheet holds copies of the
	// copied instances, wires, labels and graphics (in drawing order) with their ids, extras and device bindings; the root
	// block holds the devices they are bound to and the resources the graphics' images show (T-099); the project holds
	// every definition they place (blocks with the definitions they use). Unknown keys (`extra`) travel with the copies.
	// Instances of a definition the project lacks stay placeholders.

	// The fragment of `elements` (instances, wires, labels and graphics of any sheet of `block`; other ids are left out). Empty
	// (null root) when `block` is not a block of the project or none of the elements is found.
	CIRCUIT_SIMULATOR_API Project makeFragment(const Project& project, const QUuid& block, const std::vector<Id>& elements);
	// makeFragment written as JSON text (writeProject); empty when the fragment is empty.
	CIRCUIT_SIMULATOR_API QByteArray writeFragment(const Project& project, const QUuid& block, const std::vector<Id>& elements);
	// readProject, then the fragment's shape: a root block with at least one sheet (else file.invalid at "/root").
	CIRCUIT_SIMULATOR_API bool readFragment(const QByteArray& json, Project& fragment, Diagnostic& error);

	// The sheet of the fragment's root block that holds its content; nullptr for a project that is no fragment.
	CIRCUIT_SIMULATOR_API const Sheet* fragmentSheet(const Project& fragment);
	// The top-left corner of the fragment: the smallest x and y of its instance origins, wire points, label points and
	// graphic points (shape points and the centres and positions of circles, arcs and texts, rounded down). Paste puts it
	// at the target point. nullopt for an empty fragment.
	CIRCUIT_SIMULATOR_API std::optional<QPoint> fragmentAnchor(const Project& fragment);
}
