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
			// The analog actions among them (T-180): range and step, and the starting value (the instance's, else the
			// minimum; clamped to the range).
			struct Analog
			{
				AnalogRange range;
				double initial = 0;
			};
			std::map<QString, Analog> analog;
			std::vector<QString> tunable;	// the parameters declared tunable (D8, T-180), sorted
			std::vector<Id> pins;		// pin ids in declared order
			std::vector<int> nodes;		// node of each pin, same order
			int device = -1;			// index into devices
		};

		// A grid point of a sheet where pins or wire points sit. Nodes are points, not nets: the wire segments
		// between them are elements (03 section 3), as in the web app's buildTopo(). The engine solves one node per
		// net (ideal wires, D-053) and gives every point its net's potential.
		// On a bus net (T-080) every point has one node per member of the bus type, `member` 0, 1, ... in member
		// order; member 0 keeps the point's place in the numbering, the others follow the block's point nodes.
		// Domain (T-196): the domain of the pins of the point's net (wires, labels, ports and fan-outs joined; a bus
		// member node has its member's domain); electrical when the net has no pins. Only electrical nodes are unknowns of
		// the electrical engine.
		struct Node
		{
			InstancePath block;			// the block instance whose sheet holds the point
			Id sheet = 0;
			QPoint point;
			int member = 0;				// member index on a bus net; 0 on a single-conductor net
			QString domain = QStringLiteral("electrical");	// Keys::kElectrical, kLogic, ...
		};

		// A sheet point that shares another point's node: a port's point inside a block instance, merged with the
		// node at the outer pin, and a bus member node merged with the fan-out's member pin (03 section 2 step 5).
		// Not in `nodes`, so it is no unknown of its own.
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
			double share = 1;			// its length share of the drawn segment: weight 1 / share in the current split, so a split keeps the total
			int member = 0;				// on a bus net: one segment per member (between that member's nodes); else 0
		};

		// Each (block instance path, device id) is one runtime device; its one command for now is `actuated`.
		struct RuntimeDevice
		{
			InstancePath block;
			Id device = 0;
			QString tag;
		};

		// A logic pin of a component (T-196): the component and the index into its pins.
		struct LogicPin
		{
			int component = -1;
			int pin = 0;
		};

		// One logic net (T-196, D-065 Q2/Q3): the logic nodes joined by wire segments (labels, ports and fan-outs are
		// joined by the node merge already). Its type is the signal type of its pins (compile.logicTypeMismatch when they
		// differ; then the first pin's); a net without component pins takes its port's type, else bit. The outputs are the
		// logic pins whose names the component's behaviour declares as outputs (behaviourLogicOutputs()), the inputs all
		// other logic pins; both in component order, then pin order.
		struct LogicNet
		{
			std::vector<int> nodes;		// ascending
			QString type;				// Keys::kBit, kInt or kReal
			std::vector<LogicPin> outputs;
			std::vector<LogicPin> inputs;
		};

		std::vector<Component> components;
		std::vector<Node> nodes;
		std::vector<NodeAlias> aliases;	// in walk order
		std::vector<WireSegment> segments;
		std::vector<RuntimeDevice> devices;
		std::vector<LogicNet> logicNets;	// numbered in the order of their lowest node
		std::vector<int> logicNetOfNode;	// per node: index into logicNets; -1 for a node of another domain
		// Behaviour signals and action values of every component, then the command of every device.
		// Potentials and currents are not listed: they are read by node and element.
		std::vector<SignalRef> signalTable;
		std::map<InstancePath, QUuid> blocks;	// block instance path -> its definition (the root is the empty path)
		// Hz of the AC pass (T-175): the `frequency` of the AC sources (Source of kind ac1 or ac3), which compile requires
		// to agree (compile.mixedFrequencies); kDefaultFrequency without an AC source or parameter.
		static constexpr double kDefaultFrequency = 50;
		double frequency = kDefaultFrequency;

		// Lookups; -1 when there is no such thing.
		int component(const InstancePath& path) const;
		int node(const InstancePath& component, Id pin) const;
		int segment(const InstancePath& block, Id wire, int segment, int member = 0) const;
		// The node of a sheet point of a block instance (member `member` on a bus net): its own node, or the node it
		// is an alias of.
		int nodeAt(const InstancePath& block, Id sheet, const QPoint& point, int member = 0) const;
		int device(const InstancePath& block, Id device) const;
		int signal(const SignalRef& ref) const;
		int logicNet(int node) const;	// the logic net of a node; -1 for another domain or no such node
		// The node of the wire or label (a known kind) `element` of the block instance `block` (T-232, a net lane): the node
		// at the wire's first point or at the label's point.
		int elementNode(const InstancePath& block, Id element) const;

		std::map<InstancePath, int> componentIndex;
		std::map<std::tuple<InstancePath, Id, int, int>, int> segmentIndex;	// (block, wire, segment, member)
		std::map<std::tuple<InstancePath, Id, int, int, int>, int> pointIndex;	// (block, sheet, x, y, member), aliases included
		std::map<std::pair<InstancePath, Id>, int> deviceIndex;
		std::map<SignalRef, int> signalIndex;
		std::map<std::pair<InstancePath, Id>, int> elementIndex;	// (block, wire or label id) -> node (elementNode)
	};

	struct CompileResult
	{
		std::shared_ptr<const RuntimeModel> model;	// null when there are compile errors
		std::vector<Diagnostic> diagnostics;
	};

	// Compiles the block definition `root` (the project root, or any block opened standalone). A Port instance becomes
	// no component: its node is merged with the node at the matching outer pin of each block instance (`aliases`);
	// the ports of `root` itself are open ends.
	// Buses (T-080, 01 rule 10). A pin carries a bus when its PinDecl has a busType (a fan-out's bus pin) or, for a
	// Port instance, when the port's busType parameter is set (the block pin of pinsOf()); the text is resolved by
	// findBusType(). A net (points joined by wire segments on one sheet) touching a bus pin is a bus net: each point
	// gets one node per member of the bus type, and each wire segment one segment per member. Every pin on a bus net
	// must be a bus pin of the same bus type; a single-conductor pin on it is a mismatch too (a bus is broken out only
	// by a fan-out). A FanOut instance becomes no component: each member pin's node is merged with the bus net's node
	// of the member with that name at its bus pin. A Port with a bus merges every member, inner with outer. A
	// single-conductor net must join pins of one domain (a Port's domain: its domain parameter; a member pin's: the
	// member's); the bus net's member nodes have the members' domains, so a fan-out joins like domains only.
	// Logic (T-196, D-065 Q2/Q3). All pins on a logic net carry the same signal type (signalTypeOf(); a Port's: its
	// signalType parameter, bit by default; a logic bus member: bit). Nodes get their net's domain (RuntimeModel::Node);
	// the logic nets are listed with their type, output and input pins (RuntimeModel::logicNets).
	// Labels (T-103, D-045 Q9). A label of a known kind is a point node like a pin (a label inside a wire segment
	// splits it). Labels with the same trimmed, case-sensitive name join their nets across the sheets of the block
	// (net labels, page references and potentials share one name space, as in Definition::nets()); the joined net is
	// one net for the bus and domain checks above, and on a bus net it joins member by member. A potential also joins
	// the same-name potential of the same domain (its net's pins' domain; electrical without pins) anywhere in the
	// instance tree; on bus nets only with the same bus type, member by member. The joins use the node merge (the
	// lowest node stays, the others become aliases), so the numbering stays deterministic.
	// Each block definition is checked once, so its findings are reported once, located by (definition, element):
	//   errors (source Compile, block the start):
	//     compile.missingDefinition     definition id         at the instance (or at the missing root, element 0)
	//     compile.unknownBehaviour      behaviour key         at the instance and at the part
	//     compile.unknownDefinitionKind kind text          at the instance (or at the root, element 0); T-061 placeholder
	//     compile.recursiveDefinition   definition id         at the instance that closes the cycle
	//     compile.busMismatch           pin, bus, pin, bus    a bus net touching two bus types, or a bus and a single-
	//                                                         conductor pin (its bus empty); once per net, at both
	//                                                         instances. A pin is "X1:L1" ("#7:bus" when untagged).
	//                                                         Also a potential name on two bus types, or on a bus and
	//                                                         a single-conductor net: once per name, at both labels
	//                                                         (pin = "A1/A2:PE", "PE" on the root; bus side first)
	//     compile.mixedDomains          pin, domain, pin, domain  a net joining two domains; once per net, at both
	//                                                         instances (a stale fan-out pin: at the fan-out twice)
	//     compile.logicTypeMismatch     pin, type, pin, type  a logic net joining pins of two signal types (T-196); once
	//                                                         per net, at both instances (with their instance paths);
	//                                                         also potential, type, potential, type for a potential
	//                                                         name joining logic nets of two types in different
	//                                                         definitions (T-198), once per name, at both labels
	//     compile.unknownBusType        pin, bus type text    a bus pin whose bus type the project does not have
	//     compile.mixedFrequencies      Hz, Hz                AC sources of two frequencies in the model (T-175): the
	//                                                         first AC source's and another one's, at both sources
	//                                                         (with their instance paths); once per other frequency
	//   The bus and domain findings also carry the instance path (Location::instancePath): the block instance path
	//   the definition was first compiled at (walk order), plus the instance's id.
	//   ERC findings (source Erc, do not block):
	//     erc.unconnectedPin            pin name              warning, at the instance and at the part's pin; a block
	//                                                         instance's pin (outside): once per instance path instead,
	//                                                         at the instance with its instance path (T-086)
	//     erc.danglingWireEnd           x, y, net             warning, at the wire; net: "X1:N", a pin on the wire's net
	//                                                         (a source's first), empty when no pin is on it
	//     erc.requiredActionWithoutSource  action key         error, at the instance
	//     erc.deviceSourceNotLinked     action key            warning, at the instance: an editable action with a Device
	//                                                         source on an instance linked to no device (T-215); not
	//                                                         when the action already has erc.requiredActionWithoutSource
	//     erc.deviceWithoutDriver       tag                   warning, at the device
	//     erc.duplicateTag              tag                   error, at every device with the tag (case-insensitive, D-037)
	//     erc.multipleDrivers           tag                   error, at the device and at every instance driving it
	//   Logic ERC (T-196), on the compiled logic nets, so once per net of the instance tree (a block placed twice: twice).
	//   A pin is "A1/K3:OUT" (the component's instance path in tag notation, "#7" when untagged, and the pin name):
	//     erc.logicMultipleDrivers      pin, pin              error, a logic net with two or more outputs: the first two
	//                                                         named, at every output's component (with its instance path)
	//     erc.logicUndriven             pin                   warning, a logic net with inputs but no output: at the
	//                                                         first input's component. Not for a single input without
	//                                                         a wire (erc.unconnectedPin reports that one)
	//   Full ERC (T-108), each also once per block definition:
	//     erc.terminalCollision         tag, terminal         error, at the device and every instance showing it: two
	//                                                         pins of one device with the same manual designation
	//                                                         (override or pin default; 02 section 6)
	//     erc.tooManyContacts           tag, kind, placed, offered  warning, at the device: more placed contacts of
	//                                                         kind no / nc / main than the device's article states (a
	//                                                         count of 0 is not stated). A contact part with more
	//                                                         than 2 pins counts one main contact per pole, else one
	//                                                         NO or NC (normallyOpen)
	//     erc.coilWithoutContacts       tag                   info, at the device and its coils: a device driven by a
	//                                                         coil (Coil behaviour) with no contact part bound to it
	//     erc.unusedDevice              tag                   info, at the device: no instance is bound to it
	//     erc.unconnectedLabel          name                  warning, at the label: no pin and no wire at its point
	//     erc.singleNetLabel            name                  info, at a net label whose name no other label of the
	//                                                         block has (it joins nothing)
	//     erc.unpairedPageReference     name                  warning, at a page reference with no other page
	//                                                         reference of the same name in the block (D-045 Q9)
	//     erc.namedNetsJoined           name, name            warning, once per net carrying labels of two or more
	//                                                         names, at the first label of each name (first two named)
	//     erc.signalSourceWithSupply    potential             warning, at a signal source (Source kind point, T-219) and
	//                                                         the first part feeding its net: a supply Source, a
	//                                                         transformer secondary or a power supply output; once per
	//                                                         signal source. Nets of the block (wires and labels).
	//                                                         Two sources on one net fight: a mains 3/N/PE 400 V gives
	//                                                         230.9 V per phase, a signal source 230 V, so current
	//                                                         circulates between them
	//     erc.signalSourcesConflict     potential, potential  warning, once per net with signal sources of two or more
	//                                                         potentials (N and PE count as different), at each of them
	//     erc.outsideFrame              sheet, x, y           warning, at an instance (origin or pin), wire, label or
	//                                                         graphic with a point outside the frame of a sheet with
	//                                                         paper (zoneOf().inside false); once per element, at its
	//                                                         first such point; `none` sheets never
	// The project's ERC severity overrides apply to the findings (applyErcSettings()).
	CIRCUIT_SIMULATOR_API CompileResult compile(const Project& project, const QUuid& root);

	// ERC severity overrides (settings `erc`, D-045): an ERC finding (source Erc) whose code the settings name gets
	// that severity; `off` drops it. Other sources keep theirs. An ERC finding never blocks the start, whatever its
	// severity (D1): only compile errors do.
	CIRCUIT_SIMULATOR_API void applyErcSettings(const ProjectSettings& settings, std::vector<Diagnostic>& diagnostics);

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
	// The names of the logic pins a behaviour drives (T-196, its outputs); every other logic pin of the part is an input.
	// Empty for a behaviour without logic outputs or an unknown one. Defined with the behaviours (Behaviours.cpp).
	CIRCUIT_SIMULATOR_API QStringList behaviourLogicOutputs(const QString& behaviour);
	// True when the behaviour's signal `name` (case-insensitive) is an analog quantity (T-231): a real number such as a
	// current, a heat level, a speed or an instrument's reading. Its other signals are booleans or enumerations
	// (choices, a selector's position, a display's logic value). False for an unknown behaviour or signal.
	CIRCUIT_SIMULATOR_API bool behaviourSignalAnalog(const QString& behaviour, const QString& name);
}
