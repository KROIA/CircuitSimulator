// @file Compile.h
// @brief Compile step (03-simulation-engine, section 2): the document becomes an immutable, flat RuntimeModel.
#pragma once

#include "model/Diagnostic.h"
#include "model/Project.h"
#include "simulation/SignalNotation.h"
#include <memory>

namespace CircuitSimulator
{
	// Instance ids from the root down; empty = the root itself.
	using InstancePath = std::vector<Id>;

	// What compile makes of the document. Numbering follows the walk: blocks depth-first, instances in id order.
	// All indexes are 0, 1, ...; -1 means none.
	struct CIRCUIT_SIMULATOR_API RuntimeModel
	{
		// One primitive instance.
		struct Component
		{
			InstancePath path;			// ends with the instance's own id
			QUuid definition;			// the part
			QString behaviour;
			QString drives;				// signal or action that drives the device; empty = drives nothing
			std::map<QString, LiteralValue> parameters;	// every declared parameter, resolved (resolvedParameters); a failed one is absent
			std::map<QString, ActionBinding> actions;		// every declared action: instance binding (editable only), else default
			std::vector<Id> pins;		// pin ids in declared order
			std::vector<int> nodes;		// node of each pin, same order
			int device = -1;			// index into devices
		};

		// A grid point of a sheet where pins or wire points sit. Nodes are points, not nets: the wire segments
		// between them are elements (03 section 3), as in the web app's buildTopo().
		struct Node
		{
			InstancePath block;			// the block instance whose sheet holds the point
			Id sheet = 0;
			QPoint point;
		};

		// A sheet point that shares another point's node: a port's point inside a block instance, merged with the
		// node at the outer pin (03 section 2 step 5). Not in `nodes`, so it is no unknown of its own.
		struct NodeAlias
		{
			Node at;
			int node = -1;				// index into nodes
		};

		// A piece of a wire between two nodes. A wire point or pin inside a segment splits it (T-junction), so
		// `segment` counts the pieces along the wire's polyline from its first point. The engine adds the
		// segments as its first elements, so a segment's index is also its element number.
		struct WireSegment
		{
			InstancePath block;
			Id wire = 0;
			int segment = 0;
			int a = 0;					// node at `from`
			int b = 0;					// node at `to`
			QPoint from;
			QPoint to;
			double share = 1;			// part of the drawn segment's wire resistance (its length share), so a split keeps the total
		};

		// Each (block instance path, device id) is one runtime device; its one command for now is `actuated`.
		struct RuntimeDevice
		{
			InstancePath block;
			Id device = 0;
			QString tag;
		};

		std::vector<Component> components;
		std::vector<Node> nodes;
		std::vector<NodeAlias> aliases;	// in walk order
		std::vector<WireSegment> segments;
		std::vector<RuntimeDevice> devices;
		// Behaviour signals and action values of every component, then the command of every device.
		// Potentials and currents are not listed: they are read by node and element.
		std::vector<SignalRef> signalTable;
		std::map<InstancePath, QUuid> blocks;	// block instance path -> its definition (the root is the empty path)

		// Lookups; -1 when there is no such thing.
		int component(const InstancePath& path) const;
		int node(const InstancePath& component, Id pin) const;
		int segment(const InstancePath& block, Id wire, int segment) const;
		int device(const InstancePath& block, Id device) const;
		int signal(const SignalRef& ref) const;

		std::map<InstancePath, int> componentIndex;
		std::map<std::tuple<InstancePath, Id, int>, int> segmentIndex;
		std::map<std::pair<InstancePath, Id>, int> deviceIndex;
		std::map<SignalRef, int> signalIndex;
	};

	struct CompileResult
	{
		std::shared_ptr<const RuntimeModel> model;	// null when there are compile errors
		std::vector<Diagnostic> diagnostics;
	};

