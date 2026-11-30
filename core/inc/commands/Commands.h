// @file Commands.h
// @brief Module commands: registry, commands, queries, project session (undo stack, mode).
//
// Include rule (06-ui-layout, section 6): may include model, file, edit, simulation, render (page export, T-110);
// Qt Core and Gui; the ScriptHost engine (ScriptEngine, ScriptMethod, ScriptExtension; not ScriptHostWidgets), D-065 Q12.
#pragma once

#include "commands/CliRun.h"
#include "commands/CommandRegistry.h"
#include "commands/Grading.h"
#include "commands/InstancePaths.h"
#include "commands/ProjectSession.h"
#include "commands/ScenarioRunner.h"
#include "commands/ScriptFrontEnd.h"
#include "commands/StimulusFile.h"

namespace CircuitSimulator
{
}
