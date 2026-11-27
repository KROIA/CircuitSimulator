// @file Probe.cpp
// @brief probe(): hit test, then the node, element and signal values of the frame.
#include "render/Probe.h"
#include "model/Bus.h"
#include "render/BusNets.h"
#include "Geometry.h"
#include <QLocale>

namespace CircuitSimulator
{
	namespace
	{
		// Potential and label of a model node; nothing when the frame has no solution for it. A node of a logic net
		// (T-201) gives the net's value and type instead.
		void readNode(const Frame& frame, int node, ProbeResult& result)
		{
			const int net = frame.model ? frame.model->logicNet(node) : -1;
			if (net >= 0)
			{
				if (std::size_t(net) < frame.logicValues.size())
					result.logic = frame.logicValues[std::size_t(net)];
				result.logicType = frame.model->logicNets[std::size_t(net)].type;
				return;
			}
			const ElectricalSolution* electrical = frame.electrical.get();
			if (!electrical || node < 0 || std::size_t(node) >= electrical->nodes.size())
				return;
			result.potential = electrical->nodes[std::size_t(node)];
			if (std::size_t(node) < electrical->labels.size())
				result.label = electrical->labels[std::size_t(node)];
		}
	}

	QString logicValueText(const LogicValue& value, int digits)
	{
		switch (value.kind)
		{
		case LogicValue::Kind::Bit:
			return value.integer != 0 ? QStringLiteral("1") : QStringLiteral("0");
		case LogicValue::Kind::Int:
			return QLocale().toString(value.integer);
		case LogicValue::Kind::Real:
			return QLocale().toString(value.real, 'g', digits);
		case LogicValue::Kind::X:
			return QStringLiteral("X");
		case LogicValue::Kind::Z:
		default:
			return QStringLiteral("Z");
		}
	}

	ProbeResult probe(const Frame& frame, const Project& project, const Definition& block, Id sheet, const InstancePath& blockPath,
					  const QPointF& point, double tolerance, double pinDistance)
	{
		CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		ProbeResult result;
		if (!frame.model)
			return result;
		const RuntimeModel& model = *frame.model;

		if (const std::optional<PinHit> pin = nearestPin(project, block, sheet, point, pinDistance))
		{
			result.kind = ProbeResult::Kind::Pin;
			result.instance = pin->pin.instance;
			result.pin = pin->pin.pin;
			InstancePath path = blockPath;
			path.push_back(pin->pin.instance);
			const int component = model.component(path);
			if (component >= 0)
			{
				const RuntimeModel::Component& part = model.components[std::size_t(component)];
				for (std::size_t k = 0; k < part.pins.size(); ++k)
				{
					if (part.pins[k] != pin->pin.pin)
						continue;
					readNode(frame, part.nodes[k], result);
					const ElectricalSolution* electrical = frame.electrical.get();
					if (electrical && !result.logic && std::size_t(component) < electrical->pinCurrents.size() && k < electrical->pinCurrents[std::size_t(component)].size())
						result.current = electrical->pinCurrents[std::size_t(component)][k];
				}
			}
			return result;
		}

		Id hit = elementAt(project, block, sheet, point, tolerance);
		if (hit == 0)
			return result;
		// A label is drawn over the wire it sits on (I-016): the probe reads the wire under it, so a labelled wire end
		// shows its net.
		if (block.label(hit))
			if (const Sheet* s = block.sheet(sheet))
				for (auto it = s->wires().rbegin(); it != s->wires().rend() && block.label(hit); ++it)
					for (std::size_t i = 1; i < it->points.size(); ++i)
						if (Geometry::distance(point, Geometry::closestOnSegment(point, it->points[i - 1], it->points[i])) <= tolerance)
						{
							hit = it->id();
							break;
						}
		if (block.instance(hit))
		{
			result.kind = ProbeResult::Kind::Part;
			result.instance = hit;
			for (std::size_t k = 0; k < model.signalTable.size() && k < frame.signalValues.size(); ++k)
			{
				const SignalRef& ref = model.signalTable[k];
				if (ref.kind == SignalRef::Kind::Signal && ref.instance == hit && ref.path == blockPath)
					result.values.emplace_back(ref.name, frame.signalValues[k]);
			}
			InstancePath path = blockPath;
			path.push_back(hit);
			result.power = partPower(frame, path);
			return result;
		}
		if (!block.wire(hit))
			return result;	// a label or a graphic (T-109)
		result.kind = ProbeResult::Kind::Wire;
		result.wire = hit;
		const int segment = model.segment(blockPath, hit, 0);	// member 0 on a bus net
		if (segment >= 0)
			readNode(frame, model.segments[std::size_t(segment)].a, result);
		// A bus net: name the member read (the model has a segment per member; the bus type comes from the drawn net).
		if (model.segment(blockPath, hit, 0, 1) >= 0)
		{
			const std::shared_ptr<const BusNets> buses = busNets(project, block);
			const auto bus = buses->wires.find(hit);
			const BusType* type = bus != buses->wires.end() ? findBusType(project, bus->second) : nullptr;
			if (type && !type->members.empty())
				result.member = type->members.front().name;
		}
		return result;
	}
}