	// Compiles the block definition `root` (the project root, or any block opened standalone). A Port instance becomes
	// no component: its node is merged with the node at the matching outer pin of each block instance (`aliases`);
	// the ports of `root` itself are open ends.
	// Each block definition is checked once, so its findings are reported once, located by (definition, element):
	//   errors (source Compile, block the start):
	//     compile.missingDefinition     definition id         at the instance (or at the missing root, element 0)
	//     compile.unknownBehaviour      behaviour key         at the instance and at the part
	//     compile.unknownDefinitionKind kind text          at the instance (or at the root, element 0); T-061 placeholder
	//     compile.recursiveDefinition   definition id         at the instance that closes the cycle
	//   ERC findings (source Erc, do not block):
	//     erc.unconnectedPin            pin name              warning, at the instance and at the part's pin
	//     erc.danglingWireEnd           x, y, net             warning, at the wire; net: "X1:N", a pin on the wire's net
	//                                                         (a source's first), empty when no pin is on it
	//     erc.requiredActionWithoutSource  action key         error, at the instance
	//     erc.deviceWithoutDriver       tag                   warning, at the device
	//     erc.duplicateTag              tag                   error, at every device with the tag (case-insensitive, D-037)
	//     erc.multipleDrivers           tag                   error, at the device and at every instance driving it
	CIRCUIT_SIMULATOR_API CompileResult compile(const Project& project, const QUuid& root);

	// Parameter resolution (03 section 2 step 2, 02 section 3, T-072). The walk down from `root` resolves every
	// declared parameter of every instance to a literal:
	//   - the instance's own value when the parameter is editable and the instance has one, else the declaration's
	//     default;
	//   - a formula, whether the instance's value or the default, is evaluated over the resolved parameters of the
	//     block the instance sits in (its enclosing block). So a block instance's values read the block one level up,
	//     and a part's values read the block holding the part. A boolean variable counts as 1 or 0; a text parameter
	//     is no variable. The compiled root has no instance: its values are its defaults, and a formula default there
	//     sees no variables;
	//   - an integer parameter must resolve to a whole number (within 1e-9 relative; then rounded).
	// A parameter that fails is absent from the result, and a formula reading a failed variable fails silently (only
	// the first cause is reported). Errors, source Compile, severity Error, located at the instance (enclosing block,
	// instance id, instance path; the root itself: (root, 0)) and, when the value is the default, also at the
	// declaring definition (element 0). `where` is the instance path in tag notation ("A1/T1", "#7" when untagged;
	// empty for the root itself), `formula` the text with its leading '=', `position` 1-based in that text:
	//   compile.formulaError     reason "syntax" (token: the offending one, empty at the end), "divisionByZero" or
	//                            "notFinite" (token empty)
	//   compile.unknownVariable  `name`: the variable that the enclosing block does not have
	//   compile.notInteger       `value`: the non-whole value of an integer parameter
	// Reserved, not reported yet: compile.liveFormulaNotTunable (a live formula on a parameter that is not tunable,
	// M5).
	inline const QString kLiveFormulaNotTunable = QStringLiteral("compile.liveFormulaNotTunable");

	// The resolved parameters of the instance at `path` below the block definition `root` (a part or a block
	// instance); `path` empty = the root's own (its defaults). Every level of the path is resolved, so `diagnostics`
	// (when given) gets the errors of the enclosing levels too, as compile() reports them. Empty when the path does
	// not lead to an instance (unknown id, a level that is no block, missing definition).
	CIRCUIT_SIMULATOR_API std::map<QString, LiteralValue> resolvedParameters(const Project& project, const QUuid& root, const InstancePath& path,
																			 std::vector<Diagnostic>* diagnostics = nullptr);

	// The signal names a behaviour declares (02 section 1); nullptr for an unknown behaviour. Defined with the
	// behaviours (Behaviours.cpp).
	CIRCUIT_SIMULATOR_API const QStringList* behaviourSignals(const QString& behaviour);
}
