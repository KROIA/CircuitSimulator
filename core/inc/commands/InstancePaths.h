// @file InstancePaths.h
// @brief Instance paths of a block definition from the project's root and their short text (T-075; moved here from
// ui/SheetView.h by T-087 so that query.find can use them).
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include "simulation/Compile.h"
#include <QString>
#include <QUuid>
#include <vector>

namespace CircuitSimulator
{
	// Every path from the project's root to an instance of `definition`, in walk order (depth-first; the instances of a
	// block in id order, as the compiler and query.whereUsed walk). Empty for the root and for a definition the root
	// does not reach. A block already open on the walk is not entered again.
	CIRCUIT_SIMULATOR_API std::vector<InstancePath> instancePathsOf(const Project& project, const QUuid& definition);
	// The short form of an instance path: the instances' tags (else "#<id>") joined by "/", e.g. "A1/A3".
	CIRCUIT_SIMULATOR_API QString instancePathText(const Project& project, const InstancePath& path);
}
