// @file ScriptFrontEnd.h
// @brief The ScriptHost front end of the command registry (05-editor-architecture section 10, T-202, D-065 Q9/Q12):
// one script method per command, named by its id, taking one object argument; method groups for the sandbox.
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/CommandRegistry.h"
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QVariant>
#include <functional>
#include <vector>

namespace ScriptHost
{
	class ScriptEngine;
}

namespace CircuitSimulator
{
	// The method groups of the sandbox (Q12). ScriptEngine::setMethodGroupEnabled switches a whole group.
	namespace ScriptGroup
	{
		inline const QString read = QStringLiteral("read");		// Query commands (read-only methods)
		inline const QString edit = QStringLiteral("edit");		// everything else that is neither sim nor files
		inline const QString sim = QStringLiteral("sim");		// sim.* and trace.* (the run and its recording)
		inline const QString files = QStringLiteral("files");	// every command that writes a file; off in tests (Q12)
	}

	// The group of a command: files when its name after the dot starts with "save" or "export" (file.save,
	// file.saveAs, file.exportPdf, report.export, trace.exportCsv, sim.saveRecording, library.export, scope.export,
	// phasor.export); else read for a Query; else sim for sim.* and trace.*; else edit.
	CIRCUIT_SIMULATOR_API QString scriptGroupOf(const CommandInfo& info);

	// The JSON schema of the command's one object argument: {"type": "object", "properties": {...}, "required": [...]}
	// with a JSON type per ArgumentInfo::Type (Value: boolean|number|string; Element: integer|string; Elements: array,
	// integer or string; Points, Point, Binding, Records: array; Record: object) and the description.
	CIRCUIT_SIMULATOR_API QJsonObject scriptSchemaOf(const CommandInfo& info);

	// A command result's data as the script sees it: bool, number, text, list and map as JSON; a QPoint or QPointF as
	// [x, y]; a QUuid as its text; an invalid QVariant as null; anything else as its text (QVariant::toString), or null.
	CIRCUIT_SIMULATOR_API QJsonValue toScriptValue(const QVariant& value);

	// The text of a failed command for the script's exception: the diagnostic lines (diagnosticLine) joined by "; ".
	CIRCUIT_SIMULATOR_API QString scriptErrorText(const CommandResult& result);

	// Runs one command for the script; a ScenarioRunner passes its private context, a macro the user's session.
	using ScriptCommandRunner = std::function<CommandResult(const QString& id, const QVariantMap& arguments)>;

	// Registers one method per command on `engine`: the command id as the name (ScriptMethod::fromSchema with
	// scriptSchemaOf), the description, scriptGroupOf as the group, read-only for a Query. The handler converts the
	// arguments (QJsonObject::toVariantMap), runs the command through `run` and returns toScriptValue(data); a failed
	// command throws a script error with scriptErrorText, so the script stops at that line unless it catches it.
	// A command whose id is not a valid method name (ScriptMethod::isValidName) is skipped and returned.
	CIRCUIT_SIMULATOR_API QStringList installScriptMethods(ScriptHost::ScriptEngine& engine, const std::vector<CommandInfo>& commands, ScriptCommandRunner run);
}
