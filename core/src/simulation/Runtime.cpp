// @file Runtime.cpp
// @brief Simulation step (03 section 4), stimuli, electrical engine (section 3), runtime diagnostics (section 7), frames.
// The logic engine (T-197) is LogicEngine.cpp; its phase 3b, commit, findings and recording are driven from here.
#include "LogicEngine.h"
#include "model/Keys.h"
#include "simulation/Behaviour.h"
#include "simulation/Measurements.h"
#include <Eigen/SparseCholesky>
#include <Eigen/SparseCore>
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

			std::size_t size() const
			{
				return m_entries->size();
			}

			// Keeps the first `size` entries (a restored snapshot). They move to a new store: frames keep the old one.
			void truncate(std::size_t size)
			{
				if (size >= m_entries->size())
					return;
				auto kept = std::make_shared<std::vector<LogEntry>>();
				kept->reserve(std::max<std::size_t>(16, 2 * size));
				kept->insert(kept->end(), m_entries->begin(), m_entries->begin() + std::ptrdiff_t(size));
				m_entries = std::move(kept);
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
		// One element of the last rebuild: the wire segments (in RuntimeModel::segments order), then what the parts
		// stamped. Ideal connections (wire segments, closed contacts) are no solver elements: they join their nodes
		// into one solver node, and their currents are derived after the solve (deriveConnectionCurrents()).
		struct ElementInfo
		{
			enum class Kind { Connection, Resistance, VoltageSource, Transformer, Tie, Impedance };

			Kind kind = Kind::Connection;
			int component = -1;					// -1: wire segment
			std::array<int, 4> pins = { -1, -1, -1, -1 };	// pin index at a, b, secondaryA, secondaryB; -1 none
			// Runtime nodes at a, b, secondaryA, secondaryB: RuntimeModel::nodes, then the internal nodes of this
			// rebuild; NetworkSolver::reference for the reference or none.
			std::array<int, 4> nodes = { NetworkSolver::reference, NetworkSolver::reference, NetworkSolver::reference, NetworkSolver::reference };
			double value = 0;					// ohm (an impedance: DC ohm), DC volt, ratio; a connection: its conductance in the current split
			NetworkSolver::Complex ac;			// voltage source: AC phasor; impedance: AC ohm
			double ratio = 0;					// transformer only
			bool connection = false;			// wire segment or closed contact
		};

		std::shared_ptr<const RuntimeModel> model;
		double dt = Simulation::defaultStep;
		std::int64_t steps = 0;

		std::vector<std::unique_ptr<Behaviour>> behaviours;		// per component; nullptr: inert
		std::vector<ElectricalPart*> electricalParts;			// per component; nullptr: no electrical pins
		std::vector<LogicPart*> logicParts;						// per component; nullptr: no logic part (T-197)
		std::vector<std::map<QString, int>> signalSlots;		// per component: signal or action name -> signalTable index
		std::vector<int> commandSlots;							// per device: signalTable index of `actuated`
		std::vector<std::map<QString, bool>> inputs;			// per component: input level per action
		std::vector<std::map<QString, double>> analogValues;	// per component: value per analog action (T-180)
		std::vector<SignalValue> signalValues;					// per signalTable entry; changed through setValue()
		std::vector<char> changedFlags;							// per signalTable entry: listed in `changed`
		std::vector<int> changed;								// signalTable entries set to a new value in this step
		std::vector<bool> commands;								// per device, committed (visible from the next step)

		std::deque<Stimulus> queue;
		std::vector<Stimulus> stimulusLog;

		// Electrical engine.
		bool dirty = true;
		int solves = 0;
		std::shared_ptr<const ElectricalSolution> solution = std::make_shared<ElectricalSolution>();
		std::vector<ElementInfo> elements;
		NetworkSolver net;										// kept across rebuilds: same stamps, no new pattern analysis
		std::vector<int> solverOwner;							// per solver element: the element it stands for
		std::vector<int> wireNet;								// per RuntimeModel node: its net through the wire segments; -1 off the electrical domain
		int wireNets = 0;										// solver nodes 0 .. wireNets - 1, fixed for the model
		std::vector<char> electricalSegments;					// per RuntimeModel segment: 1 when it joins electrical nodes (T-196)
		int internalNodes = 0;									// of the current rebuild
		std::vector<std::pair<int, QString>> labelRequests;		// runtime node, label; only during a rebuild

		// Logic engine (T-197): net values, the queue, the findings. Copied whole into a snapshot.
		LogicEngine logic;

		// Diagnostics.
		std::map<std::pair<int, QString>, Diagnostic> active;	// (component, code)
		LogStore log;
		std::map<int, std::vector<int>> marks;					// component -> wire segments it marked

		std::shared_ptr<const Frame> frame;

		// Recording (T-172): the signalTable entries, then the added traces.
		struct AddedTrace
		{
			SignalRef ref;
			int component = -1;
			std::size_t pin = 0;	// index into the component's pins
		};
		static constexpr double addedTolerance = 1e-9;	// relative change that records an added trace
		TraceRecorder recorder;
		std::vector<AddedTrace> added;

		double now() const { return double(steps) * dt; }

		void setValue(int slot, const SignalValue& value)
		{
			SignalValue& held = signalValues[std::size_t(slot)];
			if (held == value)
				return;
			held = value;
			if (!changedFlags[std::size_t(slot)])
			{
				changedFlags[std::size_t(slot)] = 1;
				changed.push_back(slot);
			}
		}

		// The reading of an added trace in the current solution (as Frame::value).
		double addedValue(const AddedTrace& trace) const
		{
			if (trace.ref.kind == SignalRef::Kind::Measure)
				return measurement(*model, *solution, trace.component, trace.ref.name).value_or(0.0);
			NetworkSolver::Value value;
			if (trace.ref.kind == SignalRef::Kind::Potential)
			{
				const std::size_t node = std::size_t(model->components[std::size_t(trace.component)].nodes[trace.pin]);
				if (node < solution->nodes.size())
					value = solution->nodes[node];
			}
			else if (std::size_t(trace.component) < solution->pinCurrents.size())
				value = solution->pinCurrents[std::size_t(trace.component)][trace.pin];
			return reading(value);
		}

		// Recorder layout: the signalTable entries, then one trace per logic net (T-197), then the added traces.
		std::size_t logicTraceBase() const { return model->signalTable.size(); }
		std::size_t addedTraceBase() const { return model->signalTable.size() + model->logicNets.size(); }

		// Step 6: the changed signals, the changed logic nets and the added traces at the time after the step, then the cap.
		void recordStep()
		{
			CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
			const double time = now();
			for (int slot : changed)
			{
				changedFlags[std::size_t(slot)] = 0;
				recorder.record(std::size_t(slot), time, signalValues[std::size_t(slot)]);
			}
			changed.clear();
			if (!logic.empty())
				for (int net : logic.takeChanged())
					recorder.record(logicTraceBase() + std::size_t(net), time, Logic::toSignal(logic.netValues()[std::size_t(net)]));
			const std::size_t first = addedTraceBase();
			for (std::size_t k = 0; k < added.size(); ++k)
				recorder.record(first + k, time, SignalValue(addedValue(added[k])), addedTolerance);
			const bool truncated = recorder.truncated();
			if (recorder.enforceLimit() && !truncated)
				event(diagnostic(Diagnostic::Severity::Info, QStringLiteral("sim.traceTruncated"), { QString::number(recorder.limit()) }, {}));
		}

		// Phase 3b (T-197): the logic settles; its findings are raised and cleared at the parts.
		void settleLogic()
		{
			CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
			const LogicEngine::Findings findings = logic.settle([this](int component) {
				LogicContext ctx(*this, component, false);
				logicParts[std::size_t(component)]->evaluate(ctx);
			});
			for (int component : findings.oscillationCleared)
				StepContext(*this, component).clear(kLogicOscillation);
			for (int component : findings.conflictsCleared)
				StepContext(*this, component).clear(kLogicConflict);
			for (const auto& [component, values] : findings.conflictsRaised)
				StepContext(*this, component).raise(kLogicConflict, values, Diagnostic::Severity::Error);
			for (int component : findings.oscillationRaised)
				StepContext(*this, component).raise(kLogicOscillation, { QString::number(LogicEngine::deltaLimit) }, Diagnostic::Severity::Error);
		}

		// Step 5 (T-197): every logic part evaluated in this step commits its state once; then the parts woken for the next
		// step are queued.
		void commitLogic()
		{
			for (int component : logic.takeEvaluated())
			{
				LogicContext ctx(*this, component, true);
				logicParts[std::size_t(component)]->commit(ctx);
			}
			logic.endStep();
		}

		static inline const QString kLogicConflict = QStringLiteral("runtime.logicConflict");
		static inline const QString kLogicOscillation = QStringLiteral("runtime.logicOscillation");

		// Runtime node of a terminal of a component (ElectricalNetwork): a model node, the reference, or an
		// internal node (numbered after the model nodes).
		int node(int component, int terminal) const
		{
			if (terminal >= 0)
				return model->components[std::size_t(component)].nodes.at(std::size_t(terminal));
			return terminal == ElectricalNetwork::ground ? NetworkSolver::reference : -2 - terminal;
		}

		// Adds an element stamped by `component`; returns its element number.
		int record(int component, ElementInfo::Kind kind, std::initializer_list<int> terminals, double value = 0,
				   NetworkSolver::Complex ac = {})
		{
			ElementInfo info;
			info.kind = kind;
			info.component = component;
			info.value = value;
			info.ac = ac;
			info.ratio = kind == ElementInfo::Kind::Transformer ? value : 0;
			info.connection = kind == ElementInfo::Kind::Connection;
			std::size_t k = 0;
			for (int terminal : terminals)
			{
				info.pins[k] = terminal >= 0 ? terminal : -1;
				info.nodes[k] = node(component, terminal);
				++k;
			}
			elements.push_back(info);
			return int(elements.size()) - 1;
		}

		// The wire nets: runtime nodes joined by wire segments, numbered in the order of their lowest node. Fixed
		// for the model. Only electrical nodes and segments (T-196): a logic net is no unknown of the electrical engine, so an
		// electrical-only model keeps its numbering.
		void findWireNets()
		{
			electricalSegments.assign(model->segments.size(), 1);
			for (std::size_t s = 0; s < model->segments.size(); ++s)
				electricalSegments[s] = model->nodes[std::size_t(model->segments[s].a)].domain == Keys::kElectrical ? 1 : 0;
			std::vector<int> parent(model->nodes.size());
			std::iota(parent.begin(), parent.end(), 0);
			auto find = [&parent](int x)
			{
				while (parent[std::size_t(x)] != x)
					x = parent[std::size_t(x)] = parent[std::size_t(parent[std::size_t(x)])];
				return x;
			};
			for (std::size_t s = 0; s < model->segments.size(); ++s)
			{
				if (!electricalSegments[s])
					continue;
				const int a = find(model->segments[s].a);
				const int b = find(model->segments[s].b);
				parent[std::size_t(std::max(a, b))] = std::min(a, b);
			}
			wireNet.assign(model->nodes.size(), -1);
			wireNets = 0;
			for (std::size_t n = 0; n < model->nodes.size(); ++n)
			{
				if (model->nodes[n].domain != Keys::kElectrical)
					continue;
				const int root = find(int(n));
				wireNet[n] = root == int(n) ? wireNets++ : wireNet[std::size_t(root)];
			}
		}

		// Currents of the ideal connections (wire segments, closed contacts), derived from the currents of the solved
		// elements. Per net, the current the elements draw at each point is spread over the net's connections as the
		// flow through equal conductances (a drawn wire segment and a contact 1 each; the pieces of a split segment
		// 1 / share, so in series they make up the drawn segment): the minimum-norm solution of KCL and the split
		// the former 10 mohm wires gave, without any absolute resistance. Tree nets are peeled leaf by leaf; what
		// remains (the loops) is a small Laplacian solve. DC and the AC phasor alike.
		void deriveConnectionCurrents(std::vector<NetworkSolver::Value>& currents, std::size_t nodeCount) const
		{
			CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_3);
			// What has to leave each node through its connections: minus the current into the elements there.
			std::vector<NetworkSolver::Value> excess(nodeCount);
			std::vector<int> edges;
			std::vector<int> degree(nodeCount, 0);
			for (std::size_t e = 0; e < elements.size(); ++e)
			{
				const ElementInfo& info = elements[e];
				if (info.connection)
				{
					currents[e] = {};
					if (info.nodes[0] >= 0 && info.nodes[1] >= 0 && info.nodes[0] != info.nodes[1])
					{
						edges.push_back(int(e));
						++degree[std::size_t(info.nodes[0])];
						++degree[std::size_t(info.nodes[1])];
					}
					continue;
				}
				const double share[] = { 1, -1, -info.ratio, info.ratio };
				for (std::size_t k = 0; k < info.nodes.size(); ++k)
				{
					if (info.nodes[k] < 0)
						continue;
					NetworkSolver::Value& out = excess[std::size_t(info.nodes[k])];
					out.dc -= share[k] * currents[e].dc;
					out.ac -= share[k] * currents[e].ac;
				}
			}
			if (edges.empty())
				return;

			// Incidence lists (CSR).
			std::vector<int> first(nodeCount + 1, 0);
			for (std::size_t n = 0; n < nodeCount; ++n)
				first[n + 1] = first[n] + degree[n];
			std::vector<int> incident(static_cast<std::size_t>(first[nodeCount]));
			{
				std::vector<int> fill(first.begin(), first.end() - 1);
				for (int e : edges)
					for (std::size_t k = 0; k < 2; ++k)
						incident[std::size_t(fill[std::size_t(elements[std::size_t(e)].nodes[k])]++)] = e;
			}

			// Peel the leaves: a node with one connection left sends its excess through it.
			std::vector<char> done(elements.size(), 0);
			std::vector<int> leaves;
			for (std::size_t n = 0; n < nodeCount; ++n)
				if (degree[n] == 1)
					leaves.push_back(int(n));
			while (!leaves.empty())
			{
				const int u = leaves.back();
				leaves.pop_back();
				if (degree[std::size_t(u)] != 1)
					continue;
				int edge = -1;
				for (int i = first[std::size_t(u)]; i < first[std::size_t(u) + 1] && edge < 0; ++i)
					if (!done[std::size_t(incident[std::size_t(i)])])
						edge = incident[std::size_t(i)];
				const ElementInfo& info = elements[std::size_t(edge)];
				const bool forward = info.nodes[0] == u;
				const int v = forward ? info.nodes[1] : info.nodes[0];
				NetworkSolver::Value& from = excess[std::size_t(u)];
				const double sign = forward ? 1 : -1;
				currents[std::size_t(edge)] = { sign * from.dc, sign * from.ac };
				excess[std::size_t(v)].dc += from.dc;
				excess[std::size_t(v)].ac += from.ac;
				from = {};
				done[std::size_t(edge)] = 1;
				--degree[std::size_t(u)];
				if (--degree[std::size_t(v)] == 1)
					leaves.push_back(v);
			}

			// The loops left: per connected part, L phi = excess with its root node held at 0; flow = g (phi_a - phi_b).
			std::vector<int> loopEdges;
			for (int e : edges)
				if (!done[std::size_t(e)])
					loopEdges.push_back(e);
			if (loopEdges.empty())
				return;
			std::vector<int> parent(nodeCount);
			std::iota(parent.begin(), parent.end(), 0);
			auto find = [&parent](int x)
			{
				while (parent[std::size_t(x)] != x)
					x = parent[std::size_t(x)] = parent[std::size_t(parent[std::size_t(x)])];
				return x;
			};
			for (int e : loopEdges)
			{
				const int a = find(elements[std::size_t(e)].nodes[0]);
				const int b = find(elements[std::size_t(e)].nodes[1]);
				parent[std::size_t(std::max(a, b))] = std::min(a, b);
			}
			std::vector<int> unknown(nodeCount, -1);	// -1: not in a loop, or held at 0 (the root of its part)
			int unknowns = 0;
			for (int e : loopEdges)
				for (std::size_t k = 0; k < 2; ++k)
				{
					const int n = elements[std::size_t(e)].nodes[k];
					if (unknown[std::size_t(n)] < 0 && find(n) != n)
						unknown[std::size_t(n)] = unknowns++;
				}
			std::vector<Eigen::Triplet<double>> laplacian;
			for (int e : loopEdges)
			{
				const ElementInfo& info = elements[std::size_t(e)];
				const int a = unknown[std::size_t(info.nodes[0])];
				const int b = unknown[std::size_t(info.nodes[1])];
				if (a >= 0)
					laplacian.emplace_back(a, a, info.value);
				if (b >= 0)
					laplacian.emplace_back(b, b, info.value);
				if (a >= 0 && b >= 0)
				{
					laplacian.emplace_back(a, b, -info.value);
					laplacian.emplace_back(b, a, -info.value);
				}
			}
			Eigen::SparseMatrix<double> matrix(unknowns, unknowns);
			matrix.setFromTriplets(laplacian.begin(), laplacian.end());
			Eigen::MatrixXd rhs(unknowns, 3);
			for (std::size_t n = 0; n < nodeCount; ++n)
				if (unknown[n] >= 0)
				{
					rhs(unknown[n], 0) = excess[n].dc;
					rhs(unknown[n], 1) = excess[n].ac.real();
					rhs(unknown[n], 2) = excess[n].ac.imag();
				}
			const Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> ldlt(matrix);
			const Eigen::MatrixXd phi = ldlt.solve(rhs);
			auto at = [&](int node, Eigen::Index column)
			{
				const int k = unknown[std::size_t(node)];
				return k < 0 ? 0.0 : phi(k, column);
			};
			for (int e : loopEdges)
			{
				const ElementInfo& info = elements[std::size_t(e)];
				const int a = info.nodes[0];
				const int b = info.nodes[1];
				currents[std::size_t(e)].dc = info.value * (at(a, 0) - at(b, 0));
				currents[std::size_t(e)].ac = info.value * NetworkSolver::Complex(at(a, 1) - at(b, 1), at(a, 2) - at(b, 2));
			}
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

		// Applies a due stimulus; false when it does not apply (it is not logged then). A SetInput or ToggleInput needs
		// a boolean action, a SetAnalog or Adjust an analog one; a SetParameter a tunable parameter that the behaviour
		// takes (else the event sim.notTunable).
		bool applyStimulus(const Stimulus& stimulus)
		{
			const int component = model->component(stimulus.target);
			if (component < 0)
				return false;
			const RuntimeModel::Component& part = model->components[std::size_t(component)];
			if (stimulus.kind == Stimulus::Kind::SetParameter)
			{
				Behaviour* behaviour = behaviours[std::size_t(component)].get();
				const bool tunable = std::binary_search(part.tunable.begin(), part.tunable.end(), stimulus.action);
				if (!tunable || !behaviour || !behaviour->setParameter(stimulus.action, LiteralValue(stimulus.amount)))
				{
					event(diagnostic(Diagnostic::Severity::Warning, QStringLiteral("sim.notTunable"), { stimulus.action }, { componentLocation(component) }));
					return false;
				}
				dirty = true;
				if (logicParts[std::size_t(component)])
					logic.schedule(component);	// a logic preset (T-197): evaluated again in this step
				return true;
			}
			if (!part.actions.count(stimulus.action))
				return false;
			const auto analog = part.analog.find(stimulus.action);
			const bool analogKind = stimulus.kind == Stimulus::Kind::SetAnalog || stimulus.kind == Stimulus::Kind::Adjust;
			if (analogKind != (analog != part.analog.end()))
				return false;
			if (analogKind)
			{
				double& value = analogValues[std::size_t(component)][stimulus.action];
				const AnalogRange& range = analog->second.range;
				value = range.clamped(stimulus.kind == Stimulus::Kind::SetAnalog ? stimulus.amount : value + stimulus.amount * range.step);
				return true;
			}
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
					if (component.analog.count(key))
					{
						// Analog (T-180): the value the inputs left; a device source has no value to give yet.
						const auto slot = signalSlots[c].find(key);
						if (slot != signalSlots[c].end())
							setValue(slot->second, analogValues[c][key]);
						continue;
					}
					const auto input = inputs[c].find(key);
					bool on = input != inputs[c].end() && input->second;
					if (component.device >= 0)
						for (const ActionSource& source : binding)
							on = on || (source.kind == ActionSource::Kind::Device && commands[std::size_t(component.device)]);
					const auto slot = signalSlots[c].find(key);
					if (slot != signalSlots[c].end())
						setValue(slot->second, on);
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
					setValue(commandSlots[d], bool(commands[d]));
		}

		// Step 3: rebuild the elements (wire segments first, so a segment's index is its element number) and solve.
		void solve()
		{
			CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
			++solves;
			dirty = false;
			CS_SIM_PROFILING_NONSCOPED_BLOCK("stamp", CS_COLOR_STAGE_3);
			elements.clear();
			labelRequests.clear();
			internalNodes = 0;
			for (std::size_t s = 0; s < model->segments.size(); ++s)
			{
				// A segment of another domain (T-196) keeps its element number (= segment index) but stamps nothing: no
				// nodes, no connection, current 0.
				ElementInfo info;
				if (electricalSegments[s])
				{
					const RuntimeModel::WireSegment& segment = model->segments[s];
					info.nodes[0] = segment.a;
					info.nodes[1] = segment.b;
					info.value = segment.share > 0 ? 1 / segment.share : 1;
					info.connection = true;
				}
				elements.push_back(info);
			}
			for (std::size_t c = 0; c < electricalParts.size(); ++c)
			{
				if (!electricalParts[c])
					continue;
				ElectricalNetwork stampInto(*this, int(c));
				electricalParts[c]->stamp(stampInto);
			}
			const std::size_t modelNodes = model->nodes.size();
			const std::size_t runtimeNodes = modelNodes + std::size_t(internalNodes);

			// One solver node per net: the wire nets (fixed), joined by the closed contacts to the lowest of them.
			// The matrix keeps its size when a contact switches (a joined net's node is left unused), so a
			// switching pattern settles and is not analysed again.
			std::vector<int> joined(static_cast<std::size_t>(wireNets));
			std::iota(joined.begin(), joined.end(), 0);
			auto findNet = [&joined](int x)
			{
				while (joined[std::size_t(x)] != x)
					x = joined[std::size_t(x)] = joined[std::size_t(joined[std::size_t(x)])];
				return x;
			};
			for (const ElementInfo& info : elements)
				if (info.connection && info.component >= 0 && info.nodes[0] >= 0 && std::size_t(info.nodes[0]) < modelNodes && info.nodes[1] >= 0
					&& std::size_t(info.nodes[1]) < modelNodes)
				{
					if (wireNet[std::size_t(info.nodes[0])] < 0 || wireNet[std::size_t(info.nodes[1])] < 0)
						continue;	// a pin of another domain: not in the electrical engine (T-196)
					const int a = findNet(wireNet[std::size_t(info.nodes[0])]);
					const int b = findNet(wireNet[std::size_t(info.nodes[1])]);
					joined[std::size_t(std::max(a, b))] = std::min(a, b);
				}
			const int solverNodes = wireNets + internalNodes;
			auto solverNode = [&](int node)
			{
				if (node < 0)
					return NetworkSolver::reference;
				if (std::size_t(node) >= modelNodes)
					return wireNets + node - int(modelNodes);
				const int wire = wireNet[std::size_t(node)];
				return wire < 0 ? NetworkSolver::reference : findNet(wire);	// another domain (T-196): no unknown
			};

			// A voltage source or a transformer secondary in a loop of ideal sources and connections has no finite
			// solution. Every such source of a connected part that holds a loop (as many sources as nodes) gets the
			// fault resistance in series: a short then draws voltage / faultResistance, and ideal parallel sources
			// share their load.
			std::vector<int> sourceRoot(std::size_t(solverNodes) + 1);	// the last entry is the reference
			std::iota(sourceRoot.begin(), sourceRoot.end(), 0);
			auto findSource = [&sourceRoot, solverNodes](int node)
			{
				int x = node < 0 ? solverNodes : node;
				while (sourceRoot[std::size_t(x)] != x)
					x = sourceRoot[std::size_t(x)] = sourceRoot[std::size_t(sourceRoot[std::size_t(x)])];
				return x;
			};
			auto sourceEnds = [&](const ElementInfo& info)
			{
				const bool transformer = info.kind == ElementInfo::Kind::Transformer;
				return std::make_pair(solverNode(info.nodes[transformer ? 2 : 0]), solverNode(info.nodes[transformer ? 3 : 1]));
			};
			auto isSource = [](const ElementInfo& info)
			{
				return info.kind == ElementInfo::Kind::VoltageSource || info.kind == ElementInfo::Kind::Transformer;
			};
			std::vector<int> sourceEdges(sourceRoot.size(), 0);
			std::vector<int> sourceVertices(sourceRoot.size(), 0);
			std::vector<char> touched(sourceRoot.size(), 0);
			bool anySource = false;
			for (const ElementInfo& info : elements)
				if (isSource(info))
				{
					anySource = true;
					const std::pair<int, int> ends = sourceEnds(info);
					touched[std::size_t(ends.first < 0 ? solverNodes : ends.first)] = 1;
					touched[std::size_t(ends.second < 0 ? solverNodes : ends.second)] = 1;
					sourceRoot[std::size_t(findSource(ends.first))] = findSource(ends.second);
				}
			std::vector<char> faulted(sourceRoot.size(), 0);
			if (anySource)
			{
				for (const ElementInfo& info : elements)
					if (isSource(info))
						++sourceEdges[std::size_t(findSource(sourceEnds(info).first))];
				for (std::size_t n = 0; n < touched.size(); ++n)
					if (touched[n])
						++sourceVertices[std::size_t(findSource(int(n)))];
				for (std::size_t n = 0; n < sourceRoot.size(); ++n)
					faulted[n] = sourceEdges[n] > 0 && sourceEdges[n] >= sourceVertices[n];
			}

			// Into the solver: everything but the connections.
			net.clear();
			solverOwner.clear();
			for (int n = 0; n < solverNodes; ++n)
				net.addNode();
			for (std::size_t e = 0; e < elements.size(); ++e)
			{
				const ElementInfo& info = elements[e];
				const int a = solverNode(info.nodes[0]);
				const int b = solverNode(info.nodes[1]);
				const bool fault = isSource(info) && faulted[std::size_t(findSource(sourceEnds(info).first))];
				switch (info.kind)
				{
				case ElementInfo::Kind::Connection:
					continue;
				case ElementInfo::Kind::Resistance:
					net.addResistance(a, b, info.value);
					break;
				case ElementInfo::Kind::Tie:
					net.addTie(a);
					break;
				case ElementInfo::Kind::Impedance:
					net.addImpedance(a, b, info.value, info.ac);
					break;
				case ElementInfo::Kind::VoltageSource:
					if (fault)
					{
						const int inner = net.addNode();
						solverOwner.push_back(int(e));
						net.addResistance(a, inner, ElectricalNetwork::faultResistance);
						net.addVoltageSource(inner, b, info.value, info.ac);
					}
					else
						net.addVoltageSource(a, b, info.value, info.ac);
					break;
				case ElementInfo::Kind::Transformer:
				{
					const int secondaryA = solverNode(info.nodes[2]);
					const int secondaryB = solverNode(info.nodes[3]);
					if (fault)
					{
						const int inner = net.addNode();
						solverOwner.push_back(int(e));
						net.addResistance(secondaryA, inner, ElectricalNetwork::faultResistance);
						net.addTransformer(a, b, inner, secondaryB, info.ratio);
					}
					else
						net.addTransformer(a, b, secondaryA, secondaryB, info.ratio);
					break;
				}
				}
				solverOwner.push_back(int(e));
			}
			CS_SIM_PROFILING_END_BLOCK;
			const NetworkSolver::Result result = net.solve();
			CS_SIM_PROFILING_NONSCOPED_BLOCK("labels and pin currents", CS_COLOR_STAGE_3);

			auto next = std::make_shared<ElectricalSolution>();
			next->solverNodes = int(result.nodes.size());
			next->nodes.resize(runtimeNodes);
			for (std::size_t n = 0; n < runtimeNodes; ++n)
			{
				const int solved = solverNode(int(n));
				if (solved >= 0)
					next->nodes[n] = result.nodes[std::size_t(solved)];	// a node of another domain stays 0 (T-196)
			}
			next->nets.resize(modelNodes);
			for (std::size_t n = 0; n < modelNodes; ++n)
				next->nets[n] = solverNode(int(n));
			next->currents.resize(elements.size());
			for (std::size_t s = 0; s < solverOwner.size(); ++s)
				next->currents[std::size_t(solverOwner[s])] = result.currents[s];	// a fault resistance comes first, its source overwrites it
			deriveConnectionCurrents(next->currents, runtimeNodes);

			// Labels spread through wires and closed contacts (web app solveAll()); the last request on a net wins.
			std::vector<int> parent(runtimeNodes);
			std::iota(parent.begin(), parent.end(), 0);
			auto find = [&parent](int x)
			{
				while (parent[std::size_t(x)] != x)
					x = parent[std::size_t(x)] = parent[std::size_t(parent[std::size_t(x)])];
				return x;
			};
			for (const ElementInfo& info : elements)
				if (info.connection && info.nodes[0] >= 0 && info.nodes[1] >= 0)
					parent[std::size_t(find(info.nodes[0]))] = find(info.nodes[1]);
			std::map<int, QString> netLabels;
			for (const auto& [node, name] : labelRequests)
				if (node >= 0)
					netLabels[find(node)] = name;
			next->labels.resize(runtimeNodes);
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
					into.dc += share[k] * next->currents[e].dc;
					into.ac += share[k] * next->currents[e].ac;
				}
			}
			solution = next;
			CS_SIM_PROFILING_END_BLOCK;

			if (!result.singularElements.empty())
			{
				std::set<int> failing;
				for (int element : result.singularElements)
					failing.insert(solverOwner[std::size_t(element)]);
				std::vector<Diagnostic::Location> locations;
				for (int element : failing)
					locations.push_back(elementLocation(element));
				event(diagnostic(Diagnostic::Severity::Error, QStringLiteral("runtime.singular"), {}, locations));
			}
			if (!result.converged)
				event(diagnostic(Diagnostic::Severity::Error, QStringLiteral("runtime.noConvergence"), {},
								 { elementLocation(solverOwner[std::size_t(result.mostMovedElement)]) }));
		}
	};

	// What Simulation::snapshot() copies of the SimulationState (T-183): everything a step reads or changes, except the
	// recording and the logs (only their length) and the solver (only its pattern, NetworkSolver::pattern()).
	struct SimulationSnapshot
	{
		const SimulationState* source = nullptr;	// restore() takes only its own simulation's snapshots
		std::int64_t steps = 0;
		std::vector<std::unique_ptr<Behaviour>> behaviours;	// clones; nullptr: inert
		std::vector<std::map<QString, bool>> inputs;
		std::vector<std::map<QString, double>> analogValues;
		std::vector<SignalValue> signalValues;
		std::vector<bool> commands;
		std::deque<Stimulus> queue;
		std::size_t stimuli = 0;	// length of the stimulus log
		bool dirty = true;
		std::shared_ptr<const ElectricalSolution> solution;
		std::vector<SimulationState::ElementInfo> elements;
		std::vector<int> solverOwner;
		int internalNodes = 0;
		std::shared_ptr<const NetworkSolver::Pattern> pattern;
		std::map<std::pair<int, QString>, Diagnostic> active;
		std::size_t logEntries = 0;	// length of the runtime log
		std::map<int, std::vector<int>> marks;
		LogicEngine logic;			// net values, driver values, the queue and the findings (T-197)
	};

	// ---- ElectricalNetwork ----------------------------------------------------

	int ElectricalNetwork::resistance(int a, int b, double ohm)
	{
		return m_state.record(m_component, SimulationState::ElementInfo::Kind::Resistance, { a, b }, ohm);
	}

	int ElectricalNetwork::impedance(int a, int b, double dcOhm, NetworkSolver::Complex acOhm)
	{
		return m_state.record(m_component, SimulationState::ElementInfo::Kind::Impedance, { a, b }, dcOhm, acOhm);
	}

	int ElectricalNetwork::connection(int a, int b)
	{
		return m_state.record(m_component, SimulationState::ElementInfo::Kind::Connection, { a, b }, 1);
	}

	int ElectricalNetwork::voltageSource(int plus, int minus, double dc, NetworkSolver::Complex ac)
	{
		return m_state.record(m_component, SimulationState::ElementInfo::Kind::VoltageSource, { plus, minus }, dc, ac);
	}

	int ElectricalNetwork::transformer(int a, int b, int secondaryA, int secondaryB, double ratio)
	{
		return m_state.record(m_component, SimulationState::ElementInfo::Kind::Transformer, { a, b, secondaryA, secondaryB }, ratio);
	}

	int ElectricalNetwork::tie(int terminal)
	{
		return m_state.record(m_component, SimulationState::ElementInfo::Kind::Tie, { terminal, ground });
	}

	int ElectricalNetwork::internalNode()
	{
		return -2 - (int(m_state.model->nodes.size()) + m_state.internalNodes++);
	}

	void ElectricalNetwork::label(int terminal, const QString& name)
	{
		m_state.labelRequests.emplace_back(m_state.node(m_component, terminal), name);
	}

	double ElectricalNetwork::frequency() const
	{
		return m_state.model->frequency;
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

	double StepContext::analog(const QString& key) const
	{
		const std::map<QString, double>& values = m_state.analogValues[std::size_t(m_component)];
		const auto it = values.find(key);
		return it != values.end() ? it->second : 0.0;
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
			m_state.setValue(it->second, value);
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

	void StepContext::setArguments(const QString& code, const QStringList& arguments)
	{
		const auto it = m_state.active.find(std::make_pair(m_component, code));
		if (it != m_state.active.end())
			it->second.arguments = arguments;
	}

	void StepContext::report(const QString& code, const QStringList& arguments, Diagnostic::Severity severity)
	{
		m_state.event(m_state.diagnostic(severity, code, arguments, { m_state.componentLocation(m_component) }));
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

	LogicValue StepContext::logic(int pin) const
	{
		return m_state.logic.read(m_component, pin);
	}

	void StepContext::wakeLogic()
	{
		if (m_state.logicParts[std::size_t(m_component)])
			m_state.logic.schedule(m_component);
	}

	// ---- LogicContext ---------------------------------------------------------

	double LogicContext::dt() const
	{
		return m_state.dt;
	}

	double LogicContext::time() const
	{
		return m_state.now();
	}

	int LogicContext::pinCount() const
	{
		return int(m_state.model->components[std::size_t(m_component)].pins.size());
	}

	bool LogicContext::isLogic(int pin) const
	{
		return m_state.logic.netOf(m_component, pin) >= 0;
	}

	bool LogicContext::isOutput(int pin) const
	{
		return m_state.logic.isOutput(m_component, pin);
	}

	LogicValue LogicContext::input(int pin) const
	{
		return m_state.logic.read(m_component, pin);
	}

	LogicValue LogicContext::value(int pin) const
	{
		return m_state.logic.value(m_component, pin);
	}

	void LogicContext::output(int pin, const LogicValue& value)
	{
		if (!m_committing)
			m_state.logic.write(m_component, pin, value);
	}

	void LogicContext::wakeNextStep()
	{
		m_state.logic.wakeNextStep(m_component);
	}

	bool LogicContext::action(const QString& key) const
	{
		return StepContext(m_state, m_component).action(key);
	}

	NetworkSolver::Value LogicContext::potential(int pin) const
	{
		return StepContext(m_state, m_component).potential(pin);
	}

	void LogicContext::raise(const QString& code, const QStringList& arguments, Diagnostic::Severity severity)
	{
		StepContext(m_state, m_component).raise(code, arguments, severity);
	}

	void LogicContext::clear(const QString& code)
	{
		StepContext(m_state, m_component).clear(code);
	}

	void LogicContext::report(const QString& code, const QStringList& arguments, Diagnostic::Severity severity)
	{
		StepContext(m_state, m_component).report(code, arguments, severity);
	}

	// ---- Frame ----------------------------------------------------------------

	std::optional<SignalValue> Frame::value(const SignalRef& ref) const
	{
		if (!model)
			return std::nullopt;
		if (ref.kind == SignalRef::Kind::Measure)
		{
			const std::optional<double> measured = measurement(*this, ref);
			return measured ? std::optional<SignalValue>(SignalValue(*measured)) : std::nullopt;
		}
		if (ref.kind == SignalRef::Kind::Net)
		{
			// T-232: a logic net's value, else the potential of the electrical net.
			const int node = model->elementNode(ref.path, ref.instance);
			if (node < 0)
				return std::nullopt;
			if (const int net = model->logicNet(node); net >= 0)
				return std::size_t(net) < logicValues.size() ? std::optional<SignalValue>(Logic::toSignal(logicValues[std::size_t(net)])) : std::nullopt;
			NetworkSolver::Value potential;
			if (electrical && std::size_t(node) < electrical->nodes.size())
				potential = electrical->nodes[std::size_t(node)];
			return SignalValue(reading(potential));
		}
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
			const int net = model->logicNet(model->components[std::size_t(component)].nodes[k]);
			if (net >= 0)
			{
				// A logic pin (T-197): its net's value; it has no current.
				if (ref.kind == SignalRef::Kind::Current || std::size_t(net) >= logicValues.size())
					return std::nullopt;
				return Logic::toSignal(logicValues[std::size_t(net)]);
			}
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

	const Trace* Frame::trace(const SignalRef& ref) const
	{
		if (!model)
			return nullptr;
		const std::size_t signalCount = model->signalTable.size();
		const int net = logicNet(ref);
		if (net >= 0)
			return std::size_t(net) < logicTraces.size() ? &logicTraces[std::size_t(net)] : nullptr;
		if (ref.sampled())
		{
			const auto found = std::find(addedTraces.begin(), addedTraces.end(), ref);
			const std::size_t index = signalCount + std::size_t(found - addedTraces.begin());
			return found != addedTraces.end() && index < traces.size() ? &traces[index] : nullptr;
		}
		const int slot = model->signal(ref);
		return slot >= 0 && std::size_t(slot) < traces.size() ? &traces[std::size_t(slot)] : nullptr;
	}

	int Frame::logicNet(const SignalRef& ref) const
	{
		if (!model || model->logicNets.empty())
			return -1;
		if (ref.kind == SignalRef::Kind::Net)
			return model->logicNet(model->elementNode(ref.path, ref.instance));	// T-232
		if (ref.kind != SignalRef::Kind::Potential)
			return -1;
		InstancePath path = ref.path;
		path.push_back(ref.instance);
		return model->logicNet(model->node(path, ref.pin));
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
		s.findWireNets();
		const std::size_t componentCount = s.model->components.size();
		std::vector<char> logicPart;
		std::vector<char> electricalReader;
		for (const RuntimeModel::Component& component : s.model->components)
		{
			s.behaviours.push_back(createBehaviour(component));
			s.electricalParts.push_back(dynamic_cast<ElectricalPart*>(s.behaviours.back().get()));
			s.logicParts.push_back(dynamic_cast<LogicPart*>(s.behaviours.back().get()));
			logicPart.push_back(s.logicParts.back() ? 1 : 0);
			electricalReader.push_back(s.logicParts.back() && s.logicParts.back()->readsElectrical() ? 1 : 0);
		}
		s.logic = LogicEngine(*s.model, logicPart, electricalReader);
		s.signalSlots.resize(componentCount);
		s.inputs.resize(componentCount);
		s.analogValues.resize(componentCount);
		for (std::size_t c = 0; c < componentCount; ++c)
			for (const auto& [key, analog] : s.model->components[c].analog)
				s.analogValues[c][key] = analog.initial;
		s.commandSlots.assign(s.model->devices.size(), -1);
		s.commands.assign(s.model->devices.size(), false);
		s.signalValues.assign(s.model->signalTable.size(), SignalValue(false));
		s.changedFlags.assign(s.model->signalTable.size(), 0);
		for (std::size_t i = 0; i < s.model->signalTable.size(); ++i)
			s.recorder.record(s.recorder.addTrace(), 0.0, s.signalValues[i]);	// the values the first frame shows
		for (const LogicValue& value : s.logic.netValues())
			s.recorder.record(s.recorder.addTrace(), 0.0, Logic::toSignal(value));	// Z until the first settle (T-197)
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

		// 3. The electrical engine solves only when something changed. Parts that settle on the solution (a current
		// limit) may re-set their values and mark it dirty; it then solves again, a bounded number of times.
		const bool solved = s.dirty;
		if (s.dirty)
		{
			s.solve();
			for (int pass = 0; pass < settlePasses; ++pass)
			{
				for (std::size_t c = 0; c < s.electricalParts.size(); ++c)
				{
					if (!s.electricalParts[c])
						continue;
					StepContext ctx(s, int(c));
					s.electricalParts[c]->settle(ctx);
				}
				if (!s.dirty)
					break;
				s.solve();
			}
		}

		// 3b. The logic settles event-driven on this step's inputs (T-197): the parts that read the electrical solution see
		// this solve; electrical parts see the logic at the next step's applyActions.
		if (!s.logic.empty())
		{
			if (solved)
				s.logic.scheduleElectricalReaders();
			if (!s.logic.idle())
				s.settleLogic();
		}

		// 4. Components read the solution and advance.
		CS_SIM_PROFILING_NONSCOPED_BLOCK("update and commit", CS_COLOR_STAGE_2);
		for (std::size_t c = 0; c < s.behaviours.size(); ++c)
		{
			if (!s.behaviours[c])
				continue;
			StepContext ctx(s, int(c));
			s.behaviours[c]->update(ctx);
		}

		// 5. Device commands, visible from the next step (one-step rule); the logic parts evaluated in this step commit
		// their state.
		s.commitCommands();
		if (!s.logic.empty())
			s.commitLogic();
		CS_SIM_PROFILING_END_BLOCK;

		// 6. Time, and the recording at the time the next frame shows.
		++s.steps;
		s.recordStep();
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

	bool Simulation::addTrace(const SignalRef& ref)
	{
		SimulationState& s = *m_state;
		if (ref.kind == SignalRef::Kind::Net)
			return s.frame->logicNet(ref) >= 0;	// a logic net is recorded anyway (T-232); an electrical one is not recorded
		if (!ref.sampled())
			return s.model->signal(ref) >= 0;
		if (ref.kind == SignalRef::Kind::Potential && s.frame->logicNet(ref) >= 0)
			return true;	// a logic pin: its net is recorded anyway (T-197)
		if (std::any_of(s.added.begin(), s.added.end(), [&ref](const SimulationState::AddedTrace& trace) { return trace.ref == ref; }))
			return true;
		InstancePath path = ref.path;
		path.push_back(ref.instance);
		const int component = s.model->component(path);
		if (component < 0)
			return false;
		std::size_t index = 0;
		if (ref.kind == SignalRef::Kind::Measure)
		{
			// T-176: a measurement quantity that applies to the part (u needs two pins).
			const std::size_t pinCount = s.model->components[std::size_t(component)].pins.size();
			if (measurementName(ref.name).isEmpty() || pinCount == 0 || (measurementName(ref.name) == MeasureNames::kU && pinCount != 2))
				return false;
		}
		else
		{
			const std::vector<Id>& pins = s.model->components[std::size_t(component)].pins;
			const auto pin = std::find(pins.begin(), pins.end(), ref.pin);
			if (pin == pins.end())
				return false;
			index = std::size_t(pin - pins.begin());
		}
		s.added.push_back({ ref, component, index });
		s.recorder.record(s.recorder.addTrace(), s.now(), SignalValue(s.addedValue(s.added.back())));
		publish();
		return true;
	}

	bool Simulation::removeTrace(const SignalRef& ref)
	{
		SimulationState& s = *m_state;
		const auto found = std::find_if(s.added.begin(), s.added.end(), [&ref](const SimulationState::AddedTrace& trace) { return trace.ref == ref; });
		if (found == s.added.end())
			return false;
		s.recorder.removeTrace(s.addedTraceBase() + std::size_t(found - s.added.begin()));
		s.added.erase(found);
		publish();
		return true;
	}

	std::vector<SignalRef> Simulation::addedTraces() const
	{
		std::vector<SignalRef> refs;
		for (const SimulationState::AddedTrace& trace : m_state->added)
			refs.push_back(trace.ref);
		return refs;
	}

	void Simulation::setTraceLimit(std::size_t points)
	{
		m_state->recorder.setLimit(points);
	}

	std::shared_ptr<const SimulationSnapshot> Simulation::snapshot() const
	{
		CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const SimulationState& s = *m_state;
		auto copy = std::make_shared<SimulationSnapshot>();
		copy->source = &s;
		copy->steps = s.steps;
		copy->behaviours.reserve(s.behaviours.size());
		for (const std::unique_ptr<Behaviour>& behaviour : s.behaviours)
			copy->behaviours.push_back(behaviour ? behaviour->clone() : nullptr);
		copy->inputs = s.inputs;
		copy->analogValues = s.analogValues;
		copy->signalValues = s.signalValues;
		copy->commands = s.commands;
		copy->queue = s.queue;
		copy->stimuli = s.stimulusLog.size();
		copy->dirty = s.dirty;
		copy->solution = s.solution;
		copy->elements = s.elements;
		copy->solverOwner = s.solverOwner;
		copy->internalNodes = s.internalNodes;
		copy->pattern = s.net.pattern();
		copy->active = s.active;
		copy->logEntries = s.log.size();
		copy->marks = s.marks;
		copy->logic = s.logic;
		return copy;
	}

	void Simulation::restore(const SimulationSnapshot& saved)
	{
		CS_SIM_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		SimulationState& s = *m_state;
		if (saved.source != &s)
			return;
		s.steps = saved.steps;
		for (std::size_t c = 0; c < s.behaviours.size(); ++c)
		{
			const std::unique_ptr<Behaviour>& kept = saved.behaviours[c];
			s.behaviours[c] = kept ? kept->clone() : nullptr;
			s.electricalParts[c] = dynamic_cast<ElectricalPart*>(s.behaviours[c].get());	// into the new clones
			s.logicParts[c] = dynamic_cast<LogicPart*>(s.behaviours[c].get());
		}
		s.logic = saved.logic;
		s.inputs = saved.inputs;
		s.analogValues = saved.analogValues;
		s.signalValues = saved.signalValues;
		std::fill(s.changedFlags.begin(), s.changedFlags.end(), char(0));
		s.changed.clear();
		s.commands = saved.commands;
		s.queue = saved.queue;
		s.stimulusLog.resize(std::min(saved.stimuli, s.stimulusLog.size()));

		// The engine solves again at the next step, with the snapshot's pattern, so it repeats the solves of the first run
		// bit for bit.
		s.dirty = true;
		s.solution = saved.solution;
		s.elements = saved.elements;
		s.solverOwner = saved.solverOwner;
		s.internalNodes = saved.internalNodes;
		s.labelRequests.clear();
		s.net.setPattern(saved.pattern);

		s.active = saved.active;
		s.log.truncate(saved.logEntries);
		s.marks = saved.marks;

		const double time = s.now();
		s.recorder.truncate(time);
		const std::size_t logicFirst = s.logicTraceBase();
		const std::size_t first = s.addedTraceBase();
		for (std::size_t k = 0; k < s.recorder.traceCount(); ++k)
			if (s.recorder.trace(k).empty())
				s.recorder.record(k, time,
								  k < logicFirst ? s.signalValues[k]
								  : k < first	 ? Logic::toSignal(s.logic.netValues()[k - logicFirst])
												 : SignalValue(s.addedValue(s.added[k - first])));
		publish();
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
		const std::size_t logicFirst = s.logicTraceBase();
		const std::size_t addedFirst = s.addedTraceBase();
		published->traces.reserve(s.recorder.traceCount() - (addedFirst - logicFirst));
		for (std::size_t k = 0; k < s.recorder.traceCount(); ++k)
			(k >= logicFirst && k < addedFirst ? published->logicTraces : published->traces).push_back(s.recorder.trace(k));
		published->logicValues = s.logic.netValues();
		for (const SimulationState::AddedTrace& trace : s.added)
			published->addedTraces.push_back(trace.ref);
		m_state->frame = published;
	}
}
