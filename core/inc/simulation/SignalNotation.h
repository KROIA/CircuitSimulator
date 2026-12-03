// @file SignalNotation.h
// @brief Signal notation (03-simulation-engine, section 6): text such as `A1/Q2.13.i` to ids and back, on the document.
#pragma once

#include "model/Diagnostic.h"
#include "model/Project.h"
#include <optional>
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
			Signal,		// `Q1.on`, `Q1.13.closed`, `#17.on`: signal or action value `name` of the part `instance`
			Measure,	// `M1.p`, `K1.A1.p`, `#17.u` (T-176): quantity `name` (p q s pf u i) of the part `instance`, derived from the solution
			Net			// `@SIG`, `@#17` (T-232): the net of the wire or label `instance` (netSignal() picks which one)
		};

		std::vector<Id> path;	// block instances from the root, `A1/` per level; empty = inside the root
		Kind kind = Kind::Signal;
		Id device = 0;
		Id instance = 0;
		Id pin = 0;
		QString name;

		// Sampled from the solution (potential, pin current, measurement) rather than set by a behaviour: recorded only when
		// added as a trace (Simulation::addTrace).
		bool sampled() const { return kind == Kind::Potential || kind == Kind::Current || kind == Kind::Measure; }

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

	// Resolves `text` inside the block definition `root`. A net (T-232, D-071) is `@` and the name of a net label on it
	// (`@SIG`; Label::Kind::Net, matched exactly, else case-insensitively; spellings that differ only in case are
	// ambiguous), or `@#` and the id of a wire or label of it (`@#17`, for a net without a net label); `A1/@SIG` inside a
	// block instance. The whole text after `@` is the name. The ref names the net by netSignal()'s element, so renaming
	// the label keeps the ref (and the lane) on the same net. After the first dot the name is looked up as a
	// terminal, then as a device command, then as a signal of a part of the device, and last as a measurement quantity
	// (T-176, D-060 Q8): `p` (W), `q` (var), `s` (VA), `pf` (cos phi) of a part with pins, `u` (V) of a part with two pins,
	// `i` (A, the largest pin current) of a part with pins. A terminal, command or signal of the same name wins, so
	// `M1.U` (and `M1.u`) stays the motor's terminal U. The device must have exactly one part with pins (else
	// notation.ambiguousName at its parts); `K1.A1.p` names the part owning terminal A1 (`.u` and `.i` after a terminal
	// stay its potential and pin current). Names match case-insensitively
	// and a leading `-` of a tag is ignored (`-q1.13` = `Q1.13`, D-037); the ref carries the declared spelling (the
	// quantities lower-case).
	// Errors: "notation.unknownName" and "notation.ambiguousName", arguments (text, the name that failed).
	CIRCUIT_SIMULATOR_API SignalLookup signalFromText(const Project& project, const QUuid& root, const QString& text);

	// The shortest notation that resolves back to `ref`, in the stored spelling of tags and designations; empty when
	// there is none (unknown ids, or a pin without a terminal designation). A net (T-232): `@` and the name of the first
	// net label on it (by id) now, else `@#` and the ref's element; any element of the net gives the same text.
	CIRCUIT_SIMULATOR_API QString signalToText(const Project& project, const QUuid& root, const SignalRef& ref);

	// The ref of the net of the wire or label `element` (T-232; not a label of an unknown kind) of the block at `path`
	// below `root`: kind Net, `instance` the first net label on the net (by id), else its first wire (by id), else
	// `element` (a lone label). Every element of one net gives the same ref, so the Scope adds a net once. nullopt when
	// `element` is no such wire or label.
	CIRCUIT_SIMULATOR_API std::optional<SignalRef> netSignal(const Project& project, const QUuid& root, const std::vector<Id>& path, Id element);

	// Whether the Scope can show `ref`, resolved inside the block definition `root` (T-231, D-071): the net of a logic
	// pin (a bit, or an int or real logic value drawn as a number lane), a device command, a boolean or enumeration
	// signal of a part (behaviourSignalAnalog() false: on, closed, mode, cause, position, a display's value, ...), a
	// boolean action, or a logic net (T-232: a net whose first pin is a single-conductor logic pin, a Port's by its
	// domain; not a bus net, nor a net without pins). Not (analog signals are not shown yet): the potential of an electrical pin, a pin current, a
	// measurement (p q s pf u i), an analog behaviour signal (current, thermal, an instrument's value, ...), an analog
	// action, an electrical (power) net; nor a ref that names nothing. scope.add refuses the others (scope.unsupportedSignal); the menus that add
	// to the Scope do not offer them.
	CIRCUIT_SIMULATOR_API bool scopeable(const Project& project, const QUuid& root, const SignalRef& ref);
}
