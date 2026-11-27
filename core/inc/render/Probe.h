// @file Probe.h
// @brief Probe of a sheet point in a simulation frame (T-048; 05-editor-architecture section 6): what the operate
// tool's hover tooltip shows. A pin gives its net potential and the current into it, a wire its net potential, a
// part its signals and its power (T-176). Headless; hit testing as in HitTest.h.
#pragma once

#include "render/HitTest.h"
#include "simulation/Measurements.h"
#include "simulation/Runtime.h"
#include <optional>
#include <utility>
#include <vector>

namespace CircuitSimulator
{
	struct ProbeResult
	{
		enum class Kind
		{
			None,	// nothing within reach, or no frame
			Pin,	// a pin: potential and current
			Wire,	// a wire: potential
			Part	// a part's symbol: signals
		};

		Kind kind = Kind::None;
		Id instance = 0;	// Pin and Part
		Id pin = 0;			// Pin
		Id wire = 0;		// Wire
		std::optional<NetworkSolver::Value> potential;	// Pin and Wire; RMS phasor plus DC part (volt)
		QString label;									// potential label of the net (L1, N, PE, ...); empty when none
		std::optional<NetworkSolver::Value> current;	// Pin: current into the pin (ampere)
		QString member;	// Wire on a bus net: the name of the bus member read (the first); empty on a single conductor
		std::vector<std::pair<QString, SignalValue>> values;	// Part: behaviour signals and action values, by name
		std::optional<PartPower> power;	// Part with pins (T-176): the power it takes (consumer sign); none without a solution
		// Pin and Wire on a logic net (T-201): the net's value and type (Keys::kBit, kInt, kReal); then no potential and
		// no current.
		std::optional<LogicValue> logic;
		QString logicType;
	};

	// Probes `point` (grid units) on `sheet` of `block`, the block whose instances sit at `blockPath` in the frame's
	// model (empty = the root). A pin within `pinDistance` wins over the part around it; then a part box
	// (instanceBounds), then a wire within `tolerance`. Kind None without a frame or when nothing is hit (a graphic on
	// top, elementAt(), gives None too; T-109). A label is drawn over its wire: on a wire within `tolerance` it gives
	// that wire (I-016), else None.
	// A wire of a bus net (T-080: one node per member) reads member 0, the bus type's first member, and names it in
	// `member`. A bus pin (a fan-out's, a block's or a port's) belongs to no component and gives no potential.
	// A pin or wire on a logic net (T-201) gives the net's value and type in `logic` and `logicType` instead.
	// A logic value as the probe, the Properties live rows and the value badges show it (T-201): a bit 1 or 0, an int
	// as a whole number, a real in the locale with `digits` significant digits, X, Z.
	CIRCUIT_SIMULATOR_API QString logicValueText(const LogicValue& value, int digits = 6);

	CIRCUIT_SIMULATOR_API ProbeResult probe(const Frame& frame, const Project& project, const Definition& block, Id sheet,
											const InstancePath& blockPath, const QPointF& point, double tolerance = 0.3,
											double pinDistance = 0.4);
}
