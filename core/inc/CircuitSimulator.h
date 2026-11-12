// @file CircuitSimulator.h
// @brief Main public header for the library.
//
// Include this single header to access the entire public API.
// Add your own public headers inside USER_SECTION 2 so that
// consumers only need `#include "CircuitSimulator.h"`.
#pragma once

/// USER_SECTION_START 1

/// USER_SECTION_END

#include "CircuitSimulator_info.h"

/// USER_SECTION_START 2
#include "model/Model.h"
#include "file/File.h"
#include "edit/Edit.h"
#include "simulation/Simulation.h"
#include "commands/Commands.h"
#include "render/Render.h"
#include "ui/Ui.h"
/// USER_SECTION_END