// @file LibraryUpdateCommands.cpp
// @brief query.outdatedDefinitions and library.update (T-084; pruning of unplaced old dependencies, T-096).
#include "LibraryUpdateCommands.h"
#include "commands/ProjectSession.h"
#include <QStringList>
#include <algorithm>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;
		constexpr unsigned kQuery = CommandFlag::EditMode | CommandFlag::SimulationMode | CommandFlag::Query;

		CommandResult failure(Diagnostic::Source source, const QString& code, const QStringList& arguments)
		{
			Diagnostic diagnostic;
			diagnostic.source = source;
			diagnostic.code = code;
			diagnostic.arguments = arguments;
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		QString idText(const QUuid& id)
		{
			return id.toString(QUuid::WithoutBraces);
		}

		QString nameOf(const Definition& definition)
		{
			return localized(definition.name, QStringLiteral("en"));
		}

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
		}

		// The revision an embedded definition has from its library: the origin's, else its own.
		int embeddedRevision(const Definition& definition)
		{
			return definition.origin.revision > 0 ? definition.origin.revision : definition.revision;
		}

		// An outdated definition of the project and the newer one its library offers.
		struct Outdated
		{
			const Definition* own = nullptr;
			const Project* library = nullptr;
			const Definition* offered = nullptr;
		};

		// The outdated definitions of the project, by id (see the header).
		std::vector<Outdated> outdatedDefinitions(const CommandContext& context)
		{
			std::vector<Outdated> outdated;
			for (const auto& [id, own] : context.project.definitions())	// std::map: sorted by id
			{
				if (!own.readOnly() || own.origin.library.isNull())
					continue;
				Outdated best{ &own, nullptr, nullptr };
				for (const Project& library : context.libraries)
				{
					if (library.id != own.origin.library)
						continue;
					const Definition* offered = library.definition(id);
					// Offered: authored in the library (no origin), not its root (D-042 Q3).
					if (!offered || offered->readOnly() || id == library.root || offered->revision <= embeddedRevision(own))
						continue;
					if (!best.offered || offered->revision > best.offered->revision)
					{
						best.library = &library;
						best.offered = offered;
					}
				}
				if (best.offered)
					outdated.push_back(best);
			}
			return outdated;
		}

		// Every definition `definition` places in `project`, directly or nested, without itself.
		std::set<QUuid> placedBy(const Project& project, const QUuid& definition)
		{
			std::set<QUuid> reached;
			std::vector<QUuid> open{ definition };
			while (!open.empty())
			{
				const Definition* current = project.definition(open.back());
				open.pop_back();
				if (!current)
					continue;
				for (const Sheet& sheet : current->sheets())
					for (const Instance& instance : sheet.instances())
						if (project.definition(instance.definition) && reached.insert(instance.definition).second)
							open.push_back(instance.definition);
			}
			reached.erase(definition);
			return reached;
		}

		// Removes from the transaction's project each candidate that no definition places any more, until none is left
		// to remove (a removed one may have been the last to place another).
		void pruneUnplaced(Transaction& transaction, std::set<QUuid> candidates)
		{
			for (bool changed = true; changed;)
			{
				changed = false;
				std::set<QUuid> placed;
				for (const auto& [holder, definition] : transaction.project().definitions())
					for (const Sheet& sheet : definition.sheets())
						for (const Instance& instance : sheet.instances())
							if (instance.definition != holder)
								placed.insert(instance.definition);
				for (auto it = candidates.begin(); it != candidates.end();)
				{
					if (placed.count(*it) || !transaction.removeDefinition(*it))
					{
						++it;
						continue;
					}
					it = candidates.erase(it);
					changed = true;
				}
			}
		}

		// A definition by id text, else by English name.
		const Definition* findDefinition(const Project& project, const QString& text)
		{
			if (const Definition* byId = project.definition(QUuid::fromString(text)))
				return byId;
			for (const auto& entry : project.definitions())
				if (nameOf(entry.second) == text)
					return &entry.second;
			return nullptr;
		}

		CommandResult queryOutdated(CommandContext& context, const Args&)
		{
			QVariantList list;
			for (const Outdated& entry : outdatedDefinitions(context))
			{
				const int revision = embeddedRevision(*entry.own);
				QVariantList notes;
				for (const ChangeNote& note : entry.offered->changeNotes)
				{
					if (note.revision <= revision || note.revision > entry.offered->revision)
						continue;
					QVariantMap text;
					for (const auto& [language, words] : note.text)
						text.insert(language, words);
					notes.append(QVariantMap{ { QStringLiteral("revision"), note.revision }, { QStringLiteral("text"), text } });
				}
				list.append(QVariantMap{ { QStringLiteral("id"), idText(entry.own->id()) },
										 { QStringLiteral("name"), nameOf(*entry.own) },
										 { QStringLiteral("library"), idText(entry.library->id) },
										 { QStringLiteral("libraryName"), entry.library->properties.title },
										 { QStringLiteral("revision"), revision },
										 { QStringLiteral("offered"), entry.offered->revision },
										 { QStringLiteral("notes"), notes } });
			}
			CommandResult result;
			result.data = list;
			return result;
		}

		CommandResult update(CommandContext& context, const Args& args)
		{
			const QString id = QStringLiteral("library.update");
			const std::vector<Outdated> outdated = outdatedDefinitions(context);
			std::vector<Outdated> targets;
			if (args.contains(QStringLiteral("definitions")))
			{
				for (const QString& part : args.value(QStringLiteral("definitions")).toString().split(QLatin1Char(';'), Qt::SkipEmptyParts))
				{
					const QString text = part.trimmed();
					if (text.isEmpty())
						continue;
					const Definition* found = findDefinition(context.project, text);
					if (!found)
						return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownDefinition"), { text });
					const auto match = std::find_if(outdated.begin(), outdated.end(), [found](const Outdated& entry) { return entry.own == found; });
					if (match == outdated.end())
						return failure(Diagnostic::Source::Command, QStringLiteral("library.upToDate"), { idText(found->id()), nameOf(*found) });
					targets.push_back(*match);
				}
			}
			else
				targets = outdated;

			// Copy what is needed before the transaction changes the project (the entries point into it).
			struct Target
			{
				QUuid definition;
				const Project* library = nullptr;
			};
			std::vector<Target> work;
			std::set<QUuid> named;
			for (const Outdated& entry : targets)
			{
				work.push_back({ entry.own->id(), entry.library });
				named.insert(entry.own->id());
			}
			// Prune candidates: what the old revisions placed, directly or nested, that is embedded from the same
			// library; the definitions being updated themselves are kept.
			std::set<QUuid> candidates;
			for (const Outdated& entry : targets)
				for (const QUuid& placed : placedBy(context.project, entry.own->id()))
				{
					const Definition* dependency = context.project.definition(placed);
					if (dependency->readOnly() && dependency->origin.library == entry.own->origin.library && !named.count(placed)
						&& placed != context.project.root)
						candidates.insert(placed);
				}
			if (work.empty())
			{
				CommandResult result;
				result.data = QStringList();
				return result;
			}

			Transaction transaction(context.project, id);
			std::set<QUuid> visited;
			QStringList updated;
			for (const Target& target : work)
			{
				const Project& library = *target.library;
				std::vector<QUuid> open{ target.definition };
				while (!open.empty())
				{
					const QUuid current = open.back();
					open.pop_back();
					const Definition* source = library.definition(current);
					if (!source || !visited.insert(current).second)
						continue;
					// As embedDefinition: one authored in the library gets it as origin, one the library embedded keeps its own.
					Definition entry = *source;
					if (entry.origin.empty() && entry.kind() != Definition::Kind::Unknown)
						entry.origin = DefinitionOrigin{ library.id, library.properties.title, entry.revision, {} };
					const Definition* own = transaction.project().definition(current);
					if (!own)
					{
						if (!transaction.addDefinition(entry))
							return failure(Diagnostic::Source::Edit, QStringLiteral("edit.refused"), { id });
						updated.append(idText(current));
					}
					else if (own->readOnly() && own->origin.library == entry.origin.library && entry.origin.revision > embeddedRevision(*own))
					{
						*transaction.edit(current) = entry;
						updated.append(idText(current));
					}
					for (const Sheet& sheet : source->sheets())
						for (const Instance& instance : sheet.instances())
							if (library.definition(instance.definition))
								open.push_back(instance.definition);
				}
			}
			pruneUnplaced(transaction, candidates);
			CommitResult commit = transaction.commit();
			if (!commit.errors.empty())
			{
				CommandResult result;
				result.ok = false;
				result.diagnostics = std::move(commit.errors);
				return result;
			}

			// A location the update removed falls back (see the header).
			const Project& project = context.project;
			if (!project.definition(context.block)
				|| (!context.instancePath.empty() && blockAtPath(project, project.root, context.instancePath) != context.block))
			{
				context.block = project.root;
				context.instancePath.clear();
				context.selection.clear();
			}
			if (const Definition* block = project.definition(context.block); block && !block->sheet(context.sheet))
				context.sheet = block->sheets().empty() ? 0 : block->sheets().front().id();
			if (updated.contains(idText(context.block)))
				context.selection.clear();

			updated.sort();
			CommandResult result;
			result.data = updated;
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}
	}

	void addLibraryUpdateCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("query.outdatedDefinitions"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Library definitions of the project whose library offers a newer revision, with its change notes.")),
					   {}, kQuery, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Outdated Definitions")), {}, {} },
					 projectOpen, queryOutdated);

		registry.add({ QStringLiteral("library.update"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces library definitions by the newer revision of their library, with the definitions it uses (one undo step); instances, wires and values stay.")),
					   { { QStringLiteral("definitions"), Type::Text, false, QStringLiteral("definition ids or English names, separated by ';'; default: every outdated one") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Update from Library")), {},
					   QStringLiteral(":/icons/commands/library.update.svg") },
					 projectOpen, update);
	}
}
