// @file Compile.cpp
// @brief Compile step: instance tree walk, per-instance parameter resolution, point nodes and wire segments per definition, bus nets, port and fan-out node merge, node domains and logic nets, ERC with severity overrides, lookup tables.
#include "simulation/Compile.h"
#include "model/Bus.h"
#include "model/Keys.h"
#include "model/SheetFormat.h"
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numeric>
#include <optional>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		// The items in id order, so the numbering does not depend on the order they were added in.
		template <typename Item>
		std::vector<const Item*> byId(const std::vector<Item>& items)
		{
			std::vector<const Item*> sorted;
			for (const Item& item : items)
				sorted.push_back(&item);
			std::sort(sorted.begin(), sorted.end(), [](const Item* a, const Item* b) { return a->id() < b->id(); });
			return sorted;
		}

		std::vector<const Instance*> instancesById(const Definition& block)
		{
			std::vector<const Instance*> sorted;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					sorted.push_back(&instance);
			std::sort(sorted.begin(), sorted.end(), [](const Instance* a, const Instance* b) { return a->id() < b->id(); });
			return sorted;
		}

		std::map<QString, ActionBinding> resolvedActions(const Definition& part, const Instance& instance)
		{
			std::map<QString, ActionBinding> bindings;
			for (const ActionDecl& decl : part.actions)
			{
				const auto it = instance.actions.find(decl.key);
				bindings[decl.key] = decl.exposure == Exposure::Editable && it != instance.actions.end() ? it->second : decl.defaultBinding;
			}
			return bindings;
		}

		// A device source counts only when the instance is bound to a device.
		bool hasSource(const ActionBinding& binding, const Instance& instance)
		{
			return std::any_of(binding.begin(), binding.end(),
				[&instance](const ActionSource& source) { return source.kind != ActionSource::Kind::Device || instance.device() != 0; });
		}

		bool followsDevice(const ActionBinding& binding)
		{
			return std::any_of(binding.begin(), binding.end(), [](const ActionSource& source) { return source.kind == ActionSource::Kind::Device; });
		}

		Diagnostic finding(Diagnostic::Source source, Diagnostic::Severity severity, const QString& code, const QStringList& arguments,
						   std::vector<Diagnostic::Location> locations)
		{
			Diagnostic diagnostic;
			diagnostic.source = source;
			diagnostic.severity = severity;
			diagnostic.code = code;
			diagnostic.arguments = arguments;
			diagnostic.locations = std::move(locations);
			return diagnostic;
		}

		// The resolved parameters of one block instance (or of the compiled root): the variables its contents read.
		struct Scope
		{
			std::map<QString, LiteralValue> values;
			std::set<QString> failed;	// keys that did not resolve; reading them fails without a finding of its own
		};

		// Resolves parameters per instance (the rule is documented at resolvedParameters() in Compile.h).
		class ParameterResolver
		{
		public:
			ParameterResolver(const Project& project, const QUuid& root, std::vector<Diagnostic>* diagnostics)
				: m_project(project)
				, m_root(root)
				, m_diagnostics(diagnostics)
			{}

			// The parameters of `definition` placed as `instance` in the block `enclosing` at `path` (ending with the
			// instance's id); `instance` null = `definition` is the compiled root. Formulas read `scope`.
			Scope resolve(const Definition& definition, const Instance* instance, const QUuid& enclosing, const InstancePath& path, const Scope& scope) const
			{
				CS_COMPILE_PROFILING_BLOCK("parameter resolution", CS_COLOR_STAGE_3);
				Scope resolved;
				for (const ParameterDecl& decl : definition.parameters)
				{
					const ParameterValue* value = &decl.defaultValue;
					if (instance && decl.exposure == Exposure::Editable)
					{
						const auto own = instance->parameters.find(decl.key);
						if (own != instance->parameters.end())
							value = &own->second;
					}
					std::vector<Diagnostic::Location> where = { { instance ? enclosing : definition.id(), instance ? instance->id() : 0, path } };
					if (instance && value == &decl.defaultValue)
						where.push_back({ definition.id(), 0, {} });

					std::optional<LiteralValue> literal = literalOf(*value);
					if (const Formula* formula = std::get_if<Formula>(value))
						if (const std::optional<double> number = evaluate(*formula, decl.key, scope, path, where))
							literal = LiteralValue(*number);
					const double* number = literal ? std::get_if<double>(&*literal) : nullptr;
					if (number && parameterType(decl) == ParameterType::Integer)
					{
						const double whole = std::round(*number);
						if (std::abs(*number - whole) > 1e-9 * std::max(1.0, std::abs(whole)))
						{
							report(QStringLiteral("compile.notInteger"), { pathText(path), decl.key, QString::number(*number, 'g', 17) }, where);
							literal.reset();
						}
						else
							literal = LiteralValue(whole);
					}
					if (literal)
						resolved.values[decl.key] = *literal;
					else
						resolved.failed.insert(decl.key);
				}
				return resolved;
			}

		private:
			std::optional<double> evaluate(const Formula& formula, const QString& key, const Scope& scope, const InstancePath& path,
										   const std::vector<Diagnostic::Location>& where) const
			{
				FormulaError error;
				const std::optional<FormulaExpression> expression = FormulaExpression::parse(formula.text, &error);
				std::optional<double> number;
				if (expression)
					number = expression->evaluate([&scope](const QString& name) -> std::optional<double>
						{
							const auto it = scope.values.find(name);
							if (it == scope.values.end())
								return std::nullopt;
							if (const double* value = std::get_if<double>(&it->second))
								return *value;
							if (const bool* on = std::get_if<bool>(&it->second))
								return *on ? 1.0 : 0.0;
							return std::nullopt;	// a text parameter is no variable
						}, &error);
				if (number)
					return number;
				const QString entry = QLatin1Char('=') + formula.text;
				if (error.kind == FormulaError::Kind::UnknownName)
				{
					if (!scope.failed.count(error.text))
						report(QStringLiteral("compile.unknownVariable"), { pathText(path), key, error.text, entry }, where);
					return std::nullopt;
				}
				QString reason = QStringLiteral("syntax");
				if (error.kind == FormulaError::Kind::DivisionByZero)
					reason = QStringLiteral("divisionByZero");
				else if (error.kind == FormulaError::Kind::NotFinite)
					reason = QStringLiteral("notFinite");
				report(QStringLiteral("compile.formulaError"),
					   { pathText(path), key, entry, QString::number(error.position + 2), reason, error.kind == FormulaError::Kind::Syntax ? error.text : QString() },
					   where);
				return std::nullopt;
			}

			void report(const QString& code, const QStringList& arguments, const std::vector<Diagnostic::Location>& where) const
			{
				if (m_diagnostics)
					m_diagnostics->push_back(finding(Diagnostic::Source::Compile, Diagnostic::Severity::Error, code, arguments, where));
			}

		public:
			// The path in tag notation: "A1/T1", "#7" for an instance without a tag.
			QString pathText(const InstancePath& path) const
			{
				QStringList parts;
				const Definition* block = m_project.definition(m_root);
				for (const Id id : path)
				{
					const Instance* instance = block ? block->instance(id) : nullptr;
					const Device* device = instance && instance->device() != 0 ? block->device(instance->device()) : nullptr;
					parts << (device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(id));
					block = instance ? m_project.definitionOf(*instance) : nullptr;
				}
				return parts.join(QLatin1Char('/'));
			}

		private:
			const Project& m_project;
			QUuid m_root;
			std::vector<Diagnostic>* m_diagnostics;
		};

		// Connectivity of one block definition with local node numbers; reused for every instance of it.
		struct Topology
		{
			std::vector<RuntimeModel::Node> nodes;
			std::map<PinRef, int> pinNodes;
			std::vector<RuntimeModel::WireSegment> segments;
			std::map<int, std::vector<int>> busMembers;	// a point of a bus net (its member-0 node) -> its node per member
			std::map<Id, std::vector<QString>> openBlockPins;	// a block instance -> the names of its unconnected pins (check())
			// Every label of a known kind, sheets and labels in id order (a label point connects like a pin).
			struct LabelPoint
			{
				Id sheet = 0;
				Id label = 0;
				Label::Kind kind = Label::Kind::Net;
				QString name;		// trimmed
				int node = -1;
			};
			std::vector<LabelPoint> labels;
			// Node pairs joined by same-name labels across the block's sheets (T-103), each label's node with the node
			// of the first label of its name; after busNets() also member by member on a bus net. Applied per
			// instance by visit() through the node merge.
			std::vector<std::pair<int, int>> joins;

			// A global potential of the block: the first potential label of each name (the others are joined to it).
			struct Potential
			{
				QString name;		// trimmed
				Id label = 0;
				int node = -1;		// member-0 node
				QString domain;		// of its net (busNets()): its pins' domain, electrical when it has no pins
				const BusType* bus = nullptr;	// its net's bus type; null on a single-conductor net
				QString signalType;	// a logic net with pins: their signal type (T-198); empty otherwise
			};
			std::vector<Potential> potentials;

			// What the pins of a node's net say about it (T-196), per node after busNets(): their domain and, on a logic
			// net, their signal type; a bus member node its member's domain (a logic member: bit). Empty domain: no pin
			// on the net, so the net takes the domain of what the node merge joins it to (electrical without any).
			struct NodeKind
			{
				QString domain;
				QString signalType;
			};
			std::vector<NodeKind> kinds;

			// The nodes of the point whose member-0 node is `node`: one per member on a bus net, else `node` alone.
			std::vector<int> membersOf(int node) const
			{
				const auto it = busMembers.find(node);
				return it == busMembers.end() ? std::vector<int>{ node } : it->second;
			}

			// Union-find roots over the nodes: joined by wire segments and by label joins.
			std::vector<std::size_t> netRoots() const
			{
				std::vector<std::size_t> netOf(nodes.size());
				std::iota(netOf.begin(), netOf.end(), std::size_t(0));
				const auto root = [&netOf](std::size_t node) {
					while (netOf[node] != node)
						node = netOf[node] = netOf[netOf[node]];
					return node;
				};
				for (const RuntimeModel::WireSegment& segment : segments)
					netOf[root(std::size_t(segment.a))] = root(std::size_t(segment.b));
				for (const auto& [a, b] : joins)
					netOf[root(std::size_t(a))] = root(std::size_t(b));
				for (std::size_t node = 0; node < netOf.size(); ++node)
					netOf[node] = root(node);
				return netOf;
			}
		};

		// "X1:L1", "#7:bus" for an untagged instance: a pin in the bus and domain findings.
		QString pinText(const Definition& block, const Instance& instance, const QString& pin)
		{
			const Device* device = instance.device() != 0 ? block.device(instance.device()) : nullptr;
			return (device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(instance.id())) + QLatin1Char(':') + pin;
		}

		QString domainOf(const QString& domain)
		{
			return domain.isEmpty() ? Keys::kElectrical : domain;
		}

		// The index of the member named `name` in `bus` (any case: member names are unique so); -1 when none.
		int memberIndex(const BusType& bus, const QString& name)
		{
			for (std::size_t k = 0; k < bus.members.size(); ++k)
				if (bus.members[k].name.compare(name, Qt::CaseInsensitive) == 0)
					return int(k);
			return -1;
		}

		// The bus pin of a fan-out part (the one with a bus type) and its bus type; {nullptr, nullptr} when either is missing.
		std::pair<const PinDecl*, const BusType*> fanOutBus(const Project& project, const std::vector<PinDecl>& pins)
		{
			const auto busPin = std::find_if(pins.begin(), pins.end(), [](const PinDecl& pin) { return !pin.busType.isEmpty(); });
			if (busPin == pins.end())
				return { nullptr, nullptr };
			return { &*busPin, findBusType(project, busPin->busType) };
		}

		// A contact part's normallyOpen: the instance's value, else the default; true when not a boolean (as
		// Definition::terminals() numbers it).
		bool normallyOpen(const Definition& part, const Instance& instance)
		{
			const auto own = instance.parameters.find(Keys::kNormallyOpen);
			const ParameterDecl* decl = part.parameter(Keys::kNormallyOpen);
			const ParameterValue* value = own != instance.parameters.end() ? &own->second : decl ? &decl->defaultValue : nullptr;
			return !value || !std::holds_alternative<bool>(*value) || std::get<bool>(*value);
		}

		// A text parameter of an instance: its own value, else the default; empty when not a text.
		QString textParameter(const Definition& part, const Instance& instance, const QString& key)
		{
			const auto own = instance.parameters.find(key);
			const ParameterDecl* decl = part.parameter(key);
			const ParameterValue* value = own != instance.parameters.end() ? &own->second : decl ? &decl->defaultValue : nullptr;
			const QString* text = value ? std::get_if<QString>(value) : nullptr;
			return text ? *text : QString();
		}

		// A signal source (T-219): a Source part of kind point.
		bool isSignalSource(const Definition& part)
		{
			if (part.behaviour != Keys::kSource)
				return false;
			const ParameterDecl* kind = part.parameter(Keys::kKind);
			const QString* text = kind ? std::get_if<QString>(&kind->defaultValue) : nullptr;
			return text && *text == Keys::kPoint;
		}

		// Whether the pin at `index` of a part feeds its net: every pin of a supply Source, a transformer's secondary, the
		// output L+ / M of a power supply (T-219: what a signal source must not share a net with).
		bool suppliesNet(const Definition& part, std::size_t index, std::size_t pins)
		{
			if (part.behaviour == Keys::kSource)
				return !isSignalSource(part);
			if (part.behaviour == Keys::kTransformer)
				return index >= (pins >= 7 ? 3u : 2u);
			if (part.behaviour == Keys::kPowerSupply)
				return index == 3 || index == 4;
			return false;
		}

		// The points that place a sheet graphic: its points, the position of a circle, arc or text, and a group's
		// shapes' points.
		std::vector<QPointF> shapePoints(const SymbolShape& shape)
		{
			std::vector<QPointF> points = shape.points;
			if (shape.type == SymbolShape::Type::Circle || shape.type == SymbolShape::Type::Arc || shape.type == SymbolShape::Type::Text)
				points.push_back(shape.position);
			for (const SymbolShape& child : shape.shapes)
				for (const QPointF& point : shapePoints(child))
					points.push_back(point);
			return points;
		}

		class Compiler
		{
		public:
			Compiler(const Project& project, const QUuid& root, RuntimeModel& model, std::vector<Diagnostic>& diagnostics)
				: m_project(project)
				, m_model(model)
				, m_diagnostics(diagnostics)
				, m_parameters(project, root, &diagnostics)
			{}

			// Walks the tree from the compiled root.
			void visitRoot(const Definition& root)
			{
				visit(root, {}, {}, m_parameters.resolve(root, nullptr, root.id(), {}, {}));
			}

			// Node pairs the ports and fan-outs join, (inner, outer); applied by mergeNodes() after the walk.
			const std::vector<std::pair<int, int>>& merges() const { return m_merges; }
			// Per node of the walk (before the merge): what its definition's net says about it (Topology::kinds).
			const std::vector<Topology::NodeKind>& kinds() const { return m_kinds; }

		private:
			// `outerPins`: port instance id -> the nodes at the matching outer pin of the block instance (one per member
			// on a bus); empty for the compiled root, whose ports are open ends. `scope`: the block instance's resolved
			// parameters.
			void visit(const Definition& block, const InstancePath& path, const std::map<Id, std::vector<int>>& outerPins, const Scope& scope)
			{
				CS_COMPILE_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
				const Topology& topology = topologyOf(block, path);
				m_model.blocks[path] = block.id();
				const int offset = int(m_model.nodes.size());
				for (RuntimeModel::Node node : topology.nodes)
				{
					node.block = path;
					m_model.nodes.push_back(node);
				}
				m_kinds.insert(m_kinds.end(), topology.kinds.begin(), topology.kinds.end());
				for (RuntimeModel::WireSegment segment : topology.segments)
				{
					segment.block = path;
					segment.a += offset;
					segment.b += offset;
					m_model.segmentIndex[{ path, segment.wire, segment.segment, segment.member }] = int(m_model.segments.size());
					m_model.segments.push_back(segment);
				}
				for (const Device* device : byId(block.devices()))
				{
					m_model.deviceIndex[{ path, device->id() }] = int(m_model.devices.size());
					m_model.devices.push_back({ path, device->id(), device->tag });
				}
				for (const auto& [a, b] : topology.joins)
					m_merges.emplace_back(a + offset, b + offset);
				for (const Topology::Potential& potential : topology.potentials)
					joinPotential(block, path, topology, potential, offset);

				m_open.insert(block.id());
				for (const Instance* instance : instancesById(block))
				{
					const Definition* definition = m_project.definitionOf(*instance);
					if (!definition || definition->kind() == Definition::Kind::Unknown)
						continue;	// reported by topologyOf()
					InstancePath child = path;
					child.push_back(instance->id());
					if (definition->kind() == Definition::Kind::Block)
					{
						if (m_open.count(definition->id()))
						{
							m_diagnostics.push_back(finding(Diagnostic::Source::Compile, Diagnostic::Severity::Error, QStringLiteral("compile.recursiveDefinition"),
															{ definition->id().toString(QUuid::WithoutBraces) }, { { block.id(), instance->id(), {} } }));
							continue;
						}
						// An unconnected block pin: once per instance path, located at the instance with its path (T-086).
						const auto open = topology.openBlockPins.find(instance->id());
						if (open != topology.openBlockPins.end())
							for (const QString& name : open->second)
								m_diagnostics.push_back(finding(Diagnostic::Source::Erc, Diagnostic::Severity::Warning, QStringLiteral("erc.unconnectedPin"), { name },
																{ { block.id(), instance->id(), child } }));
						std::map<Id, std::vector<int>> pins;	// block pin id = port instance id (01 rule 5)
						for (const PinDecl& pin : pinsOf(m_project, *definition))
						{
							std::vector<int>& nodes = pins[pin.id()];
							for (const int node : topology.membersOf(topology.pinNodes.at({ instance->id(), pin.id() })))
								nodes.push_back(node + offset);
						}
						visit(*definition, child, pins, m_parameters.resolve(*definition, instance, block.id(), child, scope));
						continue;
					}
					if (definition->behaviour == Keys::kPort)
					{
						// No component: the port's node becomes the node at the outer pin, member by member on a bus
						// (03 section 2 step 5).
						const auto outer = outerPins.find(instance->id());
						if (outer != outerPins.end())
							for (const PinDecl& pin : pinsOf(m_project, *definition))
							{
								const std::vector<int> inner = topology.membersOf(topology.pinNodes.at({ instance->id(), pin.id() }));
								for (std::size_t k = 0; k < inner.size() && k < outer->second.size(); ++k)
									m_merges.emplace_back(inner[k] + offset, outer->second[k]);
							}
						continue;
					}
					if (definition->behaviour == Keys::kFanOut)
					{
						// No component: each member pin joins the bus net's node of its member at the bus pin.
						const std::vector<PinDecl> pins = pinsOf(m_project, *definition);
						const auto [busPin, bus] = fanOutBus(m_project, pins);
						if (!bus)
							continue;	// reported by topologyOf()
						const std::vector<int> members = topology.membersOf(topology.pinNodes.at({ instance->id(), busPin->id() }));
						for (const PinDecl& pin : pins)
						{
							const int member = memberIndex(*bus, pin.name);
							if (&pin != busPin && member >= 0 && std::size_t(member) < members.size())
								m_merges.emplace_back(topology.pinNodes.at({ instance->id(), pin.id() }) + offset, members[std::size_t(member)] + offset);
						}
						continue;
					}

					RuntimeModel::Component component;
					component.path = child;
					component.definition = definition->id();
					component.behaviour = definition->behaviour;
					component.drives = definition->drives;
					component.parameters = m_parameters.resolve(*definition, instance, block.id(), child, scope).values;
					component.actions = resolvedActions(*definition, *instance);
					for (const ActionDecl& decl : definition->actions)
					{
						if (decl.type != ActionType::Analog)
							continue;
						RuntimeModel::Component::Analog& analog = component.analog[decl.key];
						analog.range = analogRange(decl);
						const auto initial = instance->analogValues.find(decl.key);
						analog.initial = analog.range.clamped(initial != instance->analogValues.end() ? initial->second : analog.range.minimum);
					}
					for (const ParameterDecl& decl : definition->parameters)
						if (decl.tunable)
							component.tunable.push_back(decl.key);
					std::sort(component.tunable.begin(), component.tunable.end());
					for (const PinDecl& pin : pinsOf(m_project, *definition))
					{
						component.pins.push_back(pin.id());
						component.nodes.push_back(topology.pinNodes.at({ instance->id(), pin.id() }) + offset);
					}
					component.device = m_model.device(path, instance->device());
					m_model.componentIndex[child] = int(m_model.components.size());
					m_model.components.push_back(component);
				}
				m_open.erase(block.id());
			}

			// A global potential joins the same-name potential of the same domain anywhere in the instance tree (D-045
			// Q9), looked up by name: its node with the first node of that name and domain in walk order. On a bus net
			// it joins member by member, and only potentials on bus nets of the same bus type join; a name on two bus
			// types, or on a bus and a single conductor, is compile.busMismatch, once per name.
			void joinPotential(const Definition& block, const InstancePath& path, const Topology& topology, const Topology::Potential& potential, int offset)
			{
				std::vector<int> nodes = topology.membersOf(potential.node);
				for (int& node : nodes)
					node += offset;
				InstancePath where = path;
				where.push_back(potential.label);
				const Diagnostic::Location at{ block.id(), potential.label, where };
				const QString text = path.empty() ? potential.name : m_parameters.pathText(path) + QLatin1Char(':') + potential.name;

				const auto known = m_potentials.find(potential.name);
				if (known == m_potentials.end())
				{
					GlobalPotential& added = m_potentials[potential.name];
					added.bus = potential.bus;
					added.text = text;
					added.at = at;
					if (potential.bus)
						added.members = nodes;
					else
						added.byDomain.insert(potential.domain, nodes.front());
					if (!potential.signalType.isEmpty())
					{
						added.signalType = potential.signalType;
						added.typeText = text;
						added.typeAt = at;
					}
					return;
				}
				GlobalPotential& first = *known;
				// One signal type per logic potential across definitions (T-198); the per-net check covers one definition.
				if (!potential.bus && !potential.signalType.isEmpty())
				{
					if (first.signalType.isEmpty())
					{
						first.signalType = potential.signalType;
						first.typeText = text;
						first.typeAt = at;
					}
					else if (first.signalType != potential.signalType && !first.typeMismatch)
					{
						first.typeMismatch = true;
						m_diagnostics.push_back(finding(Diagnostic::Source::Compile, Diagnostic::Severity::Error, QStringLiteral("compile.logicTypeMismatch"),
														{ first.typeText, first.signalType, text, potential.signalType }, { first.typeAt, at }));
					}
				}
				if (first.bus != potential.bus)
				{
					if (!first.mismatch)
					{
						first.mismatch = true;
						// The bus side first, so a single conductor is the second pin with an empty bus.
						const bool firstIsBus = first.bus != nullptr;
						const QStringList arguments = firstIsBus
							? QStringList{ first.text, first.bus->name, text, potential.bus ? potential.bus->name : QString() }
							: QStringList{ text, potential.bus->name, first.text, QString() };
						m_diagnostics.push_back(finding(Diagnostic::Source::Compile, Diagnostic::Severity::Error, QStringLiteral("compile.busMismatch"), arguments,
														{ first.at, at }));
					}
					return;
				}
				if (potential.bus)
				{
					for (std::size_t k = 0; k < nodes.size() && k < first.members.size(); ++k)
						m_merges.emplace_back(nodes[k], first.members[k]);
					return;
				}
				const auto domain = first.byDomain.constFind(potential.domain);
				if (domain == first.byDomain.constEnd())
					first.byDomain.insert(potential.domain, nodes.front());
				else
					m_merges.emplace_back(nodes.front(), *domain);
			}

			// Computed and checked once per definition, so each finding is reported once. `path`: where the walk meets
			// the definition first; the bus and domain findings carry it.
			const Topology& topologyOf(const Definition& block, const InstancePath& path)
			{
				const auto known = m_topologies.find(block.id());
				if (known != m_topologies.end())
					return known->second;
				CS_COMPILE_PROFILING_FUNCTION(CS_COLOR_STAGE_3);
				Topology& topology = m_topologies[block.id()];
				const std::vector<const Instance*> instances = instancesById(block);

				// Labels of a known kind with the same trimmed, case-sensitive name join across the block's sheets, as in
				// Definition::nets() (net labels, page references and potentials share one name space; D-045 Q9). Joined
				// through a name hash: each label's node with the node of the first label of its name (sheets and labels
				// in id order, so the joins are deterministic).
				QHash<QString, int> firstOfName;
				QSet<QString> potentialNames;

				// Nodes: every distinct grid point of a pin, wire point or label, per sheet in point order.
				for (const Sheet* sheet : byId(block.sheets()))
				{
					std::map<std::pair<int, int>, int> nodeAt;
					auto key = [](const QPoint& point) { return std::make_pair(point.x(), point.y()); };
					const std::vector<const Wire*> wires = byId(sheet->wires());
					std::vector<const Label*> labels;
					for (const Label* label : byId(sheet->labels()))
						if (label->kind != Label::Kind::Unknown)
							labels.push_back(label);	// an unknown kind connects nothing
					for (const Instance& instance : sheet->instances())
						if (const Definition* part = m_project.definitionOf(instance))
							for (const PinDecl& pin : pinsOf(m_project, *part))
								nodeAt.emplace(key(instance.pinPosition(pin)), -1);
					for (const Wire* wire : wires)
						for (const QPoint& point : wire->points)
							nodeAt.emplace(key(point), -1);
					for (const Label* label : labels)
						nodeAt.emplace(key(label->position), -1);
					for (auto& [point, node] : nodeAt)
					{
						node = int(topology.nodes.size());
						topology.nodes.push_back({ {}, sheet->id(), QPoint(point.first, point.second) });
					}
					for (const Instance& instance : sheet->instances())
						if (const Definition* part = m_project.definitionOf(instance))
							for (const PinDecl& pin : pinsOf(m_project, *part))
								topology.pinNodes[{ instance.id(), pin.id() }] = nodeAt.at(key(instance.pinPosition(pin)));
					for (const Label* label : labels)
					{
						const int node = nodeAt.at(key(label->position));
						const QString name = label->name.trimmed();
						topology.labels.push_back({ sheet->id(), label->id(), label->kind, name, node });
						const auto first = firstOfName.constFind(name);
						if (first == firstOfName.constEnd())
							firstOfName.insert(name, node);
						else if (*first != node)
							topology.joins.emplace_back(node, *first);
						if (label->kind == Label::Kind::Potential && !potentialNames.contains(name))
						{
							potentialNames.insert(name);
							topology.potentials.push_back({ name, label->id(), node, {}, nullptr });
						}
					}

					// Segments: each polyline segment split at every node on it (T-junction); crossings share no node.
					// Nodes are grid points, so the nodes on a segment are its lattice points found in nodeAt, in
					// order from a to b (the same points as the on-segment rule of Definition::nets()).
					// ponytail: one lookup per grid step of the segment; a per-row/column index if wires get very long.
					for (const Wire* wire : wires)
					{
						int piece = 0;
						for (std::size_t k = 1; k < wire->points.size(); ++k)
						{
							const QPoint& a = wire->points[k - 1];
							const QPoint& b = wire->points[k];
							const int steps = std::gcd(std::abs(b.x() - a.x()), std::abs(b.y() - a.y()));
							if (steps == 0)
								continue;	// a single point: no piece
							const QPoint step((b.x() - a.x()) / steps, (b.y() - a.y()) / steps);
							int from = -1;
							int fromStep = 0;
							for (int j = 0; j <= steps; ++j)
							{
								const auto found = nodeAt.find(key(a + step * j));
								if (found == nodeAt.end())
									continue;
								const int to = found->second;
								if (from >= 0)
									topology.segments.push_back({ {}, wire->id(), piece++, from, to, topology.nodes[std::size_t(from)].point,
																  topology.nodes[std::size_t(to)].point, double(j - fromStep) / steps });
								from = to;
								fromStep = j;
							}
						}
					}
				}

				busNets(block, topology, path);
				check(block, instances, topology);
				return topology;
			}

			// The domain and bus of the pins of each net, checked (the rule is at compile() in Compile.h); then every
			// point of a bus net gets one node per member and every segment of it one segment per member.
			// A net spans the block's sheets where labels join it (T-103), so a label on a bus net joins it member by
			// member, and the domain and bus checks see the whole joined net.
			void busNets(const Definition& block, Topology& topology, const InstancePath& path)
			{
				const std::vector<std::size_t> netOf = topology.netRoots();
				const auto root = [&netOf](std::size_t node) { return netOf[node]; };

				const auto at = [&](Id instance) {
					InstancePath where = path;
					where.push_back(instance);
					return Diagnostic::Location{ block.id(), instance, where };
				};
				const auto report = [&](const QString& code, const QStringList& arguments, std::vector<Diagnostic::Location> where) {
					m_diagnostics.push_back(finding(Diagnostic::Source::Compile, Diagnostic::Severity::Error, code, arguments, std::move(where)));
				};

				struct NetPin
				{
					Id instance = 0;
					QString text;		// "X1:L1"
					QString domain;
					QString busText;	// empty = a single conductor
					const BusType* bus = nullptr;
					QString signalType;	// on a logic pin (signalTypeOf()); empty otherwise
				};
				std::map<QUuid, std::vector<PinDecl>> pinsByPart;
				std::optional<std::vector<PinDecl>> ports;	// the block's own pins: domain and bus of its Port instances
				std::map<std::size_t, std::vector<NetPin>> pinsOfNet;
				for (const auto& [ref, node] : topology.pinNodes)
				{
					const Instance* instance = block.instance(ref.instance);
					const Definition* part = instance ? m_project.definitionOf(*instance) : nullptr;
					if (!part)
						continue;
					auto known = pinsByPart.find(part->id());
					if (known == pinsByPart.end())
						known = pinsByPart.emplace(part->id(), pinsOf(m_project, *part)).first;
					const Id pinId = ref.pin;
					const auto decl = std::find_if(known->second.begin(), known->second.end(), [pinId](const PinDecl& pin) { return pin.id() == pinId; });
					if (decl == known->second.end())
						continue;
					NetPin pin{ instance->id(), pinText(block, *instance, decl->name), domainOf(decl->domain), decl->busType, nullptr, signalTypeOf(*decl) };
					if (part->kind() == Definition::Kind::Part && part->behaviour == Keys::kPort)
					{
						if (!ports)
							ports = pinsOf(m_project, block);
						for (const PinDecl& port : *ports)
							if (port.id() == instance->id())
							{
								pin.domain = domainOf(port.domain);
								pin.busText = port.busType;
								pin.signalType = signalTypeOf(port);
							}
					}
					if (!pin.busText.isEmpty())
					{
						pin.bus = findBusType(m_project, pin.busText);
						if (!pin.bus)
							report(QStringLiteral("compile.unknownBusType"), { pin.text, pin.busText }, { at(pin.instance) });
					}
					pinsOfNet[root(std::size_t(node))].push_back(pin);
				}

				std::map<std::size_t, const BusType*> busOf;	// net root -> its bus type
				for (const auto& [net, pins] : pinsOfNet)
				{
					const auto first = std::find_if(pins.begin(), pins.end(), [](const NetPin& pin) { return pin.bus != nullptr; });
					if (first != pins.end())
					{
						const BusType* bus = first->bus;
						busOf[net] = bus;
						const auto other = std::find_if(pins.begin(), pins.end(), [bus](const NetPin& pin) { return pin.busText.isEmpty() || (pin.bus && pin.bus != bus); });
						if (other != pins.end())
							report(QStringLiteral("compile.busMismatch"), { first->text, bus->name, other->text, other->bus ? other->bus->name : QString() },
								   { at(first->instance), at(other->instance) });
						continue;
					}
					if (std::any_of(pins.begin(), pins.end(), [](const NetPin& pin) { return !pin.busText.isEmpty(); }))
						continue;	// only unknown bus types: reported above
					const QString domain = pins.front().domain;
					const auto other = std::find_if(pins.begin(), pins.end(), [&domain](const NetPin& pin) { return pin.domain != domain; });
					if (other != pins.end())
					{
						report(QStringLiteral("compile.mixedDomains"), { pins.front().text, domain, other->text, other->domain },
							   { at(pins.front().instance), at(other->instance) });
						continue;
					}
					// One signal type per logic net (T-196).
					const QString& type = pins.front().signalType;
					const auto mismatch = std::find_if(pins.begin(), pins.end(), [&type](const NetPin& pin) { return pin.signalType != type; });
					if (mismatch != pins.end())
						report(QStringLiteral("compile.logicTypeMismatch"), { pins.front().text, type, mismatch->text, mismatch->signalType },
							   { at(pins.front().instance), at(mismatch->instance) });
				}

				// A fan-out member pin whose domain is not its member's (a part not regenerated since the bus changed).
				for (const Instance* instance : instancesById(block))
				{
					const Definition* part = m_project.definitionOf(*instance);
					if (!part || part->kind() != Definition::Kind::Part || part->behaviour != Keys::kFanOut)
						continue;
					const std::vector<PinDecl> pins = pinsOf(m_project, *part);
					const auto [busPin, bus] = fanOutBus(m_project, pins);
					if (!bus)
						continue;
					for (const PinDecl& pin : pins)
					{
						const int member = memberIndex(*bus, pin.name);
						if (&pin == busPin || member < 0)
							continue;
						const QString memberDomain = domainOf(bus->members[std::size_t(member)].domain);
						if (domainOf(pin.domain) != memberDomain)
							report(QStringLiteral("compile.mixedDomains"),
								   { pinText(block, *instance, pin.name), domainOf(pin.domain), pinText(block, *instance, busPin->name), memberDomain },
								   { at(instance->id()), at(instance->id()) });
					}
				}

				// One node per member at every point of a bus net; member 0 is the point's own node.
				const std::size_t points = topology.nodes.size();
				for (std::size_t node = 0; node < points; ++node)
				{
					const auto bus = busOf.find(root(node));
					if (bus == busOf.end() || bus->second->members.size() < 2)
						continue;
					std::vector<int>& members = topology.busMembers[int(node)];
					members.push_back(int(node));
					for (std::size_t k = 1; k < bus->second->members.size(); ++k)
					{
						RuntimeModel::Node copy = topology.nodes[node];
						copy.member = int(k);
						members.push_back(int(topology.nodes.size()));
						topology.nodes.push_back(copy);
					}
				}
				const std::size_t pieces = topology.segments.size();
				for (std::size_t s = 0; s < pieces; ++s)
				{
					const auto a = topology.busMembers.find(topology.segments[s].a);
					const auto b = topology.busMembers.find(topology.segments[s].b);
					if (a == topology.busMembers.end() || b == topology.busMembers.end())
						continue;
					for (std::size_t k = 1; k < a->second.size() && k < b->second.size(); ++k)
					{
						RuntimeModel::WireSegment copy = topology.segments[s];
						copy.member = int(k);
						copy.a = a->second[k];
						copy.b = b->second[k];
						topology.segments.push_back(copy);
					}
				}

				// A label join on a bus net joins every member with the same-name member (one bus type per net, so
				// member k with member k).
				const std::size_t joined = topology.joins.size();
				for (std::size_t j = 0; j < joined; ++j)
				{
					const std::vector<int> a = topology.membersOf(topology.joins[j].first);
					const std::vector<int> b = topology.membersOf(topology.joins[j].second);
					for (std::size_t k = 1; k < a.size() && k < b.size(); ++k)
						topology.joins.emplace_back(a[k], b[k]);
				}

				// What each node's net says about its domain and signal type (T-196): its pins', a bus member node its member's.
				topology.kinds.assign(topology.nodes.size(), {});
				for (std::size_t node = 0; node < points; ++node)
				{
					const auto bus = busOf.find(root(node));
					if (bus != busOf.end())
					{
						const std::vector<int> members = topology.membersOf(int(node));
						for (std::size_t k = 0; k < members.size() && k < bus->second->members.size(); ++k)
						{
							const QString domain = domainOf(bus->second->members[k].domain);
							topology.kinds[std::size_t(members[k])] = { domain, domain == Keys::kLogic ? Keys::kBit : QString() };
						}
						continue;
					}
					const auto pins = pinsOfNet.find(root(node));
					if (pins != pinsOfNet.end())
						topology.kinds[node] = { pins->second.front().domain, pins->second.front().signalType };
				}

				// The domain and bus of each potential's net, for the join across the instance tree (visit()).
				for (Topology::Potential& potential : topology.potentials)
				{
					const std::size_t net = root(std::size_t(potential.node));
					const auto bus = busOf.find(net);
					potential.bus = bus == busOf.end() ? nullptr : bus->second;
					const auto pins = pinsOfNet.find(net);
					potential.domain = pins == pinsOfNet.end() ? domainOf({}) : pins->second.front().domain;
					potential.signalType = pins != pinsOfNet.end() && potential.domain == Keys::kLogic ? pins->second.front().signalType : QString();
				}
			}

			void check(const Definition& block, const std::vector<const Instance*>& instances, Topology& topology)
			{
				using Severity = Diagnostic::Severity;
				using Source = Diagnostic::Source;
				std::vector<int> pinsAt(topology.nodes.size(), 0);
				std::vector<int> segmentsAt(topology.nodes.size(), 0);
				for (const auto& entry : topology.pinNodes)
					++pinsAt[std::size_t(entry.second)];
				const std::vector<int> partPinsAt = pinsAt;	// pins only, without the labels
				for (const Topology::LabelPoint& label : topology.labels)
					++pinsAt[std::size_t(label.node)];	// a label point connects like a pin: a pin or wire end on it is connected
				for (const RuntimeModel::WireSegment& segment : topology.segments)
				{
					++segmentsAt[std::size_t(segment.a)];
					++segmentsAt[std::size_t(segment.b)];
				}

				std::map<Id, bool> followed;	// device -> has a follower
				std::map<Id, std::vector<Id>> drivers;	// device -> the instances driving it
				for (const Instance* instance : instances)
				{
					const Definition* part = m_project.definitionOf(*instance);
					if (!part)
					{
						m_diagnostics.push_back(finding(Source::Compile, Severity::Error, QStringLiteral("compile.missingDefinition"),
														{ instance->definition.toString(QUuid::WithoutBraces) }, { { block.id(), instance->id(), {} } }));
						continue;
					}
					if (part->kind() == Definition::Kind::Unknown)
						m_diagnostics.push_back(finding(Source::Compile, Severity::Error, QStringLiteral("compile.unknownDefinitionKind"), { part->unknownKind() },
														{ { block.id(), instance->id(), {} } }));
					if (part->kind() == Definition::Kind::Block)
						for (const PinDecl& pin : pinsOf(m_project, *part))
						{
							const std::size_t node = std::size_t(topology.pinNodes.at({ instance->id(), pin.id() }));
							if (pinsAt[node] == 1 && segmentsAt[node] == 0)
								topology.openBlockPins[instance->id()].push_back(pin.name);	// reported per instance path by visit()
						}
					if (part->kind() != Definition::Kind::Part)
						continue;
					if (!behaviourSignals(part->behaviour))
						m_diagnostics.push_back(finding(Source::Compile, Severity::Error, QStringLiteral("compile.unknownBehaviour"), { part->behaviour },
														{ { block.id(), instance->id(), {} }, { part->id(), 0, {} } }));

					for (const PinDecl& pin : pinsOf(m_project, *part))
					{
						const std::size_t node = std::size_t(topology.pinNodes.at({ instance->id(), pin.id() }));
						if (pinsAt[node] == 1 && segmentsAt[node] == 0)
							m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.unconnectedPin"), { pin.name },
															{ { block.id(), instance->id(), {} }, { part->id(), pin.id(), {} } }));
					}

					const std::map<QString, ActionBinding> actions = resolvedActions(*part, *instance);
					for (const ActionDecl& decl : part->actions)
					{
						const ActionBinding& binding = actions.at(decl.key);
						if (decl.required && !hasSource(binding, *instance))
							m_diagnostics.push_back(finding(Source::Erc, Severity::Error, QStringLiteral("erc.requiredActionWithoutSource"), { decl.key },
															{ { block.id(), instance->id(), {} } }));
						else if (instance->device() == 0 && decl.exposure == Exposure::Editable && followsDevice(binding))
							m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.deviceSourceNotLinked"), { decl.key },
															{ { block.id(), instance->id(), {} } }));	// T-215
						if (instance->device() != 0 && followsDevice(binding))
							followed[instance->device()] = true;
					}
					if (instance->device() != 0 && !part->drives.isEmpty())
						drivers[instance->device()].push_back(instance->id());
				}

				std::map<std::tuple<Id, int, int>, std::size_t> nodeAt;	// (sheet, x, y) -> node
				for (std::size_t node = 0; node < topology.nodes.size(); ++node)
				{
					const RuntimeModel::Node& at = topology.nodes[node];
					nodeAt.emplace(std::make_tuple(at.sheet, at.point.x(), at.point.y()), node);
				}
				// The net of each node (nodes joined by segments and labels) and its name for the messages (I-009): a pin
				// of a source, transformer or earth on the net ("X1:N"), else its first pin; empty for a net without pins.
				const std::vector<std::size_t> netOf = topology.netRoots();
				const auto root = [&netOf](std::size_t node) { return netOf[node]; };
				std::map<std::size_t, std::pair<bool, QString>> netNames;	// net root -> (named by a source, name)
				for (const auto& [pin, node] : topology.pinNodes)
				{
					const Instance* instance = block.instance(pin.instance);
					const Definition* part = instance ? m_project.definitionOf(*instance) : nullptr;
					if (!part)
						continue;
					const bool source = part->behaviour == Keys::kSource || part->behaviour == Keys::kTransformer || part->behaviour == Keys::kEarth;
					const std::size_t net = root(std::size_t(node));
					const auto named = netNames.find(net);
					if (named != netNames.end() && (named->second.first || !source))
						continue;
					const Device* device = instance->device() != 0 ? block.device(instance->device()) : nullptr;
					const QString tag = device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(instance->id());
					QString terminal = block.terminal(m_project, pin);
					for (const PinDecl& decl : pinsOf(m_project, *part))
						if (terminal.isEmpty() && decl.id() == pin.pin)
							terminal = decl.name;
					netNames[net] = { source, tag + QLatin1Char(':') + terminal };
				}
				for (const Sheet* sheet : byId(block.sheets()))
				{
					for (const Wire* wire : byId(sheet->wires()))
					{
						if (wire->points.empty())
							continue;
						std::vector<QPoint> ends = { wire->points.front() };
						if (wire->points.size() > 1)
							ends.push_back(wire->points.back());
						for (const QPoint& end : ends)
						{
							// The node of the end: the one on this sheet at that point.
							const auto found = nodeAt.find(std::make_tuple(sheet->id(), end.x(), end.y()));
							if (found != nodeAt.end() && pinsAt[found->second] == 0 && segmentsAt[found->second] <= 1)
							{
								const auto named = netNames.find(root(found->second));
								const QString net = named == netNames.end() ? QString() : named->second.second;
								m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.danglingWireEnd"),
																{ QString::number(end.x()), QString::number(end.y()), net }, { { block.id(), wire->id(), {} } }));
							}
						}
					}
				}

				// Rule 10. Per block definition, like every finding here but the unconnected block pins (visit()).
				std::map<QString, std::vector<Diagnostic::Location>> tagged;	// case-folded tag -> its devices
				for (const Device* device : byId(block.devices()))
				{
					if (!device->tag.isEmpty())
						tagged[device->tag.toCaseFolded()].push_back({ block.id(), device->id(), {} });
					const auto driving = drivers.find(device->id());
					if (followed.count(device->id()) && driving == drivers.end())
						m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.deviceWithoutDriver"), { device->tag },
														{ { block.id(), device->id(), {} } }));
					if (driving != drivers.end() && driving->second.size() > 1)
					{
						std::vector<Diagnostic::Location> where = { { block.id(), device->id(), {} } };
						for (Id instance : driving->second)
							where.push_back({ block.id(), instance, {} });
						m_diagnostics.push_back(finding(Source::Erc, Severity::Error, QStringLiteral("erc.multipleDrivers"), { device->tag }, std::move(where)));
					}
				}
				for (const auto& entry : tagged)
					if (entry.second.size() > 1)
						m_diagnostics.push_back(finding(Source::Erc, Severity::Error, QStringLiteral("erc.duplicateTag"),
														{ block.device(entry.second.front().element)->tag }, entry.second));

				checkDevices(block, instances);
				checkLabels(block, topology, netOf, partPinsAt, segmentsAt);
				checkSignalSources(block, topology, netOf);
				checkFrame(block);
			}

			// Signal sources (T-219), per block definition, on the nets of the block (wires and same-name labels): a signal
			// source on a net a supply feeds (erc.signalSourceWithSupply, at both instances, once per signal source), and
			// signal sources of two potentials on one net (erc.signalSourcesConflict, once per net, at every signal source).
			void checkSignalSources(const Definition& block, const Topology& topology, const std::vector<std::size_t>& netOf)
			{
				using Severity = Diagnostic::Severity;
				using Source = Diagnostic::Source;
				struct Signal
				{
					Id instance;
					QString potential;
				};
				std::map<std::size_t, std::vector<Signal>> signalSources;	// net root -> its signal sources, in pin order
				std::map<std::size_t, Id> supplies;					// net root -> the first instance feeding it
				for (const auto& [pin, node] : topology.pinNodes)
				{
					const Instance* instance = block.instance(pin.instance);
					const Definition* part = instance ? m_project.definitionOf(*instance) : nullptr;
					if (!part || part->kind() != Definition::Kind::Part)
						continue;
					const std::size_t net = netOf[std::size_t(node)];
					if (isSignalSource(*part))
					{
						signalSources[net].push_back({ instance->id(), textParameter(*part, *instance, Keys::kPotential) });
						continue;
					}
					const std::vector<PinDecl> pins = pinsOf(m_project, *part);
					for (std::size_t k = 0; k < pins.size(); ++k)
						if (pins[k].id() == pin.pin && suppliesNet(*part, k, pins.size()))
							supplies.emplace(net, instance->id());
				}
				for (const auto& [net, list] : signalSources)
				{
					const auto supply = supplies.find(net);
					if (supply != supplies.end())
						for (const Signal& signal : list)
							m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.signalSourceWithSupply"), { signal.potential },
															{ { block.id(), signal.instance, {} }, { block.id(), supply->second, {} } }));
					const auto other = std::find_if(list.begin(), list.end(), [&list](const Signal& s) { return s.potential != list.front().potential; });
					if (other == list.end())
						continue;
					std::vector<Diagnostic::Location> where;
					for (const Signal& signal : list)
						where.push_back({ block.id(), signal.instance, {} });
					m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.signalSourcesConflict"),
													{ list.front().potential, other->potential }, std::move(where)));
				}
			}

			// Device rules (T-108; 02 sections 5 and 6, C1), per block definition.
			void checkDevices(const Definition& block, const std::vector<const Instance*>& instances)
			{
				using Severity = Diagnostic::Severity;
				using Source = Diagnostic::Source;
				enum ContactKind
				{
					NormallyOpen,
					NormallyClosed,
					Main,
					ContactKinds
				};
				struct Designation
				{
					int pins = 0;
					std::vector<Id> instances;
				};
				struct Bound
				{
					bool hasContact = false;
					bool manual = false;	// driven by a pushbutton or switch: no article contact counts (T-162)
					std::vector<Id> coils;
					int contacts[ContactKinds] = { 0, 0, 0 };	// placed NO and NC contacts, main poles
					std::map<QString, Designation> designations;	// manual designation (override or pin default) -> its pins
				};
				std::map<Id, Bound> bound;
				for (const Instance* instance : instances)
				{
					if (instance->device() == 0)
						continue;
					Bound& entry = bound[instance->device()];
					const Definition* part = m_project.definitionOf(*instance);
					if (!part)
						continue;
					const std::vector<PinDecl> pins = pinsOf(m_project, *part);
					// Only manual designations can collide: automatic numbers skip the taken ones (Definition::terminals()).
					for (const PinDecl& pin : pins)
					{
						const auto over = instance->terminalOverrides().find(pin.id());
						const QString& manual = over != instance->terminalOverrides().end() ? over->second : pin.designation;
						if (manual.isEmpty())
							continue;
						Designation& designation = entry.designations[manual];
						++designation.pins;
						if (designation.instances.empty() || designation.instances.back() != instance->id())
							designation.instances.push_back(instance->id());
					}
					if (part->kind() != Definition::Kind::Part)
						continue;
					if (part->behaviour == Keys::kCoil && !part->drives.isEmpty())
						entry.coils.push_back(instance->id());
					entry.manual = entry.manual || part->drives == Keys::kSwitchManual;
					if (part->behaviour == Keys::kContact)
					{
						// A multi-pole contact counts as main contacts, one per pole; a single pole as NO or NC.
						entry.hasContact = true;
						if (pins.size() > 2)
							entry.contacts[Main] += int(pins.size() / 2);
						else
							++entry.contacts[normallyOpen(*part, *instance) ? NormallyOpen : NormallyClosed];
					}
				}

				for (const Device* device : byId(block.devices()))
				{
					const Diagnostic::Location at{ block.id(), device->id(), {} };
					const auto found = bound.find(device->id());
					if (found == bound.end())
					{
						m_diagnostics.push_back(finding(Source::Erc, Severity::Info, QStringLiteral("erc.unusedDevice"), { device->tag }, { at }));
						continue;
					}
					const Bound& entry = found->second;
					for (const auto& [text, designation] : entry.designations)
					{
						if (designation.pins < 2)
							continue;
						std::vector<Diagnostic::Location> where = { at };
						for (const Id instance : designation.instances)
							where.push_back({ block.id(), instance, {} });
						m_diagnostics.push_back(finding(Source::Erc, Severity::Error, QStringLiteral("erc.terminalCollision"), { device->tag, text }, std::move(where)));
					}
					if (!entry.coils.empty() && !entry.hasContact)
					{
						std::vector<Diagnostic::Location> where = { at };
						for (const Id coil : entry.coils)
							where.push_back({ block.id(), coil, {} });
						m_diagnostics.push_back(finding(Source::Erc, Severity::Info, QStringLiteral("erc.coilWithoutContacts"), { device->tag }, std::move(where)));
					}
					// Only the counts the article states (0 = not stated); a pushbutton's or switch's device has none (T-162:
					// its contact count is the part's, a stored count of an older file is ignored).
					if (entry.manual)
						continue;
					const DeviceContacts& offered = device->article.contacts;
					const std::pair<const char*, int> stated[ContactKinds] = { { "no", offered.no }, { "nc", offered.nc }, { "main", offered.main } };
					for (int kind = 0; kind < ContactKinds; ++kind)
						if (stated[kind].second > 0 && entry.contacts[kind] > stated[kind].second)
							m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.tooManyContacts"),
															{ device->tag, QString::fromLatin1(stated[kind].first), QString::number(entry.contacts[kind]),
															  QString::number(stated[kind].second) },
															{ at }));
				}
			}

			// Label rules (T-108, D-045 Q9), per block definition. `netOf`: Topology::netRoots(); `partPinsAt`: the pins
			// at each node, labels not counted.
			void checkLabels(const Definition& block, const Topology& topology, const std::vector<std::size_t>& netOf, const std::vector<int>& partPinsAt,
							 const std::vector<int>& segmentsAt)
			{
				using Severity = Diagnostic::Severity;
				using Source = Diagnostic::Source;
				QHash<QString, int> named;			// name -> labels with it (every known kind: one name space)
				QHash<QString, int> pageReferences;	// name -> page references with it
				for (const Topology::LabelPoint& label : topology.labels)
				{
					++named[label.name];
					if (label.kind == Label::Kind::PageReference)
						++pageReferences[label.name];
				}
				std::map<std::size_t, std::vector<const Topology::LabelPoint*>> namesOfNet;	// net root -> the first label of each name on it
				for (const Topology::LabelPoint& label : topology.labels)
				{
					const std::vector<Diagnostic::Location> at = { { block.id(), label.label, {} } };
					const std::size_t node = std::size_t(label.node);
					if (partPinsAt[node] == 0 && segmentsAt[node] == 0)
						m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.unconnectedLabel"), { label.name }, at));
					if (label.kind == Label::Kind::Net && named.value(label.name) == 1)
						m_diagnostics.push_back(finding(Source::Erc, Severity::Info, QStringLiteral("erc.singleNetLabel"), { label.name }, at));
					if (label.kind == Label::Kind::PageReference && pageReferences.value(label.name) == 1)
						m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.unpairedPageReference"), { label.name }, at));
					std::vector<const Topology::LabelPoint*>& names = namesOfNet[netOf[node]];
					if (std::none_of(names.begin(), names.end(), [&label](const Topology::LabelPoint* known) { return known->name == label.name; }))
						names.push_back(&label);
				}
				// Two names on one net: once per net, at the first label of each name.
				for (const auto& entry : namesOfNet)
				{
					const std::vector<const Topology::LabelPoint*>& names = entry.second;
					if (names.size() < 2)
						continue;
					std::vector<Diagnostic::Location> where;
					for (const Topology::LabelPoint* label : names)
						where.push_back({ block.id(), label->label, {} });
					m_diagnostics.push_back(finding(Source::Erc, Severity::Warning, QStringLiteral("erc.namedNetsJoined"), { names[0]->name, names[1]->name },
													std::move(where)));
				}
			}

			// Elements outside the frame of a sheet with paper (T-108, D-045 Q3): an instance (its origin or a pin), a wire
			// point, a label or a graphic's points; once per element, at its first such point. `none` sheets have no frame.
			void checkFrame(const Definition& block)
			{
				for (const Sheet* sheet : byId(block.sheets()))
				{
					const SheetLayout layout = sheetLayout(m_project, *sheet);
					if (!layout.hasPaper())
						continue;
					const auto reportOutside = [&](Id element, const std::vector<QPointF>& points) {
						for (const QPointF& point : points)
							if (!zoneOf(layout, point).inside)
							{
								m_diagnostics.push_back(finding(Diagnostic::Source::Erc, Diagnostic::Severity::Warning, QStringLiteral("erc.outsideFrame"),
																{ sheet->name, QString::number(point.x()), QString::number(point.y()) },
																{ { block.id(), element, {} } }));
								return;
							}
					};
					for (const Instance* instance : byId(sheet->instances()))
					{
						std::vector<QPointF> points = { QPointF(instance->position) };
						if (const Definition* part = m_project.definitionOf(*instance))
							for (const PinDecl& pin : pinsOf(m_project, *part))
								points.push_back(QPointF(instance->pinPosition(pin)));
						reportOutside(instance->id(), points);
					}
					for (const Wire* wire : byId(sheet->wires()))
						reportOutside(wire->id(), std::vector<QPointF>(wire->points.begin(), wire->points.end()));
					for (const Label* label : byId(sheet->labels()))
						reportOutside(label->id(), { QPointF(label->position) });
					for (const Graphic* graphic : byId(sheet->graphics()))
						reportOutside(graphic->id(), shapePoints(graphic->shape));
				}
			}

			const Project& m_project;
			RuntimeModel& m_model;
			std::vector<Diagnostic>& m_diagnostics;
			std::map<QUuid, Topology> m_topologies;
			std::set<QUuid> m_open;	// blocks on the walk's current branch
			std::vector<std::pair<int, int>> m_merges;
			std::vector<Topology::NodeKind> m_kinds;	// parallel to the model's nodes during the walk
			ParameterResolver m_parameters;

			// The first occurrence of a potential name in walk order (joinPotential()).
			struct GlobalPotential
			{
				const BusType* bus = nullptr;	// its bus type; null on a single-conductor net
				std::vector<int> members;		// on a bus: the node per member
				QHash<QString, int> byDomain;	// single conductor: domain -> node
				QString text;					// "A1/A2:PE", "PE" on the root
				Diagnostic::Location at;
				bool mismatch = false;			// compile.busMismatch reported for this name
				// The first logic net of this name with pins (T-198): its signal type, text and location; a later one of
				// another type is compile.logicTypeMismatch, once per name.
				QString signalType;
				QString typeText;
				Diagnostic::Location typeAt;
				bool typeMismatch = false;
			};
			QHash<QString, GlobalPotential> m_potentials;
		};

		// The port and fan-out merge: each set of joined nodes becomes one node, its lowest (for a port the outermost
		// point, as the walk numbers a block's nodes before its children's). The other points leave the node list and stay as aliases of
		// it; the nodes after them move up, and pins and segments are renumbered. Returns the new index of every node of the
		// walk.
		std::vector<int> mergeNodes(RuntimeModel& model, const std::vector<std::pair<int, int>>& merges)
		{
			CS_COMPILE_PROFILING_BLOCK("port merge", CS_COLOR_STAGE_2);
			std::vector<int> index(model.nodes.size());
			std::iota(index.begin(), index.end(), 0);
			if (merges.empty())
				return index;
			std::vector<int> parent(model.nodes.size());
			std::iota(parent.begin(), parent.end(), 0);
			const auto root = [&parent](int node) {
				while (parent[std::size_t(node)] != node)
					node = parent[std::size_t(node)] = parent[std::size_t(parent[std::size_t(node)])];
				return node;
			};
			for (const auto& [inner, outer] : merges)
			{
				const int a = root(inner);
				const int b = root(outer);
				parent[std::size_t(std::max(a, b))] = std::min(a, b);	// the root of a set stays its lowest node
			}

			std::vector<RuntimeModel::Node> kept;
			for (std::size_t node = 0; node < model.nodes.size(); ++node)
			{
				const int into = root(int(node));
				if (into == int(node))
				{
					index[node] = int(kept.size());
					kept.push_back(model.nodes[node]);
				}
				else
				{
					index[node] = index[std::size_t(into)];	// into < node: numbered already
					model.aliases.push_back({ model.nodes[node], index[node] });
				}
			}
			model.nodes = std::move(kept);
			for (RuntimeModel::Component& component : model.components)
				for (int& node : component.nodes)
					node = index[std::size_t(node)];
			for (RuntimeModel::WireSegment& segment : model.segments)
			{
				segment.a = index[std::size_t(segment.a)];
				segment.b = index[std::size_t(segment.b)];
			}
			return index;
		}

		// The domain of every node (T-196): nodes joined by wire segments and the node merge (labels, ports, fan-outs,
		// potentials) form one net, which takes the domain and signal type of its first node, in walk order, whose own
		// definition's net has pins; electrical without any. Run before mergeNodes() (`merges` in walk numbering), so the
		// aliases keep the domain too. Returns the signal type per node (empty off the logic domain).
		std::vector<QString> assignDomains(RuntimeModel& model, const std::vector<std::pair<int, int>>& merges, const std::vector<Topology::NodeKind>& kinds)
		{
			std::vector<int> parent(model.nodes.size());
			std::iota(parent.begin(), parent.end(), 0);
			const auto root = [&parent](int node) {
				while (parent[std::size_t(node)] != node)
					node = parent[std::size_t(node)] = parent[std::size_t(parent[std::size_t(node)])];
				return node;
			};
			const auto join = [&](int a, int b) {
				const int x = root(a);
				const int y = root(b);
				parent[std::size_t(std::max(x, y))] = std::min(x, y);
			};
			for (const RuntimeModel::WireSegment& segment : model.segments)
				join(segment.a, segment.b);
			for (const auto& [a, b] : merges)
				join(a, b);
			std::map<int, const Topology::NodeKind*> netKinds;	// net root -> its first node with pins
			for (std::size_t node = 0; node < model.nodes.size() && node < kinds.size(); ++node)
				if (!kinds[node].domain.isEmpty())
					netKinds.emplace(root(int(node)), &kinds[node]);
			std::vector<QString> types(model.nodes.size());
			for (std::size_t node = 0; node < model.nodes.size(); ++node)
			{
				const auto found = netKinds.find(root(int(node)));
				model.nodes[node].domain = found == netKinds.end() ? Keys::kElectrical : found->second->domain;
				if (found != netKinds.end() && found->second->domain == Keys::kLogic)
					types[node] = found->second->signalType.isEmpty() ? Keys::kBit : found->second->signalType;
			}
			return types;
		}

		// The logic nets of the merged model (T-196): `index` from mergeNodes(), `types` from assignDomains() (both in walk
		// numbering). Logic nodes joined by wire segments are one net (the merge has joined the rest); its pins are the
		// components' logic pins on it, outputs by behaviourLogicOutputs(). Then the logic ERC of Compile.h.
		void buildLogicNets(const Project& project, const QUuid& root, RuntimeModel& model, const std::vector<int>& index, const std::vector<QString>& types,
							std::vector<Diagnostic>& diagnostics)
		{
			model.logicNetOfNode.assign(model.nodes.size(), -1);
			if (std::none_of(model.nodes.begin(), model.nodes.end(), [](const RuntimeModel::Node& node) { return node.domain == Keys::kLogic; }))
				return;
			std::vector<QString> typeOf(model.nodes.size());
			for (std::size_t node = 0; node < index.size() && node < types.size(); ++node)
				if (!types[node].isEmpty())
					typeOf[std::size_t(index[node])] = types[node];
			std::vector<int> parent(model.nodes.size());
			std::iota(parent.begin(), parent.end(), 0);
			const auto find = [&parent](int node) {
				while (parent[std::size_t(node)] != node)
					node = parent[std::size_t(node)] = parent[std::size_t(parent[std::size_t(node)])];
				return node;
			};
			for (const RuntimeModel::WireSegment& segment : model.segments)
			{
				const int a = find(segment.a);
				const int b = find(segment.b);
				parent[std::size_t(std::max(a, b))] = std::min(a, b);
			}
			for (std::size_t node = 0; node < model.nodes.size(); ++node)
			{
				if (model.nodes[node].domain != Keys::kLogic)
					continue;
				const int net = find(int(node));
				if (net == int(node))
				{
					model.logicNetOfNode[node] = int(model.logicNets.size());
					RuntimeModel::LogicNet added;
					added.type = typeOf[node].isEmpty() ? Keys::kBit : typeOf[node];
					model.logicNets.push_back(added);
				}
				else
					model.logicNetOfNode[node] = model.logicNetOfNode[std::size_t(net)];	// net < node: numbered already
				model.logicNets[std::size_t(model.logicNetOfNode[node])].nodes.push_back(int(node));
			}

			// The logic pins of the components, and a pin text per pin for the findings.
			const ParameterResolver names(project, root, nullptr);
			std::map<std::pair<int, int>, QString> pinTexts;
			for (std::size_t c = 0; c < model.components.size(); ++c)
			{
				const RuntimeModel::Component& component = model.components[c];
				const Definition* part = project.definition(component.definition);
				if (!part)
					continue;
				const std::vector<PinDecl> decls = pinsOf(project, *part);
				const QStringList outputs = behaviourLogicOutputs(component.behaviour);
				for (std::size_t k = 0; k < component.pins.size() && k < component.nodes.size(); ++k)
				{
					const int net = model.logicNet(component.nodes[k]);
					const Id pinId = component.pins[k];
					const auto decl = std::find_if(decls.begin(), decls.end(), [pinId](const PinDecl& pin) { return pin.id() == pinId; });
					if (net < 0 || decl == decls.end() || decl->domain != Keys::kLogic)
						continue;	// a pin of another domain on a logic net: compile.mixedDomains
					RuntimeModel::LogicNet& logic = model.logicNets[std::size_t(net)];
					(outputs.contains(decl->name) ? logic.outputs : logic.inputs).push_back({ int(c), int(k) });
					pinTexts[{ int(c), int(k) }] = names.pathText(component.path) + QLatin1Char(':') + decl->name;
				}
			}

			const auto at = [&model](const RuntimeModel::LogicPin& pin) -> Diagnostic::Location {
				const InstancePath& path = model.components[std::size_t(pin.component)].path;
				const auto block = model.blocks.find(InstancePath(path.begin(), path.end() - 1));
				return { block == model.blocks.end() ? QUuid() : block->second, path.back(), path };
			};
			const auto text = [&pinTexts](const RuntimeModel::LogicPin& pin) { return pinTexts[{ pin.component, pin.pin }]; };
			std::vector<char> wired(model.logicNets.size(), 0);	// a wire segment on the net
			for (const RuntimeModel::WireSegment& segment : model.segments)
				if (model.logicNet(segment.a) >= 0)
					wired[std::size_t(model.logicNet(segment.a))] = 1;
			for (std::size_t n = 0; n < model.logicNets.size(); ++n)
			{
				const RuntimeModel::LogicNet& net = model.logicNets[n];
				if (net.outputs.size() > 1)
				{
					std::vector<Diagnostic::Location> where;
					for (const RuntimeModel::LogicPin& output : net.outputs)
						where.push_back(at(output));
					diagnostics.push_back(finding(Diagnostic::Source::Erc, Diagnostic::Severity::Error, QStringLiteral("erc.logicMultipleDrivers"),
												  { text(net.outputs[0]), text(net.outputs[1]) }, std::move(where)));
				}
				else if (net.outputs.empty() && !net.inputs.empty() && (net.inputs.size() > 1 || wired[n]))	// one open input: erc.unconnectedPin
					diagnostics.push_back(finding(Diagnostic::Source::Erc, Diagnostic::Severity::Warning, QStringLiteral("erc.logicUndriven"), { text(net.inputs[0]) },
												  { at(net.inputs[0]) }));
			}
		}
	}

	int RuntimeModel::component(const InstancePath& path) const
	{
		const auto it = componentIndex.find(path);
		return it == componentIndex.end() ? -1 : it->second;
	}

	int RuntimeModel::node(const InstancePath& componentPath, Id pin) const
	{
		const int index = component(componentPath);
		if (index < 0)
			return -1;
		const Component& found = components[std::size_t(index)];
		for (std::size_t k = 0; k < found.pins.size(); ++k)
			if (found.pins[k] == pin)
				return found.nodes[k];
		return -1;
	}

	int RuntimeModel::segment(const InstancePath& block, Id wire, int index, int member) const
	{
		const auto it = segmentIndex.find({ block, wire, index, member });
		return it == segmentIndex.end() ? -1 : it->second;
	}

	int RuntimeModel::nodeAt(const InstancePath& block, Id sheet, const QPoint& point, int member) const
	{
		const auto it = pointIndex.find({ block, sheet, point.x(), point.y(), member });
		return it == pointIndex.end() ? -1 : it->second;
	}

	int RuntimeModel::device(const InstancePath& block, Id deviceId) const
	{
		const auto it = deviceIndex.find({ block, deviceId });
		return it == deviceIndex.end() ? -1 : it->second;
	}

	int RuntimeModel::signal(const SignalRef& ref) const
	{
		const auto it = signalIndex.find(ref);
		return it == signalIndex.end() ? -1 : it->second;
	}

	int RuntimeModel::elementNode(const InstancePath& block, Id element) const
	{
		const auto it = elementIndex.find({ block, element });
		return it == elementIndex.end() ? -1 : it->second;
	}

	int RuntimeModel::logicNet(int node) const
	{
		return node >= 0 && std::size_t(node) < logicNetOfNode.size() ? logicNetOfNode[std::size_t(node)] : -1;
	}

	std::map<QString, LiteralValue> resolvedParameters(const Project& project, const QUuid& root, const InstancePath& path, std::vector<Diagnostic>* diagnostics)
	{
		const Definition* block = project.definition(root);
		if (!block || block->kind() != Definition::Kind::Block)
			return {};
		const ParameterResolver resolver(project, root, diagnostics);
		Scope scope = resolver.resolve(*block, nullptr, root, {}, {});
		InstancePath at;
		for (const Id id : path)
		{
			const Instance* instance = block ? block->instance(id) : nullptr;
			const Definition* definition = instance ? project.definitionOf(*instance) : nullptr;
			if (!definition || definition->kind() == Definition::Kind::Unknown)
				return {};
			at.push_back(id);
			scope = resolver.resolve(*definition, instance, block->id(), at, scope);
			block = definition->kind() == Definition::Kind::Block ? definition : nullptr;
		}
		return scope.values;
	}

	void applyErcSettings(const ProjectSettings& settings, std::vector<Diagnostic>& diagnostics)
	{
		if (settings.erc.empty())
			return;
		const auto severityOf = [&settings](const Diagnostic& diagnostic) -> std::optional<ErcSeverity> {
			if (diagnostic.source != Diagnostic::Source::Erc)
				return std::nullopt;
			const auto found = settings.erc.find(diagnostic.code);
			return found == settings.erc.end() ? std::nullopt : std::optional<ErcSeverity>(found->second);
		};
		diagnostics.erase(std::remove_if(diagnostics.begin(), diagnostics.end(),
										 [&severityOf](const Diagnostic& diagnostic) { return severityOf(diagnostic) == ErcSeverity::Off; }),
						  diagnostics.end());
		for (Diagnostic& diagnostic : diagnostics)
			if (const std::optional<ErcSeverity> severity = severityOf(diagnostic))
				diagnostic.severity = *severity == ErcSeverity::Info ? Diagnostic::Severity::Info
					: *severity == ErcSeverity::Warning ? Diagnostic::Severity::Warning : Diagnostic::Severity::Error;
	}

	CompileResult compile(const Project& project, const QUuid& root)
	{
		CS_COMPILE_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		CompileResult result;
		const Definition* rootDefinition = project.definition(root);
		if (!rootDefinition)
		{
			result.diagnostics.push_back(finding(Diagnostic::Source::Compile, Diagnostic::Severity::Error, QStringLiteral("compile.missingDefinition"),
												 { root.toString(QUuid::WithoutBraces) }, { { root, 0, {} } }));
			return result;
		}
		if (rootDefinition->kind() == Definition::Kind::Unknown)
		{
			result.diagnostics.push_back(finding(Diagnostic::Source::Compile, Diagnostic::Severity::Error, QStringLiteral("compile.unknownDefinitionKind"),
												 { rootDefinition->unknownKind() }, { { root, 0, {} } }));
			return result;
		}

		auto model = std::make_shared<RuntimeModel>();
		Compiler compiler(project, root, *model, result.diagnostics);
		compiler.visitRoot(*rootDefinition);
		const std::vector<QString> types = assignDomains(*model, compiler.merges(), compiler.kinds());
		const std::vector<int> merged = mergeNodes(*model, compiler.merges());
		buildLogicNets(project, root, *model, merged, types, result.diagnostics);
		for (std::size_t n = 0; n < model->nodes.size(); ++n)
		{
			const RuntimeModel::Node& node = model->nodes[n];
			model->pointIndex.emplace(std::make_tuple(node.block, node.sheet, node.point.x(), node.point.y(), node.member), int(n));
		}
		for (const RuntimeModel::NodeAlias& alias : model->aliases)
			model->pointIndex.emplace(std::make_tuple(alias.at.block, alias.at.sheet, alias.at.point.x(), alias.at.point.y(), alias.at.member), alias.node);
		// The node of every wire and label of every block instance (T-232, net lanes).
		for (const auto& [path, id] : model->blocks)
			if (const Definition* block = project.definition(id))
				for (const Sheet& sheet : block->sheets())
				{
					for (const Wire& wire : sheet.wires())
						if (!wire.points.empty())
							if (const int node = model->nodeAt(path, sheet.id(), wire.points.front()); node >= 0)
								model->elementIndex.emplace(std::make_pair(path, wire.id()), node);
					for (const Label& label : sheet.labels())
						if (label.kind != Label::Kind::Unknown)
							if (const int node = model->nodeAt(path, sheet.id(), label.position); node >= 0)
								model->elementIndex.emplace(std::make_pair(path, label.id()), node);
				}

		// Signal table: behaviour signals and action values per component, then the device commands.
		auto addSignal = [&model](const SignalRef& ref)
		{
			if (model->signalIndex.emplace(ref, int(model->signalTable.size())).second)
				model->signalTable.push_back(ref);
		};
		for (const RuntimeModel::Component& component : model->components)
		{
			SignalRef ref;
			ref.path.assign(component.path.begin(), component.path.end() - 1);
			ref.kind = SignalRef::Kind::Signal;
			ref.instance = component.path.back();
			QStringList names;
			if (const QStringList* declared = behaviourSignals(component.behaviour))
				names = *declared;
			for (const auto& entry : component.actions)
				names << entry.first;
			for (const QString& name : names)
			{
				ref.name = name;
				addSignal(ref);
			}
		}
		for (const RuntimeModel::RuntimeDevice& device : model->devices)
		{
			SignalRef ref;
			ref.path = device.block;
			ref.kind = SignalRef::Kind::Command;
			ref.device = device.device;
			ref.name = Keys::kActuated;
			addSignal(ref);
		}

		// The frequency of the AC pass (T-175, D-060 Q7): every AC source of the model must have the same; a transformer
		// passes it on. The first AC source in walk order sets it.
		const RuntimeModel::Component* firstAc = nullptr;
		std::set<double> mixed;
		auto sourceAt = [&model](const RuntimeModel::Component& component) -> Diagnostic::Location
		{
			const InstancePath block(component.path.begin(), component.path.end() - 1);
			const auto found = model->blocks.find(block);
			return { found == model->blocks.end() ? QUuid() : found->second, component.path.back(), component.path };
		};
		for (const RuntimeModel::Component& component : model->components)
		{
			if (component.behaviour != Keys::kSource)
				continue;
			const auto kind = component.parameters.find(Keys::kKind);
			const QString* kindText = kind == component.parameters.end() ? nullptr : std::get_if<QString>(&kind->second);
			if (!kindText || (*kindText != Keys::kAc1 && *kindText != Keys::kAc3 && *kindText != Keys::kPoint))
				continue;
			if (*kindText == Keys::kPoint)
			{
				// A signal source is an AC source only as L1, L2 or L3 (T-219).
				const auto potential = component.parameters.find(Keys::kPotential);
				const QString* name = potential == component.parameters.end() ? nullptr : std::get_if<QString>(&potential->second);
				if (!name || (*name != Keys::kPotentialL1 && *name != Keys::kPotentialL2 && *name != Keys::kPotentialL3))
					continue;
			}
			const auto frequency = component.parameters.find(Keys::kFrequency);
			const double* hertz = frequency == component.parameters.end() ? nullptr : std::get_if<double>(&frequency->second);
			const double hz = hertz ? *hertz : RuntimeModel::kDefaultFrequency;
			if (!firstAc)
			{
				firstAc = &component;
				model->frequency = hz;
			}
			else if (hz != model->frequency && mixed.insert(hz).second)
				result.diagnostics.push_back(finding(Diagnostic::Source::Compile, Diagnostic::Severity::Error, QStringLiteral("compile.mixedFrequencies"),
													 { QString::number(model->frequency), QString::number(hz) }, { sourceAt(*firstAc), sourceAt(component) }));
		}

		applyErcSettings(project.settings, result.diagnostics);
		// Only compile errors block the start; an ERC finding never does, whatever its severity (D1).
		const bool blocked = std::any_of(result.diagnostics.begin(), result.diagnostics.end(), [](const Diagnostic& diagnostic)
			{ return diagnostic.source == Diagnostic::Source::Compile && diagnostic.severity == Diagnostic::Severity::Error; });
		if (!blocked)
			result.model = model;
		return result;
	}
}
