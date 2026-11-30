// @file LogicEngine.cpp
// @brief The logic engine: topology, delta cycles, findings (T-197, D-065 Q1-Q3).
#include "LogicEngine.h"
#include "model/Keys.h"
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		QString valueText(const LogicValue& value)
		{
			switch (value.kind)
			{
			case LogicValue::Kind::Bit:
				return value.integer ? QStringLiteral("1") : QStringLiteral("0");
			case LogicValue::Kind::Int:
				return QString::number(value.integer);
			case LogicValue::Kind::Real:
				return QString::number(value.real, 'g', 6);
			case LogicValue::Kind::X:
				return QStringLiteral("X");
			case LogicValue::Kind::Z:
			default:
				return QStringLiteral("Z");
			}
		}

		void mark(std::vector<char>& flags, std::vector<int>& list, int index)
		{
			if (flags[std::size_t(index)])
				return;
			flags[std::size_t(index)] = 1;
			list.push_back(index);
		}
	}

	LogicEngine::LogicEngine(const RuntimeModel& model, const std::vector<char>& logicParts, const std::vector<char>& electricalReaders)
	{
		auto topology = std::make_shared<Topology>();
		const std::size_t components = model.components.size();
		const std::size_t nets = model.logicNets.size();

		topology->pinBase.assign(components + 1, 0);
		for (std::size_t c = 0; c < components; ++c)
			topology->pinBase[c + 1] = topology->pinBase[c] + int(model.components[c].nodes.size());
		topology->pinNet.assign(std::size_t(topology->pinBase.back()), -1);
		topology->pinSlot.assign(topology->pinNet.size(), -1);
		for (std::size_t c = 0; c < components; ++c)
		{
			const std::vector<int>& nodes = model.components[c].nodes;
			for (std::size_t k = 0; k < nodes.size(); ++k)
				topology->pinNet[std::size_t(topology->pinBase[c]) + k] = model.logicNet(nodes[k]);
		}

		// Driver slots net by net, so a net's drivers are contiguous; readers: the logic parts with an input on the net.
		topology->slotFirst.assign(nets + 1, 0);
		topology->readerFirst.assign(nets + 1, 0);
		topology->zero.resize(nets);
		for (std::size_t n = 0; n < nets; ++n)
		{
			const RuntimeModel::LogicNet& net = model.logicNets[n];
			for (const RuntimeModel::LogicPin& output : net.outputs)
			{
				topology->pinSlot[std::size_t(topology->pinBase[std::size_t(output.component)] + output.pin)] = int(topology->slotComponent.size());
				topology->slotComponent.push_back(output.component);
			}
			topology->slotFirst[n + 1] = int(topology->slotComponent.size());
			std::vector<int> readers;
			for (const RuntimeModel::LogicPin& input : net.inputs)
				if (std::size_t(input.component) < logicParts.size() && logicParts[std::size_t(input.component)])
					readers.push_back(input.component);
			std::sort(readers.begin(), readers.end());
			readers.erase(std::unique(readers.begin(), readers.end()), readers.end());
			topology->readers.insert(topology->readers.end(), readers.begin(), readers.end());
			topology->readerFirst[n + 1] = int(topology->readers.size());
			topology->zero[n] = Logic::read(LogicValue::z(), net.type);
		}
		for (std::size_t c = 0; c < components && c < logicParts.size(); ++c)
		{
			if (logicParts[c])
				topology->logicParts.push_back(int(c));
			if (logicParts[c] && c < electricalReaders.size() && electricalReaders[c])
				topology->electricalReaders.push_back(int(c));
		}

		m_state.nets.assign(nets, LogicValue::z());
		m_state.drivers.assign(topology->slotComponent.size(), LogicValue::z());
		m_state.scheduled.assign(components, 0);
		m_state.woken.assign(components, 0);
		m_state.conflict.assign(nets, 0);
		m_state.conflicts.assign(components, 0);
		m_state.oscillating.assign(components, 0);
		m_state.evaluated.assign(components, 0);
		m_state.touched.assign(nets, 0);
		m_state.dirty.assign(nets, 0);
		m_state.changed.assign(nets, 0);
		m_topology = std::move(topology);
		for (int c : m_topology->logicParts)
			schedule(c);
	}

	int LogicEngine::netOf(int component, int pin) const
	{
		if (!m_topology || component < 0 || std::size_t(component) + 1 >= m_topology->pinBase.size())
			return -1;
		const int index = m_topology->pinBase[std::size_t(component)] + pin;
		return pin >= 0 && index < m_topology->pinBase[std::size_t(component) + 1] ? m_topology->pinNet[std::size_t(index)] : -1;
	}

	bool LogicEngine::isOutput(int component, int pin) const
	{
		return netOf(component, pin) >= 0 && m_topology->pinSlot[std::size_t(m_topology->pinBase[std::size_t(component)] + pin)] >= 0;
	}

	LogicValue LogicEngine::value(int component, int pin) const
	{
		const int net = netOf(component, pin);
		return net < 0 ? LogicValue::z() : m_state.nets[std::size_t(net)];
	}

	LogicValue LogicEngine::read(int component, int pin) const
	{
		const int net = netOf(component, pin);
		if (net < 0)
			return LogicValue::bit(false);
		const LogicValue& held = m_state.nets[std::size_t(net)];
		return held.isZ() ? m_topology->zero[std::size_t(net)] : held;
	}

	void LogicEngine::write(int component, int pin, const LogicValue& value)
	{
		const int net = netOf(component, pin);
		if (net < 0)
			return;
		const int slot = m_topology->pinSlot[std::size_t(m_topology->pinBase[std::size_t(component)] + pin)];
		if (slot < 0 || m_state.drivers[std::size_t(slot)] == value)
			return;
		m_state.drivers[std::size_t(slot)] = value;
		mark(m_state.dirty, m_state.dirtyList, net);
	}

	void LogicEngine::schedule(int component)
	{
		if (component >= 0 && std::size_t(component) < m_state.scheduled.size())
			mark(m_state.scheduled, m_state.pending, component);
	}

	void LogicEngine::wakeNextStep(int component)
	{
		if (component >= 0 && std::size_t(component) < m_state.woken.size())
			mark(m_state.woken, m_state.nextStep, component);
	}

	void LogicEngine::scheduleElectricalReaders()
	{
		if (m_topology)
			for (int c : m_topology->electricalReaders)
				schedule(c);
	}

	QStringList LogicEngine::clash(int net) const
	{
		// Sorted, so the text does not depend on the order of the drivers (the component order).
		QStringList values;
		for (int slot = m_topology->slotFirst[std::size_t(net)]; slot < m_topology->slotFirst[std::size_t(net) + 1]; ++slot)
		{
			const LogicValue& driver = m_state.drivers[std::size_t(slot)];
			if (driver.known() && !values.contains(valueText(driver)))
				values.append(valueText(driver));
		}
		values.sort();
		return values.mid(0, 2);
	}

	LogicEngine::Findings LogicEngine::settle(const std::function<void(int)>& evaluate)
	{
		Findings findings;
		if (!m_topology)
			return findings;
		State& s = m_state;
		const Topology& t = *m_topology;
		std::vector<int> current;
		std::vector<char> late(s.nets.size(), 0);	// nets changed in the second half of the delta cycles
		std::vector<int> lateChanged;
		int cycles = 0;
		while ((!s.pending.empty() || !s.dirtyList.empty()) && cycles < deltaLimit)
		{
			++cycles;
			current.swap(s.pending);
			s.pending.clear();
			for (int c : current)
				s.scheduled[std::size_t(c)] = 0;
			for (int c : current)
			{
				mark(s.evaluated, s.evaluatedList, c);
				evaluate(c);
			}
			current.clear();

			// The written nets re-resolve; each one that changed schedules its readers for the next cycle.
			for (int net : s.dirtyList)
			{
				s.dirty[std::size_t(net)] = 0;
				mark(s.touched, s.touchedList, net);
				const int first = t.slotFirst[std::size_t(net)];
				const LogicValue resolved = Logic::resolve(s.drivers.data() + first, std::size_t(t.slotFirst[std::size_t(net) + 1] - first));
				if (resolved == s.nets[std::size_t(net)])
					continue;
				s.nets[std::size_t(net)] = resolved;
				mark(s.changed, s.changedList, net);
				if (cycles > deltaLimit / 2)
					mark(late, lateChanged, net);
				for (int r = t.readerFirst[std::size_t(net)]; r < t.readerFirst[std::size_t(net) + 1]; ++r)
					schedule(t.readers[std::size_t(r)]);
			}
			s.dirtyList.clear();
		}

		// Oscillation: still scheduled after the limit. The drivers of the nets that changed in the second half of the
		// delta cycles are reported (every member of a loop of up to deltaLimit / 2 parts, the same ones in every step,
		// however a change runs around it); the scheduled parts stay queued, so the next step goes on from here.
		std::vector<char> oscillating(s.oscillating.size(), 0);
		if (!s.pending.empty())
			for (int net : lateChanged)
				for (int slot = t.slotFirst[std::size_t(net)]; slot < t.slotFirst[std::size_t(net) + 1]; ++slot)
					oscillating[std::size_t(t.slotComponent[std::size_t(slot)])] = 1;
		for (std::size_t c = 0; c < oscillating.size(); ++c)
			if (oscillating[c] != s.oscillating[c])
			{
				(oscillating[c] ? findings.oscillationRaised : findings.oscillationCleared).push_back(int(c));
				s.oscillating[c] = oscillating[c];
			}

		// Conflicts on the nets written in this settle, judged on the settled drivers (a clash within the delta cycles of
		// one step that is gone at their end is no finding).
		std::sort(s.touchedList.begin(), s.touchedList.end());
		std::vector<int> raised;
		std::vector<int> cleared;
		for (int net : s.touchedList)
		{
			s.touched[std::size_t(net)] = 0;
			bool conflict = false;
			const int first = t.slotFirst[std::size_t(net)];
			Logic::resolve(s.drivers.data() + first, std::size_t(t.slotFirst[std::size_t(net) + 1] - first), &conflict);
			if (char(conflict) == s.conflict[std::size_t(net)])
				continue;
			s.conflict[std::size_t(net)] = char(conflict);
			for (int slot = first; slot < t.slotFirst[std::size_t(net) + 1]; ++slot)
			{
				const int c = t.slotComponent[std::size_t(slot)];
				int& count = s.conflicts[std::size_t(c)];
				if (conflict)
				{
					if (count++ == 0)
						findings.conflictsRaised.emplace_back(c, clash(net));
				}
				else if (count > 0 && --count == 0)
					findings.conflictsCleared.push_back(c);
			}
		}
		s.touchedList.clear();
		const auto byComponent = [](const std::pair<int, QStringList>& a, const std::pair<int, QStringList>& b) { return a.first < b.first; };
		std::stable_sort(findings.conflictsRaised.begin(), findings.conflictsRaised.end(), byComponent);
		std::sort(findings.conflictsCleared.begin(), findings.conflictsCleared.end());
		// A component listed twice (it drives the net twice) is raised or cleared once.
		findings.conflictsRaised.erase(std::unique(findings.conflictsRaised.begin(), findings.conflictsRaised.end(),
												   [](const auto& a, const auto& b) { return a.first == b.first; }),
									   findings.conflictsRaised.end());
		findings.conflictsCleared.erase(std::unique(findings.conflictsCleared.begin(), findings.conflictsCleared.end()), findings.conflictsCleared.end());
		return findings;
	}

	std::vector<int> LogicEngine::takeEvaluated()
	{
		std::vector<int> evaluated;
		evaluated.swap(m_state.evaluatedList);
		for (int c : evaluated)
			m_state.evaluated[std::size_t(c)] = 0;
		std::sort(evaluated.begin(), evaluated.end());
		return evaluated;
	}

	void LogicEngine::endStep()
	{
		for (int c : m_state.nextStep)
		{
			m_state.woken[std::size_t(c)] = 0;
			schedule(c);
		}
		m_state.nextStep.clear();
	}

	std::vector<int> LogicEngine::takeChanged()
	{
		std::vector<int> changed;
		changed.swap(m_state.changedList);
		for (int net : changed)
			m_state.changed[std::size_t(net)] = 0;
		return changed;
	}
}
