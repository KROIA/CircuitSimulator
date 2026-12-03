// @file BusNets.h
// @brief The bus nets of a block as drawn (T-081; design-planning "Buses"): which wires the renderer draws thick, and
// where a net that compile would refuse for its bus or domain gets a marker. Headless, no frame needed.
#pragma once

#include "model/Project.h"
#include <QPointF>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace CircuitSimulator
{
	// The nets (Definition::nets()) of every sheet of a block, seen through the bus and domain of their pins, with the
	// rules of compile() (03 section 2b): a pin carries a bus when its PinDecl has a busType (a fan-out's bus pin) or,
	// for a Port instance, when the port's busType parameter is set (the block pin of pinsOf()). A net with such a pin
	// is a bus net; its wires are drawn with the theme's busWidth, the bus type known or not.
	// Markers, one per net, at the middle of the first segment of its first wire (the first pin when it has no wire):
	//   compile.busMismatch   a bus net with a single-conductor pin or a pin of another bus type;
	//   compile.mixedDomains  a single-conductor net joining pins of two domains (a Port's: its domain parameter).
	// These mirror compile's findings of the same codes on the drawn net; compile stays the authority (it also
	// reports compile.unknownBusType and a stale fan-out pin, which get no marker here).
	struct CIRCUIT_SIMULATOR_API BusNets
	{
		struct Marker
		{
			Id sheet = 0;
			QPointF position;	// grid units on the sheet
			QString code;		// compile.busMismatch or compile.mixedDomains
		};

		std::map<Id, QString> wires;	// a wire on a bus net -> the bus type text of its first bus pin (id text or name)
		std::set<PinRef> pins;			// the bus pins of the block's sheets
		std::vector<Marker> markers;	// in net order
		// A wire on a single-conductor net whose pins are all logic pins (T-201) -> the signal type of its first pin
		// (signalTypeOf(); a Port's: its signalType parameter), the net's type (T-233, D-072): drawn in the wire style
		// of that type (render/WireStyles.h), no flow dots. A net without pins has no type (no entry) until a typed pin
		// joins it.
		std::map<Id, QString> logicWires;
		// The same for the pins and the labels of a logic net (T-233: the wire tool's preview takes its start's type).
		std::map<PinRef, QString> logicPins;
		std::map<Id, QString> logicLabels;
		// A logic net (as above) with the signal type of each of its pins, in net order (T-233: the edit-time type check,
		// Transaction::logicTypeMismatch). Its type is the first pin's; a net of an older file may hold several types.
		struct LogicNet
		{
			std::vector<std::pair<PinRef, QString>> pins;
		};
		std::vector<LogicNet> logicNets;

		bool isBusWire(Id wire) const { return wires.count(wire) != 0; }
		bool isLogicWire(Id wire) const { return logicWires.count(wire) != 0; }
	};

	// The bus nets of `block`. Cached (like junctionDots()): computed again only when `block`, a definition of
	// `project` or the project's bus types changed.
	CIRCUIT_SIMULATOR_API std::shared_ptr<const BusNets> busNets(const Project& project, const Definition& block);
	// The same, computed without the cache (T-233: the type check looks at a block as it was before a transaction, a copy
	// that has the stamp of the old content while the project already holds the new one).
	CIRCUIT_SIMULATOR_API BusNets computeBusNets(const Project& project, const Definition& block);
}
