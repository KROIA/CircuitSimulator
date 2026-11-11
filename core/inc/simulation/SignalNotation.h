// @file SignalNotation.h
// @brief Signal notation (03-simulation-engine, section 6): text such as `A1/Q2.13.i` to ids and back, on the document.
#pragma once

#include "model/Diagnostic.h"
#include "model/Project.h"
#include <tuple>

namespace CircuitSimulator
{
	// What a notation names, by ids. Bindings store this, so renaming never breaks them.
	// Fields the kind does not use are 0 or empty.
	struct SignalRef
	{
		enum class Kind
		{
			Potential,	// `Q1.13`, `Q1.13.u`: potential of the pin (instance, pin)
			Current,	// `Q1.13.i`: current into the pin (instance, pin)
			Command,	// `Q1.actuated`: command `name` of `device`
			Signal		// `Q1.on`, `Q1.13.closed`, `#17.on`: signal or action value `name` of the part `instance`
		};

		std::vector<Id> path;	// block instances from the root, `A1/` per level; empty = inside the root
		Kind kind = Kind::Signal;
		Id device = 0;
		Id instance = 0;
		Id pin = 0;
		QString name;

		bool operator==(const SignalRef& other) const
		{
			return std::tie(path, kind, device, instance, pin, name)
				== std::tie(other.path, other.kind, other.device, other.instance, other.pin, other.name);
		}
		bool operator<(const SignalRef& other) const
		{
			return std::tie(path, kind, device, instance, pin, name)
				< std::tie(other.path, other.kind, other.device, other.instance, other.pin, other.name);
		}
	};

	struct SignalLookup
	{
		SignalRef ref;
		std::vector<Diagnostic> diagnostics;	// one error when the text names nothing or more than one thing

		bool ok() const { return diagnostics.empty(); }
	};

	// Resolves `text` inside the block definition `root`. After the first dot the name is looked up as a
	// terminal, then as a device command, then as a signal of a part of the device. Names match case-insensitively
	// and a leading `-` of a tag is ignored (`-q1.13` = `Q1.13`, D-037); the ref carries the declared spelling.
	// Errors: "notation.unknownName" and "notation.ambiguousName", arguments (text, the name that failed).
	CIRCUIT_SIMULATOR_API SignalLookup signalFromText(const Project& project, const QUuid& root, const QString& text);

	// The shortest notation that resolves back to `ref`, in the stored spelling of tags and designations; empty when
	// there is none (unknown ids, or a pin without a terminal designation).
	CIRCUIT_SIMULATOR_API QString signalToText(const Project& project, const QUuid& root, const SignalRef& ref);
}
