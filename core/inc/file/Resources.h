// @file Resources.h
// @brief The resources built into the library: standard library, examples and the MIT licence text (":/LICENSE", the
// repository's LICENSE; T-169) under ":/" (core/resources).
#pragma once

#include "CircuitSimulator_base.h"

namespace CircuitSimulator
{
	// Registers the library's resources (":/library/...", ":/examples/...", ":/LICENSE"). A static library does not
	// register them on its own; every program calls this once at start.
	CIRCUIT_SIMULATOR_API void initResources();
}
