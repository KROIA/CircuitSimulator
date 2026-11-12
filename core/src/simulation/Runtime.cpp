// @file Runtime.cpp
// @brief Simulation step (03 section 4), stimuli, electrical engine (section 3), runtime diagnostics (section 7), frames.
#include "simulation/Behaviour.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <numeric>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		bool truthy(const SignalValue& value)
		{
			const bool* on = std::get_if<bool>(&value);
			return on && *on;
		}

		// The append-only store behind RuntimeLog. A full store moves to a new one of twice the capacity, so frames
		// that still read the old one keep it and an append costs amortized O(1).
		class LogStore
		{
		public:
			LogStore() = default;
			LogStore(const LogStore&) = delete;	// two writers must not share a store
			LogStore& operator=(const LogStore&) = delete;

			void push_back(LogEntry entry)
			{
				if (m_entries->size() == m_entries->capacity())
				{
					auto grown = std::make_shared<std::vector<LogEntry>>();
					grown->reserve(std::max<std::size_t>(16, 2 * m_entries->size()));
					grown->insert(grown->end(), m_entries->begin(), m_entries->end());
					m_entries = std::move(grown);
				}
				m_entries->push_back(std::move(entry));
			}

			RuntimeLog view() const
			{
				return RuntimeLog(m_entries, m_entries->size());
			}

		private:
			std::shared_ptr<std::vector<LogEntry>> m_entries = std::make_shared<std::vector<LogEntry>>();
		};

		// Scalar reading of a potential or a current (Frame::value).
		double reading(const NetworkSolver::Value& value)
		{
			return value.ac == NetworkSolver::Complex() ? value.dc : effective(value);
		}
	}

	// All mutable state of a Simulation (03 section 1: no globals, a snapshot is a copy of this).
	struct SimulationState
	{
		// What one element of the last rebuild connects; elements are numbered like in the solver.
		struct ElementInfo
		{
			int component = -1;					// -1: wire segment
			std::array<int, 4> pins = { -1, -1, -1, -1 };	// pin index at a, b, secondaryA, secondaryB; -1 none
			int a = NetworkSolver::reference;	// solver nodes, for the label spreading
			int b = NetworkSolver::reference;
			double ratio = 0;					// transformer only
			bool connection = false;			// wire segment or closed contact
		};

		std::shared_ptr<const RuntimeModel> model;
		double dt = Simulation::defaultStep;
		std::int64_t steps = 0;

		std::vector<std::unique_ptr<Behaviour>> behaviours;		// per component; nullptr: inert
		std::vector<ElectricalPart*> electricalParts;			// per component; nullptr: no electrical pins
		std::vector<std::map<QString, int>> signalSlots;		// per component: signal or action name -> signalTable index
		std::vector<int> commandSlots;							// per device: signalTable index of `actuated`
		std::vector<std::map<QString, bool>> inputs;			// per component: input level per action
		std::vector<SignalValue> signalValues;					// per signalTable entry
		std::vector<bool> commands;								// per device, committed (visible from the next step)

		std::deque<Stimulus> queue;
		std::vector<Stimulus> stimulusLog;

		// Electrical engine.
		bool dirty = true;
		int solves = 0;
		std::shared_ptr<const ElectricalSolution> solution = std::make_shared<ElectricalSolution>();
		std::vector<ElementInfo> elements;
		NetworkSolver net;										// kept across rebuilds: same stamps, no new pattern analysis
		NetworkSolver* solver = nullptr;						// only during a rebuild
		std::vector<std::pair<int, QString>> labelRequests;		// solver node, label; only during a rebuild

		// Diagnostics.
		std::map<std::pair<int, QString>, Diagnostic> active;	// (component, code)
		LogStore log;
		std::map<int, std::vector<int>> marks;					// component -> wire segments it marked

		std::shared_ptr<const Frame> frame;

		double now() const { return double(steps) * dt; }

		// Solver node of a terminal of a component (ElectricalNetwork).
		int node(int component, int terminal) const
		{
			if (terminal >= 0)
				return model->components[std::size_t(component)].nodes.at(std::size_t(terminal));
			return terminal == ElectricalNetwork::ground ? NetworkSolver::reference : -2 - terminal;
		}

		int record(int element, int component, std::initializer_list<int> terminals, double ratio = 0, bool connection = false)
		{
			ElementInfo info;
			info.component = component;
			info.ratio = ratio;
			info.connection = connection;
			int k = 0;
			for (int terminal : terminals)
			{
				info.pins[std::size_t(k)] = terminal >= 0 ? terminal : -1;
				if (k == 0)
					info.a = node(component, terminal);
				else if (k == 1)
					info.b = node(component, terminal);
				++k;
			}
			elements.push_back(info);
			return element;
		}

		Diagnostic::Location componentLocation(int component) const
		{
			const InstancePath& path = model->components[std::size_t(component)].path;
			const InstancePath block(path.begin(), path.end() - 1);
			return { model->blocks.at(block), path.back(), block };
		}

		Diagnostic::Location segmentLocation(int segment) const
		{
			const RuntimeModel::WireSegment& wire = model->segments[std::size_t(segment)];
			return { model->blocks.at(wire.block), wire.wire, wire.block };
		}

		Diagnostic::Location elementLocation(int element) const
		{
			const int component = elements[std::size_t(element)].component;
			return component >= 0 ? componentLocation(component) : segmentLocation(element);
		}

		Diagnostic diagnostic(Diagnostic::Severity severity, const QString& code, const QStringList& arguments,
							  std::vector<Diagnostic::Location> locations) const
		{
			Diagnostic result;
			result.severity = severity;
			result.code = code;
			result.arguments = arguments;
			result.locations = std::move(locations);
			result.source = Diagnostic::Source::Runtime;
			result.time = now();
			return result;
		}

		void event(Diagnostic diagnostic)
		{
			log.push_back({ LogEntry::Kind::Event, std::move(diagnostic) });
		}

		bool applyStimulus(const Stimulus& stimulus)
		{
			const int component = model->component(stimulus.target);
			if (component < 0 || !model->components[std::size_t(component)].actions.count(stimulus.action))
				return false;
			bool& level = inputs[std::size_t(component)][stimulus.action];
			level = stimulus.kind == Stimulus::Kind::ToggleInput ? !level : stimulus.value;
			return true;
		}

		// Step 2: each action is on while any source is: its input level, or the committed command of the device.
		void setActions()
		{
			for (std::size_t c = 0; c < model->components.size(); ++c)
			{
				const RuntimeModel::Component& component = model->components[c];
				for (const auto& [key, binding] : component.actions)
				{
					const auto input = inputs[c].find(key);
					bool on = input != inputs[c].end() && input->second;
					if (component.device >= 0)
						for (const ActionSource& source : binding)
							on = on || (source.kind == ActionSource::Kind::Device && commands[std::size_t(component.device)]);
					const auto slot = signalSlots[c].find(key);
					if (slot != signalSlots[c].end())
						signalValues[std::size_t(slot->second)] = on;
				}
			}
		}

		// Step 5: each device command is the OR of its drivers.
		void commitCommands()
		{
			std::vector<bool> next(commands.size(), false);
			for (std::size_t c = 0; c < model->components.size(); ++c)
			{
				const RuntimeModel::Component& component = model->components[c];
				if (component.device < 0 || component.drives.isEmpty())
					continue;
				const auto slot = signalSlots[c].find(component.drives);
				if (slot != signalSlots[c].end() && truthy(signalValues[std::size_t(slot->second)]))
					next[std::size_t(component.device)] = true;
			}
			commands = next;
			for (std::size_t d = 0; d < commands.size(); ++d)
				if (commandSlots[d] >= 0)
					signalValues[std::size_t(commandSlots[d])] = bool(commands[d]);
		}

		// Step 3: rebuild the elements (wire segments first, so a segment's index is its element number) and solve.
		void solve()
		{
			CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
			++solves;
			dirty = false;
			CS_SIM_PROFILING_NONSCOPED_BLOCK("stamp", CS_COLOR_STAGE_3);
			net.clear();
			solver = &net;
			elements.clear();
			labelRequests.clear();
			for (std::size_t n = 0; n < model->nodes.size(); ++n)
				net.addNode();
			for (const RuntimeModel::WireSegment& segment : model->segments)
			{
				ElementInfo info;
				info.a = segment.a;
				info.b = segment.b;
				info.connection = true;
				elements.push_back(info);
				net.addResistance(segment.a, segment.b, ElectricalNetwork::wireResistance * segment.share);
			}
			for (std::size_t c = 0; c < electricalParts.size(); ++c)
			{
				if (!electricalParts[c])
					continue;
				ElectricalNetwork stampInto(*this, int(c));
				electricalParts[c]->stamp(stampInto);
			}
			solver = nullptr;
			CS_SIM_PROFILING_END_BLOCK;
			const NetworkSolver::Result result = net.solve();
			CS_SIM_PROFILING_NONSCOPED_BLOCK("labels and pin currents", CS_COLOR_STAGE_3);

			auto next = std::make_shared<ElectricalSolution>();
			next->nodes = result.nodes;
			next->currents = result.currents;

			// Labels spread through wires and closed contacts (web app solveAll()); the last request on a net wins.
			std::vector<int> parent(result.nodes.size());
			std::iota(parent.begin(), parent.end(), 0);
			auto find = [&parent](int x)
			{
				while (parent[std::size_t(x)] != x)
					x = parent[std::size_t(x)] = parent[std::size_t(parent[std::size_t(x)])];
				return x;
			};
			for (const ElementInfo& info : elements)
				if (info.connection && info.a >= 0 && info.b >= 0)
					parent[std::size_t(find(info.a))] = find(info.b);
			std::map<int, QString> netLabels;
			for (const auto& [node, name] : labelRequests)
				if (node >= 0)
					netLabels[find(node)] = name;
			next->labels.resize(result.nodes.size());
			for (std::size_t n = 0; n < next->labels.size(); ++n)
			{
				const auto it = netLabels.find(find(int(n)));
				if (it != netLabels.end())
					next->labels[n] = it->second;
			}

			// Pin currents: into a and out of b; a transformer's secondary current n * I leaves at secondaryA.
			next->pinCurrents.resize(model->components.size());
			for (std::size_t c = 0; c < model->components.size(); ++c)
				next->pinCurrents[c].resize(model->components[c].pins.size());
			for (std::size_t e = 0; e < elements.size(); ++e)
			{
				const ElementInfo& info = elements[e];
				if (info.component < 0)
					continue;
				const double share[] = { 1, -1, -info.ratio, info.ratio };
				for (std::size_t k = 0; k < info.pins.size(); ++k)
				{
					if (info.pins[k] < 0)
						continue;
					NetworkSolver::Value& into = next->pinCurrents[std::size_t(info.component)][std::size_t(info.pins[k])];
					into.dc += share[k] * result.currents[e].dc;
					into.ac += share[k] * result.currents[e].ac;
				}
			}
			solution = next;
			CS_SIM_PROFILING_END_BLOCK;

			if (!result.singularElements.empty())
			{
				std::vector<Diagnostic::Location> locations;
				for (int element : result.singularElements)
					locations.push_back(elementLocation(element));
				event(diagnostic(Diagnostic::Severity::Error, QStringLiteral("runtime.singular"), {}, locations));
			}
			if (!result.converged)
				event(diagnostic(Diagnostic::Severity::Error, QStringLiteral("runtime.noConvergence"), {},
								 { elementLocation(result.mostMovedElement) }));
		}
	};

	// ---- ElectricalNetwork ----------------------------------------------------

	int ElectricalNetwork::resistance(int a, int b, double ohm)
	{
		const int element = m_state.solver->addResistance(m_state.node(m_component, a), m_state.node(m_component, b), ohm);
		return m_state.record(element, m_component, { a, b });
	}

	int ElectricalNetwork::connection(int a, int b)
	{
		const int element = m_state.solver->addResistance(m_state.node(m_component, a), m_state.node(m_component, b), wireResistance);
		return m_state.record(element, m_component, { a, b }, 0, true);
	}

	int ElectricalNetwork::voltageSource(int plus, int minus, double dc, NetworkSolver::Complex ac)
	{
		const int element = m_state.solver->addVoltageSource(m_state.node(m_component, plus), m_state.node(m_component, minus), dc, ac);
		return m_state.record(element, m_component, { plus, minus });
	}

	int ElectricalNetwork::transformer(int a, int b, int secondaryA, int secondaryB, double ratio)
	{
		const int element = m_state.solver->addTransformer(m_state.node(m_component, a), m_state.node(m_component, b),
														   m_state.node(m_component, secondaryA), m_state.node(m_component, secondaryB), ratio);
		return m_state.record(element, m_component, { a, b, secondaryA, secondaryB }, ratio);
	}

	int ElectricalNetwork::tie(int terminal)
	{
		const int element = m_state.solver->addTie(m_state.node(m_component, terminal));
		return m_state.record(element, m_component, { terminal, ground });
	}

	int ElectricalNetwork::internalNode()
	{
		return -2 - m_state.solver->addNode();
	}

	void ElectricalNetwork::label(int terminal, const QString& name)
	{
		m_state.labelRequests.emplace_back(m_state.node(m_component, terminal), name);
	}

	// ---- StepContext ----------------------------------------------------------

	double StepContext::dt() const
	{
		return m_state.dt;
	}

	double StepContext::time() const
	{
		return m_state.now();
	}

	bool StepContext::action(const QString& key) const
	{
		const std::map<QString, int>& named = m_state.signalSlots[std::size_t(m_component)];
		const auto it = named.find(key);
		return it != named.end() && m_state.model->components[std::size_t(m_component)].actions.count(key)
			&& truthy(m_state.signalValues[std::size_t(it->second)]);
	}

	NetworkSolver::Value StepContext::potential(int pin) const
	{
		const int node = m_state.node(m_component, pin);
		return node >= 0 && std::size_t(node) < m_state.solution->nodes.size() ? m_state.solution->nodes[std::size_t(node)] : NetworkSolver::Value();
	}

	NetworkSolver::Value StepContext::current(int element) const
	{
		return element >= 0 && std::size_t(element) < m_state.solution->currents.size() ? m_state.solution->currents[std::size_t(element)]
																						  : NetworkSolver::Value();
	}

	void StepContext::setSignal(const QString& name, const SignalValue& value)
	{
		const std::map<QString, int>& named = m_state.signalSlots[std::size_t(m_component)];
		const auto it = named.find(name);
		if (it != named.end())
			m_state.signalValues[std::size_t(it->second)] = value;
	}

	void StepContext::markDirty()
	{
		m_state.dirty = true;
	}

	void StepContext::raise(const QString& code, const QStringList& arguments, Diagnostic::Severity severity)
	{
		const auto key = std::make_pair(m_component, code);
		if (m_state.active.count(key))
			return;
		Diagnostic raised = m_state.diagnostic(severity, code, arguments, { m_state.componentLocation(m_component) });
		m_state.active.emplace(key, raised);
		m_state.log.push_back({ LogEntry::Kind::Raised, raised });
	}

	void StepContext::clear(const QString& code)
	{
		const auto it = m_state.active.find(std::make_pair(m_component, code));
		if (it == m_state.active.end())
			return;
		Diagnostic cleared = it->second;
		cleared.time = m_state.now();
		m_state.log.push_back({ LogEntry::Kind::Cleared, cleared });
		m_state.active.erase(it);
	}

	void StepContext::reportShortCircuit(double current, double limit)
	{
		std::vector<Diagnostic::Location> locations = { m_state.componentLocation(m_component) };
		std::vector<int>& marked = m_state.marks[m_component];
		marked.clear();
		std::set<std::pair<InstancePath, Id>> wires;
		std::set<int> contacts;
		const std::vector<NetworkSolver::Value>& currents = m_state.solution->currents;
		for (std::size_t e = 0; e < currents.size() && e < m_state.elements.size(); ++e)
		{
			const SimulationState::ElementInfo& info = m_state.elements[e];
			if (!info.connection || currentMagnitude(currents[e]) <= limit)
				continue;
			if (info.component >= 0)
			{
				if (contacts.insert(info.component).second)
					locations.push_back(m_state.componentLocation(info.component));
				continue;
			}
			marked.push_back(int(e));
			const RuntimeModel::WireSegment& segment = m_state.model->segments[e];
			if (wires.insert({ segment.block, segment.wire }).second)
				locations.push_back(m_state.segmentLocation(int(e)));
		}
		m_state.event(m_state.diagnostic(Diagnostic::Severity::Error, QStringLiteral("runtime.shortCircuit"),
										 { QString::number(std::round(current)), QString::number(limit) }, locations));
	}

	void StepContext::clearShortCircuit()
	{
		m_state.marks.erase(m_component);
	}

	// ---- Frame ----------------------------------------------------------------

	std::optional<SignalValue> Frame::value(const SignalRef& ref) const
	{
		if (!model)
			return std::nullopt;
		if (ref.kind == SignalRef::Kind::Potential || ref.kind == SignalRef::Kind::Current)
		{
			InstancePath path = ref.path;
			path.push_back(ref.instance);
			const int component = model->component(path);
			if (component < 0)
				return std::nullopt;
			const std::vector<Id>& pins = model->components[std::size_t(component)].pins;
			const auto pin = std::find(pins.begin(), pins.end(), ref.pin);
			if (pin == pins.end())
				return std::nullopt;
			const std::size_t k = std::size_t(pin - pins.begin());
			NetworkSolver::Value value;
			if (ref.kind == SignalRef::Kind::Potential)
			{
				const std::size_t node = std::size_t(model->components[std::size_t(component)].nodes[k]);
				if (electrical && node < electrical->nodes.size())
					value = electrical->nodes[node];
			}
			else if (electrical && std::size_t(component) < electrical->pinCurrents.size())
				value = electrical->pinCurrents[std::size_t(component)][k];
			return SignalValue(reading(value));
		}
		const int slot = model->signal(ref);
		if (slot < 0 || std::size_t(slot) >= signalValues.size())
			return std::nullopt;
		return signalValues[std::size_t(slot)];
	}

	std::optional<SignalValue> Frame::value(const Project& project, const QUuid& root, const QString& notation) const
	{
		const SignalLookup lookup = signalFromText(project, root, notation);
		return lookup.ok() ? value(lookup.ref) : std::nullopt;
	}

	// ---- Simulation -----------------------------------------------------------

	Simulation::Simulation(std::shared_ptr<const RuntimeModel> model, double step)
		: m_state(std::make_unique<SimulationState>())
	{
		CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		SimulationState& s = *m_state;
		s.model = std::move(model);
		s.dt = step;
		const std::size_t componentCount = s.model->components.size();
		for (const RuntimeModel::Component& component : s.model->components)
		{
			s.behaviours.push_back(createBehaviour(component));
			s.electricalParts.push_back(dynamic_cast<ElectricalPart*>(s.behaviours.back().get()));
		}
		s.signalSlots.resize(componentCount);
		s.inputs.resize(componentCount);
		s.commandSlots.assign(s.model->devices.size(), -1);
		s.commands.assign(s.model->devices.size(), false);
		s.signalValues.assign(s.model->signalTable.size(), SignalValue(false));
		for (std::size_t i = 0; i < s.model->signalTable.size(); ++i)
		{
			const SignalRef& ref = s.model->signalTable[i];
			if (ref.kind == SignalRef::Kind::Command)
			{
				const int device = s.model->device(ref.path, ref.device);
				if (device >= 0)
					s.commandSlots[std::size_t(device)] = int(i);
				continue;
			}
			InstancePath path = ref.path;
			path.push_back(ref.instance);
			const int component = s.model->component(path);
			if (component >= 0)
				s.signalSlots[std::size_t(component)][ref.name] = int(i);
		}
		publish();
	}

	Simulation::~Simulation() = default;

	void Simulation::post(const Stimulus& stimulus)
	{
		std::deque<Stimulus>& queue = m_state->queue;
		const auto at = std::upper_bound(queue.begin(), queue.end(), stimulus.time,
										 [](double time, const Stimulus& queued) { return time < queued.time; });
		queue.insert(at, stimulus);
	}

	void Simulation::step()
	{
		CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		SimulationState& s = *m_state;
		const double now = s.now();

		// 1. Stimuli that are due, logged with the time they apply at.
		while (!s.queue.empty() && s.queue.front().time <= now + s.dt / 2)
		{
			Stimulus stimulus = s.queue.front();
			s.queue.pop_front();
			if (!s.applyStimulus(stimulus))
				continue;
			stimulus.time = now;
			s.stimulusLog.push_back(stimulus);
		}

		// 2. Actions from their bindings, then the behaviours react to them.
		CS_SIM_PROFILING_NONSCOPED_BLOCK("actions", CS_COLOR_STAGE_2);
		s.setActions();
		for (std::size_t c = 0; c < s.behaviours.size(); ++c)
		{
			if (!s.behaviours[c])
				continue;
			StepContext ctx(s, int(c));
			s.behaviours[c]->applyActions(ctx);
		}
		CS_SIM_PROFILING_END_BLOCK;

		// 3. The electrical engine solves only when something changed.
		if (s.dirty)
			s.solve();

		// 4. Components read the solution and advance.
		CS_SIM_PROFILING_NONSCOPED_BLOCK("update and commit", CS_COLOR_STAGE_2);
		for (std::size_t c = 0; c < s.behaviours.size(); ++c)
		{
			if (!s.behaviours[c])
				continue;
			StepContext ctx(s, int(c));
			s.behaviours[c]->update(ctx);
		}

		// 5. Device commands, visible from the next step (one-step rule). 6. Time.
		s.commitCommands();
		CS_SIM_PROFILING_END_BLOCK;
		++s.steps;
	}

	void Simulation::advance(double seconds)
	{
		const auto count = std::int64_t(std::floor(seconds / m_state->dt + 1e-9));
		for (std::int64_t k = 0; k < count; ++k)
			step();
		publish();
	}

	double Simulation::time() const
	{
		return m_state->now();
	}

	std::shared_ptr<const Frame> Simulation::frame() const
	{
		return m_state->frame;
	}

	const std::vector<Stimulus>& Simulation::stimulusLog() const
	{
		return m_state->stimulusLog;
	}

	int Simulation::solveCount() const
	{
		return m_state->solves;
	}

	void Simulation::publish()
	{
		CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		const SimulationState& s = *m_state;
		auto published = std::make_shared<Frame>();
		published->time = s.now();
		published->model = s.model;
		published->electrical = s.solution;
		published->signalValues = s.signalValues;
		std::set<int> marked;
		for (const auto& entry : s.marks)
			marked.insert(entry.second.begin(), entry.second.end());
		published->overCurrentSegments.assign(marked.begin(), marked.end());
		for (const auto& entry : s.active)
			published->active.push_back(entry.second);
		published->log = s.log.view();
		m_state->frame = published;
	}
}
