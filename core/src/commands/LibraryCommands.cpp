// @file LibraryCommands.cpp
// @brief definition.makeLocal, library.export and query.libraryDefinitions (T-082); registers the update commands (T-084).
#include "LibraryCommands.h"
#include "LibraryUpdateCommands.h"
#include "file/ProjectFile.h"
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <optional>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;
		constexpr unsigned kAnyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;
		constexpr unsigned kQuery = kAnyMode | CommandFlag::Query;

		CommandResult failure(const Diagnostic& diagnostic)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		CommandResult failure(Diagnostic::Source source, const QString& code, const QStringList& arguments)
		{
			Diagnostic diagnostic;
			diagnostic.source = source;
			diagnostic.code = code;
			diagnostic.arguments = arguments;
			return failure(diagnostic);
		}

		CommandResult success(const QVariant& data = {})
		{
			CommandResult result;
			result.data = data;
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

		QString kindOf(const Definition& definition)
		{
			switch (definition.kind())
			{
			case Definition::Kind::Part:
				return QStringLiteral("part");
			case Definition::Kind::Block:
				return QStringLiteral("block");
			case Definition::Kind::Unknown:
				break;
			}
			return definition.unknownKind();
		}

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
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

		// `definition` and every definition of the project it places, directly or nested (missing ones are placeholders).
		std::set<QUuid> closureOf(const Project& project, const QUuid& definition)
		{
			std::set<QUuid> reached{ definition };
			std::vector<QUuid> open{ definition };
			while (!open.empty())
			{
				const Definition* current = project.definition(open.back());
				open.pop_back();
				for (const Sheet& sheet : current->sheets())
					for (const Instance& instance : sheet.instances())
						if (project.definition(instance.definition) && reached.insert(instance.definition).second)
							open.push_back(instance.definition);
			}
			return reached;
		}

		// `a` equals `b` apart from revision and origin.
		bool sameContent(const Definition& a, const Definition& b)
		{
			Definition normalized = a;
			normalized.revision = b.revision;
			normalized.origin = b.origin;
			return normalized == b;
		}

		// The definitions a library offers (D-042 Q3): authored in it (no origin), not its root.
		bool offered(const Project& library, const Definition& definition)
		{
			return definition.id() != library.root && !definition.readOnly();
		}

		bool sameFile(const QString& a, const QString& b)
		{
			if (a.isEmpty() || b.isEmpty())
				return false;
			const QString canonicalA = QFileInfo(a).canonicalFilePath();
			return !canonicalA.isEmpty() && canonicalA.compare(QFileInfo(b).canonicalFilePath(), Qt::CaseInsensitive) == 0;
		}

		CommandResult makeLocal(CommandContext& context, const Args& args)
		{
			const QString id = QStringLiteral("definition.makeLocal");
			const QString text = args.value(QStringLiteral("definition")).toString();
			const Definition* found = findDefinition(context.project, text);
			if (!found)
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownDefinition"), { text });
			const QUuid library = found->id();
			if (!found->readOnly())
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.notLibraryDefinition"), { idText(library) });

			Definition copy = found->withId(QUuid::createUuid());
			copy.origin = {};
			const QUuid local = copy.id();
			// The instances to re-point: those in editable definitions. A read-only one keeps placing the library definition.
			std::vector<std::pair<QUuid, Id>> uses;
			bool stillPlaced = false;
			for (const auto& [holder, definition] : context.project.definitions())
				for (const Sheet& sheet : definition.sheets())
					for (const Instance& instance : sheet.instances())
						if (instance.definition == library)
						{
							if (definition.readOnly())
								stillPlaced = true;
							else
								uses.emplace_back(holder, instance.id());
						}

			Transaction transaction(context.project, id);
			if (!transaction.addDefinition(copy))
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.refused"), { id });
			for (const auto& [holder, instance] : uses)
				transaction.edit(holder)->instance(instance)->definition = local;
			if (!stillPlaced)
				transaction.removeDefinition(library);
			CommitResult commit = transaction.commit();
			if (!commit.errors.empty())
			{
				CommandResult result;
				result.ok = false;
				result.diagnostics = std::move(commit.errors);
				return result;
			}
			if (context.block == library && !stillPlaced)
				context.block = local;
			CommandResult result = success(idText(local));
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}

		CommandResult exportToLibrary(CommandContext& context, const Args& args)
		{
			const QString text = args.value(QStringLiteral("definition")).toString();
			const QString file = args.value(QStringLiteral("file")).toString();
			const Project& project = context.project;
			const Definition* found = findDefinition(project, text);
			if (!found)
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownDefinition"), { text });
			if (sameFile(file, context.path))
				return failure(Diagnostic::Source::Command, QStringLiteral("library.projectFile"), { file });

			Project library;
			Diagnostic problem;
			if (QFile::exists(file))
			{
				if (!loadLibrary(file, library, problem))
					return failure(problem);
			}
			else
			{
				library.id = QUuid::createUuid();
				library.properties.title = QFileInfo(file).completeBaseName();
			}
			if (found->readOnly() && found->origin.library != library.id)
				return failure(Diagnostic::Source::Command, QStringLiteral("library.foreignDefinition"), { idText(found->id()), found->origin.name });

			QStringList added;
			QStringList replaced;
			for (const QUuid& id : closureOf(project, found->id()))	// std::set: sorted
			{
				const Definition& own = *project.definition(id);
				const Definition* existing = library.definition(id);
				Definition entry = own;
				if (own.readOnly() && own.origin.library == library.id)
				{
					// Embedded from this library: unchanged (read-only), so the library's stays; a lost one comes back.
					if (existing)
						continue;
					if (own.origin.revision > 0)
						entry.revision = own.origin.revision;
					entry.origin = {};
				}
				else if (existing && !own.readOnly())
				{
					if (sameContent(own, *existing))
						continue;
					entry.revision = existing->revision + 1;
				}
				else if (existing && own == *existing)
					continue;
				if (existing)
				{
					library.removeDefinition(id);
					replaced.append(idText(id));
				}
				else
					added.append(idText(id));
				library.addDefinition(entry);
			}
			added.sort();
			replaced.sort();
			if (!saveProject(file, library, problem))
				return failure(problem);
			return success(QVariantMap{ { QStringLiteral("library"), idText(library.id) },
										{ QStringLiteral("added"), added },
										{ QStringLiteral("replaced"), replaced } });
		}

		CommandResult libraryDefinitions(CommandContext&, const Args& args)
		{
			Project library;
			Diagnostic problem;
			if (!loadLibrary(args.value(QStringLiteral("file")).toString(), library, problem))
				return failure(problem);
			QVariantList definitions;
			for (const auto& [id, definition] : library.definitions())	// std::map: sorted by id
			{
				if (!offered(library, definition))
					continue;
				definitions.append(QVariantMap{ { QStringLiteral("id"), idText(id) },
												{ QStringLiteral("name"), nameOf(definition) },
												{ QStringLiteral("kind"), kindOf(definition) },
												{ QStringLiteral("revision"), definition.revision },
												{ QStringLiteral("category"), definition.category } });
			}
			return success(definitions);
		}
	}

	void addLibraryCommands(CommandRegistry& registry)
	{
		const ArgumentInfo definition{ QStringLiteral("definition"), Type::Text, true, QStringLiteral("definition id or English name") };
		const ArgumentInfo file{ QStringLiteral("file"), Type::Text, true, QStringLiteral("library file path") };

		registry.add({ QStringLiteral("definition.makeLocal"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces a library definition by an editable copy with a new id; its instances are re-pointed to the copy.")),
					   { definition }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Make Local Copy")), {}, {} },
					 projectOpen, makeLocal);

		registry.add({ QStringLiteral("library.export"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Adds or replaces a definition and the definitions it uses in a library file; a changed one gets the next revision.")),
					   { definition, file }, kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export to Library")), {},
					   QStringLiteral(":/icons/commands/library.export.svg") },
					 projectOpen, exportToLibrary);

		registry.add({ QStringLiteral("query.libraryDefinitions"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Definitions a library file offers: id, name, kind, revision and category.")),
					   { file }, kQuery, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "List Library Definitions")), {}, {} },
					 {}, libraryDefinitions);

		addLibraryUpdateCommands(registry);	// T-084
	}
}
