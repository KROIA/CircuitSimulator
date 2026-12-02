// @file Transaction.cpp
// @brief Snapshots, commit with the invariant check, roll back.
#include "edit/Transaction.h"
#include "model/SheetFormat.h"
#include "model/BusNets.h"
#include <algorithm>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		// `outer` places `target`, directly or through other blocks. Missing definitions are placeholders and contain nothing.
		bool contains(const Project& project, const Definition& outer, const QUuid& target, std::set<QUuid>& visited)
		{
			for (const Sheet& s : outer.sheets())
			{
				for (const Instance& i : s.instances())
				{
					if (i.definition == target)
						return true;
					if (!visited.insert(i.definition).second)
						continue;
					const Definition* inner = project.definitionOf(i);
					if (inner && contains(project, *inner, target, visited))
						return true;
				}
			}
			return false;
		}

		// The element of `sheet` with `id` as it is stored (instance, wire, label or graphic); compares old and new.
		template<typename Item>
		const Item* findIn(const std::vector<Item>& items, Id id)
		{
			const auto found = std::find_if(items.begin(), items.end(), [id](const Item& item) { return item.id() == id; });
			return found != items.end() ? &*found : nullptr;
		}

		// `point` lies on a straight run of one of `wires` (ends included).
		bool onWires(const std::vector<Wire>& wires, const QPointF& point)
		{
			for (const Wire& wire : wires)
				for (std::size_t k = 1; k < wire.points.size(); ++k)
				{
					const QPointF a(wire.points[k - 1]);
					const QPointF b(wire.points[k]);
					const bool vertical = a.x() == b.x() && point.x() == a.x();
					const bool horizontal = a.y() == b.y() && point.y() == a.y();
					if ((vertical && point.y() >= std::min(a.y(), b.y()) && point.y() <= std::max(a.y(), b.y()))
						|| (horizontal && point.x() >= std::min(a.x(), b.x()) && point.x() <= std::max(a.x(), b.x())))
						return true;
				}
			return false;
		}

		// The first element of `after` the rule of Transaction::outsideFrame refuses on a sheet with `area`, and its
		// first point outside; `before` is the sheet before the transaction (nullptr: it is new).
		std::optional<std::pair<Id, QPointF>> outsideOn(const Project& project, const Sheet& after, const Sheet* before, const QRectF& area)
		{
			// Only elements that are new or changed are checked.
			std::vector<Id> ids;
			const auto collect = [&ids, before](const auto& items, const auto& olds) {
				for (const auto& item : items)
					if (!before)
						ids.push_back(item.id());
					else if (const auto* old = findIn(olds, item.id()); !old || !(*old == item))
						ids.push_back(item.id());
			};
			collect(after.instances(), before ? before->instances() : after.instances());
			collect(after.wires(), before ? before->wires() : after.wires());
			collect(after.labels(), before ? before->labels() : after.labels());
			collect(after.graphics(), before ? before->graphics() : after.graphics());
			for (const Id id : ids)
			{
				const std::vector<QPointF> points = framePoints(project, after, id);
				const double beyond = overshoot(area, points);
				if (beyond <= 0)
					continue;
				if (before)
				{
					const std::vector<QPointF> old = framePoints(project, *before, id);
					if (!old.empty() && beyond <= overshoot(area, old))
						continue;	// was outside as far already: stays, or moves along or inwards
					if (const Wire* wire = findIn(after.wires(), id))
						if (std::all_of(wire->points.begin(), wire->points.end(),
										[&](const QPoint& point) { return area.contains(QPointF(point)) || onWires(before->wires(), QPointF(point)); }))
							continue;	// a piece of a wire that was there (split or merged)
				}
				const auto first = std::find_if(points.begin(), points.end(), [&area](const QPointF& point) { return !area.contains(point); });
				return std::make_pair(id, *first);
			}
			return std::nullopt;
		}

		// "K1:OUT", "#7:IN1" for an untagged instance (as compile's findings name a pin).
		QString pinText(const Project& project, const Definition& block, const PinRef& ref)
		{
			const Instance* instance = block.instance(ref.instance);
			if (!instance)
				return QStringLiteral("#%1").arg(ref.instance);
			const Device* device = instance->device() != 0 ? block.device(instance->device()) : nullptr;
			QString pin = QString::number(ref.pin);
			if (const Definition* definition = project.definitionOf(*instance))
				for (const PinDecl& decl : pinsOf(project, *definition))
					if (decl.id() == ref.pin)
						pin = decl.name;
			return (device && !device->tag.isEmpty() ? device->tag : QStringLiteral("#%1").arg(instance->id())) + QLatin1Char(':') + pin;
		}

		// The distinct signal types of a logic net, in net order.
		QStringList typesOf(const BusNets::LogicNet& net)
		{
			QStringList types;
			for (const auto& pin : net.pins)
				if (!types.contains(pin.second))
					types.append(pin.second);
			return types;
		}

		// A sheet of an unknown kind (T-069) that `after` changed; 0 when none. Removing it is allowed.
		Id changedUnknownSheet(const Definition& before, const Definition& after)
		{
			for (const Sheet& s : after.sheets())
			{
				if (s.kind == Sheet::Kind::Schematic)
					continue;
				const Sheet* old = before.sheet(s.id());
				if (!old || !(*old == s))
					return s.id();
			}
			return 0;
		}
	}

	Definition* Transaction::edit(const QUuid& definition)
	{
		CS_EDIT_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		Definition* target = m_project.definition(definition);
		if (target && !m_before.count(definition))
			m_before.emplace(definition, *target);
		return target;
	}

	bool Transaction::addDefinition(const Definition& definition)
	{
		if (!m_project.addDefinition(definition))
			return false;
		m_added.push_back(definition.id());
		return true;
	}

	bool Transaction::removeDefinition(const QUuid& definition)
	{
		const Definition* target = m_project.definition(definition);
		if (!target)
			return false;
		const auto added = std::find(m_added.begin(), m_added.end(), definition);
		if (added != m_added.end())
		{
			m_added.erase(added);
			m_before.erase(definition);
		}
		else
		{
			const auto before = m_before.find(definition);
			m_removed.push_back(before != m_before.end() ? std::move(before->second) : *target);
			if (before != m_before.end())
				m_before.erase(before);
		}
		return m_project.removeDefinition(definition);
	}

	ProjectProperties& Transaction::editProperties()
	{
		if (!m_propertiesBefore)
			m_propertiesBefore = m_project.properties;
		return m_project.properties;
	}

	ProjectSettings& Transaction::editSettings()
	{
		if (!m_settingsBefore)
			m_settingsBefore = m_project.settings;
		return m_project.settings;
	}

	std::vector<BusType>& Transaction::editBusTypes()
	{
		if (!m_busTypesBefore)
			m_busTypesBefore = m_project.busTypes;
		return m_project.busTypes;
	}

	CommitResult Transaction::commit()
	{
		CS_EDIT_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		CommitResult result;
		// Ids and the device's block are refused by the model on every change; a cycle needs the whole project.
		// A new cycle passes through a changed or added definition, so only those are checked.
		std::vector<QUuid> touched = m_added;
		for (const auto& entry : m_before)
			touched.push_back(entry.first);
		for (const QUuid& id : touched)
		{
			const Definition& changed = *m_project.definition(id);
			std::set<QUuid> visited;
			if (contains(m_project, changed, changed.id(), visited))
			{
				Diagnostic error;
				error.code = QStringLiteral("edit.recursiveDefinition");
				error.source = Diagnostic::Source::Edit;
				error.locations.push_back({ changed.id() });
				result.errors.push_back(error);
			}
		}
		// A library definition embedded here is read-only (T-082, 01 rule 4): its content may not change. Replacing it
		// as a whole under another origin (update from library) is allowed; definition.makeLocal adds a copy instead.
		for (const auto& [id, before] : m_before)
		{
			const Definition& after = *m_project.definition(id);
			if (before.readOnly() && after.origin == before.origin && !(before == after))
			{
				Diagnostic error;
				error.code = QStringLiteral("edit.readOnlyDefinition");
				error.source = Diagnostic::Source::Edit;
				error.arguments = { id.toString(QUuid::WithoutBraces), localized(before.name, QStringLiteral("en")), before.origin.name };
				error.locations.push_back({ id });
				result.errors.push_back(error);
			}
		}
		// Page mode (T-136): nothing is placed or moved outside the frame's drawing area.
		if (std::optional<Diagnostic> outside = outsideFrame())
			result.errors.push_back(std::move(*outside));
		// One signal type per logic net (T-233, D-072): no edit joins logic nets of different types.
		if (std::optional<Diagnostic> mismatch = logicTypeMismatch())
			result.errors.push_back(std::move(*mismatch));
		// A sheet of an unknown kind is not editable (04 section 5): nothing may change it, nor add one.
		for (const auto& [id, before] : m_before)
		{
			if (const Id sheet = changedUnknownSheet(before, *m_project.definition(id)))
			{
				Diagnostic error;
				error.code = QStringLiteral("edit.unsupportedSheet");
				error.source = Diagnostic::Source::Edit;
				error.arguments = { QString::number(sheet), m_project.definition(id)->sheet(sheet)->unknownKind() };
				error.locations.push_back({ id, sheet });
				result.errors.push_back(error);
			}
		}
		if (!result.errors.empty())
		{
			rollBack();
			return result;
		}
		// Every new port gets its automatic placement written down, so a later port does not shift it; a removed port
		// drops its placement (01 rule 5). Its outer wire ends stay; ERC reports them.
		for (const QUuid& id : touched)
		{
			Definition& changed = *m_project.definition(id);
			if (changed.kind() != Definition::Kind::Block || changed.readOnly())
				continue;
			std::map<Id, PinPlacement> placements = pinPlacements(m_project, changed);
			if (!(placements == changed.appearance.pins))
				changed.appearance.pins = std::move(placements);
		}
		for (const QUuid& id : m_added)
		{
			result.project.added.push_back(*m_project.definition(id));
			m_before.erase(id);	// edited after adding: the added snapshot holds it
		}
		result.project.removed = std::move(m_removed);
		for (auto& [id, before] : m_before)
		{
			Definition& after = *m_project.definition(id);
			if (before == after)	// touched but not changed: no undo step, and the stamp it had (file.save compares it)
				after = std::move(before);
			else
			{
				if (after.stamp() == before.stamp())	// only public fields changed
					after.renewStamp();
				result.changes.push_back({ std::move(before), after });
			}
		}
		if (m_propertiesBefore && *m_propertiesBefore != m_project.properties)
			result.project.properties = ProjectChange::Swap<ProjectProperties>{ *m_propertiesBefore, m_project.properties };
		if (m_settingsBefore && *m_settingsBefore != m_project.settings)
			result.project.settings = ProjectChange::Swap<ProjectSettings>{ *m_settingsBefore, m_project.settings };
		if (m_busTypesBefore && *m_busTypesBefore != m_project.busTypes)
			result.project.busTypes = ProjectChange::Swap<std::vector<BusType>>{ *m_busTypesBefore, m_project.busTypes };
		m_before.clear();
		m_added.clear();
		m_removed.clear();
		m_propertiesBefore.reset();
		m_settingsBefore.reset();
		m_busTypesBefore.reset();
		return result;
	}

	std::optional<Diagnostic> Transaction::outsideFrame() const
	{
		CS_EDIT_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		for (const auto& [id, before] : m_before)
		{
			const Definition* after = m_project.definition(id);
			if (!after || after->kind() != Definition::Kind::Block || !(after->origin == before.origin)
				|| std::find(m_added.begin(), m_added.end(), id) != m_added.end())
				continue;
			for (const Sheet& sheet : after->sheets())
			{
				if (sheet.kind != Sheet::Kind::Schematic)
					continue;
				const std::optional<QRectF> area = drawingArea(sheetLayout(m_project, sheet));
				if (!area)
					continue;
				const Sheet* old = before.sheet(sheet.id());
				if (old && *old == sheet)
					continue;
				if (const std::optional<std::pair<Id, QPointF>> outside = outsideOn(m_project, sheet, old, *area))
				{
					Diagnostic error;
					error.code = QStringLiteral("edit.outsideFrame");
					error.source = Diagnostic::Source::Edit;
					error.arguments = { sheet.name, QString::number(outside->second.x()), QString::number(outside->second.y()) };
					error.locations.push_back({ id, outside->first, {} });
					return error;
				}
			}
		}
		return std::nullopt;
	}

	std::optional<Diagnostic> Transaction::logicTypeMismatch() const
	{
		CS_EDIT_PROFILING_FUNCTION(CS_COLOR_STAGE_2);
		for (const auto& [id, before] : m_before)
		{
			const Definition* after = m_project.definition(id);
			if (!after || after->kind() != Definition::Kind::Block || after->stamp() == before.stamp()
				|| std::find(m_added.begin(), m_added.end(), id) != m_added.end())
				continue;
			const std::shared_ptr<const BusNets> nets = busNets(m_project, *after);
			std::optional<std::map<PinRef, QStringList>> typesBefore;	// a pin -> the types of its logic net before
			for (const BusNets::LogicNet& net : nets->logicNets)
			{
				const QStringList types = typesOf(net);
				if (types.size() < 2)
					continue;
				if (!typesBefore)
				{
					typesBefore.emplace();
					for (const BusNets::LogicNet& old : computeBusNets(m_project, before).logicNets)
					{
						const QStringList oldTypes = typesOf(old);
						for (const auto& pin : old.pins)
							typesBefore->emplace(pin.first, oldTypes);
					}
				}
				const bool known = std::any_of(net.pins.begin(), net.pins.end(), [&](const std::pair<PinRef, QString>& pin) {
					const auto found = typesBefore->find(pin.first);
					return found != typesBefore->end()
						&& std::all_of(types.begin(), types.end(), [&found](const QString& type) { return found->second.contains(type); });
				});
				if (known)
					continue;	// a mixed net of an older file, no new type joined it
				// Named: a pin of the net with the most types before (a mixed net of an older file: one of its pins) and a
				// pin of a type that net did not carry.
				const auto typesOfPin = [&](const std::pair<PinRef, QString>& pin) {
					const auto found = typesBefore->find(pin.first);
					return found != typesBefore->end() && !found->second.isEmpty() ? found->second : QStringList{ pin.second };
				};
				auto first = net.pins.begin();
				for (auto pin = net.pins.begin(); pin != net.pins.end(); ++pin)
					if (typesOfPin(*pin).size() > typesOfPin(*first).size())
						first = pin;
				const QStringList established = typesOfPin(*first);
				auto other = std::find_if(net.pins.begin(), net.pins.end(),
										  [&established](const std::pair<PinRef, QString>& pin) { return !established.contains(pin.second); });
				if (other == net.pins.end())
					other = std::find_if(net.pins.begin(), net.pins.end(), [&first](const std::pair<PinRef, QString>& pin) { return pin.second != first->second; });
				Diagnostic error;
				error.code = QStringLiteral("edit.logicTypeMismatch");
				error.source = Diagnostic::Source::Edit;
				error.arguments = { pinText(m_project, *after, first->first), first->second, pinText(m_project, *after, other->first), other->second };
				error.locations.push_back({ id, first->first.instance, {} });
				error.locations.push_back({ id, other->first.instance, {} });
				return error;
			}
		}
		return std::nullopt;
	}

	void Transaction::refuse(const QString& code, const QStringList& arguments)
	{
		Diagnostic refusal;
		refusal.source = Diagnostic::Source::Edit;
		refusal.code = code;
		refusal.arguments = arguments;
		m_refusal = refusal;
	}

	void Transaction::rollBack()
	{
		for (const QUuid& id : m_added)
		{
			m_project.removeDefinition(id);
			m_before.erase(id);
		}
		for (auto& [id, before] : m_before)
			*m_project.definition(id) = std::move(before);
		for (const Definition& removed : m_removed)
			m_project.addDefinition(removed);
		if (m_propertiesBefore)
			m_project.properties = *m_propertiesBefore;
		if (m_settingsBefore)
			m_project.settings = *m_settingsBefore;
		if (m_busTypesBefore)
			m_project.busTypes = *m_busTypesBefore;
		m_before.clear();
		m_added.clear();
		m_removed.clear();
		m_propertiesBefore.reset();
		m_settingsBefore.reset();
		m_busTypesBefore.reset();
	}
}
