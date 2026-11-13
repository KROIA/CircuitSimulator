// @file FindCommands.cpp
// @brief query.find (T-087).
#include "FindCommands.h"
#include "commands/InstancePaths.h"
#include <QVariantList>
#include <algorithm>
#include <map>
#include <optional>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		using Args = QVariantMap;

		struct Place
		{
			InstancePath path;
			QString text;
		};

		bool matches(const QString& candidate, const QString& text)
		{
			return candidate.contains(text, Qt::CaseInsensitive);
		}

		// Adds `block` and, depth-first, the blocks its instances (in id order) reach that `seen` lacks.
		void collectBlocks(const Project& project, const Definition& block, std::set<QUuid>& seen, std::vector<const Definition*>& blocks)
		{
			seen.insert(block.id());
			blocks.push_back(&block);
			std::vector<const Instance*> instances;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					instances.push_back(&instance);
			std::sort(instances.begin(), instances.end(), [](const Instance* a, const Instance* b) { return a->id() < b->id(); });
			for (const Instance* instance : instances)
			{
				const Definition* inner = project.definition(instance->definition);
				if (inner && inner->kind() == Definition::Kind::Block && !seen.count(inner->id()))
					collectBlocks(project, *inner, seen, blocks);
			}
		}

		// The blocks of the project: the root, the blocks it reaches in walk order, then the others.
		std::vector<const Definition*> blocksOf(const Project& project)
		{
			std::vector<const Definition*> blocks;
			std::set<QUuid> seen;
			if (const Definition* root = project.definition(project.root))
				collectBlocks(project, *root, seen, blocks);
			for (const auto& [id, definition] : project.definitions())
				if (definition.kind() == Definition::Kind::Block && !seen.count(id))
					blocks.push_back(&definition);
			return blocks;
		}

		// Where `block` is shown: the root's one empty path, else its instance paths.
		std::vector<Place> placesOf(const Project& project, const Definition& block)
		{
			if (block.id() == project.root)
				return { Place{ {}, QString() } };
			std::vector<Place> places;
			for (const InstancePath& path : instancePathsOf(project, block.id()))
				places.push_back(Place{ path, instancePathText(project, path) });
			return places;
		}

		QVariantList placeList(const std::vector<Place>& places)
		{
			QVariantList list;
			for (const Place& place : places)
			{
				QVariantList ids;
				for (Id step : place.path)
					ids.append(qulonglong(step));
				list.append(QVariantMap{ { QStringLiteral("path"), ids }, { QStringLiteral("text"), place.text } });
			}
			return list;
		}

		QVariantMap hit(const QString& kind, const QString& text, const Definition& block, Id sheet, Id element, const std::vector<Place>& places)
		{
			return QVariantMap{ { QStringLiteral("kind"), kind },
								{ QStringLiteral("text"), text },
								{ QStringLiteral("definition"), block.id().toString(QUuid::WithoutBraces) },
								{ QStringLiteral("sheet"), qulonglong(sheet) },
								{ QStringLiteral("element"), qulonglong(element) },
								{ QStringLiteral("elements"), element != 0 ? QVariantList{ qulonglong(element) } : QVariantList() },
								{ QStringLiteral("locked"), block.locked },
								{ QStringLiteral("paths"), placeList(places) } };
		}

		// The name of `definition` that contains `text`: the English one first, then the other languages; empty for none.
		QString matchedName(const Definition& definition, const QString& text)
		{
			const QString english = localized(definition.name, QStringLiteral("en"));
			if (!english.isEmpty() && matches(english, text))
				return english;
			for (const auto& [language, name] : definition.name)
				if (matches(name, text))
					return name;
			return QString();
		}

		// The hit of `instance` in `block`, if any (see FindCommands.h for the order of the kinds).
		std::optional<QVariantMap> instanceHit(const Project& project, const Definition& block, Id sheet, const Instance& instance,
											   const std::vector<Place>& places, const QString& text)
		{
			const Device* device = block.device(instance.device());
			const QString tag = device ? device->tag : QString();
			if (!tag.isEmpty())
			{
				if (matches(tag, text))
					return hit(QStringLiteral("tag"), tag, block, sheet, instance.id(), places);
				std::vector<Place> named;
				QString first;
				for (const Place& place : places)
				{
					const QString notation = place.text.isEmpty() ? tag : place.text + QLatin1Char('/') + tag;
					if (!matches(notation, text))
						continue;
					if (named.empty())
						first = notation;
					named.push_back(place);
				}
				if (!named.empty())
					return hit(QStringLiteral("notation"), first, block, sheet, instance.id(), named);
			}
			const Definition* definition = project.definition(instance.definition);
			const QString name = definition ? matchedName(*definition, text) : QString();
			if (!name.isEmpty())
				return hit(QStringLiteral("definition"), name, block, sheet, instance.id(), places);
			return std::nullopt;
		}

		CommandResult find(CommandContext& context, const Args& args)
		{
			const Project& project = context.project;
			const QString text = args.value(QStringLiteral("text")).toString().trimmed();
			QVariantList hits;
			if (text.isEmpty())
			{
				CommandResult result;
				result.data = hits;
				return result;
			}
			for (const Definition* block : blocksOf(project))
			{
				const std::vector<Place> places = placesOf(project, *block);
				std::map<Id, qsizetype> deviceHits;	// device -> index in `hits` of its tag or notation hit (I-012)
				for (const Sheet& sheet : block->sheets())
				{
					if (matches(sheet.name, text))
						hits.append(hit(QStringLiteral("sheet"), sheet.name, *block, sheet.id(), 0, places));
					for (const Instance& instance : sheet.instances())
					{
						const std::optional<QVariantMap> found = instanceHit(project, *block, sheet.id(), instance, places, text);
						if (!found)
							continue;
						const QString kind = found->value(QStringLiteral("kind")).toString();
						const bool deviceHit = kind == QLatin1String("tag") || kind == QLatin1String("notation");
						const auto seen = deviceHit ? deviceHits.find(instance.device()) : deviceHits.end();
						if (seen == deviceHits.end())
						{
							if (deviceHit)
								deviceHits.emplace(instance.device(), hits.size());
							hits.append(*found);
							continue;
						}
						// A further part of a device already hit: listed with that hit if on its sheet, else dropped.
						QVariantMap first = hits[seen->second].toMap();
						if (Id(first.value(QStringLiteral("sheet")).toULongLong()) != sheet.id())
							continue;
						QVariantList parts = first.value(QStringLiteral("elements")).toList();
						parts.append(qulonglong(instance.id()));
						first.insert(QStringLiteral("elements"), parts);
						hits[seen->second] = first;
					}
				}
			}
			CommandResult result;
			result.data = hits;
			return result;
		}
	}

	void addFindCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("query.find"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Finds text in tags, notations, definition names and sheet names of all blocks, ignoring case.")),
					   { { QStringLiteral("text"), ArgumentInfo::Type::Text, true, QStringLiteral("the text to find, a case-insensitive substring") } },
					   CommandFlag::EditMode | CommandFlag::SimulationMode | CommandFlag::Query, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Find Text")), {}, {} },
					 {}, find);
	}
}
