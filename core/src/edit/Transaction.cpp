// @file Transaction.cpp
// @brief Snapshots, commit with the invariant check, roll back.
#include "edit/Transaction.h"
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
					const Definition* inner = project.definition(i.definition);
					if (inner && contains(project, *inner, target, visited))
						return true;
				}
			}
			return false;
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
