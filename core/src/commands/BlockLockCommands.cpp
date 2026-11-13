// @file BlockLockCommands.cpp
// @brief block.lock and block.unlock (T-085).
#include "BlockLockCommands.h"

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;

		CommandResult failure(const QString& code, const QStringList& arguments)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Edit;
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
				if (localized(entry.second.name, QStringLiteral("en")) == text)
					return &entry.second;
			return nullptr;
		}

		// Sets the lock of the named block (default: the current block) in one transaction.
		CommandResult setLocked(CommandContext& context, const Args& args, bool locked)
		{
			const Project& project = context.project;
			const QString text = args.contains(QStringLiteral("definition")) ? args.value(QStringLiteral("definition")).toString() : idText(context.block);
			const Definition* found = findDefinition(project, text);
			if (!found)
				return failure(QStringLiteral("edit.unknownDefinition"), { text });
			if (found->kind() != Definition::Kind::Block)
				return failure(QStringLiteral("edit.notBlock"), { idText(found->id()) });
			if (found->id() == project.root)
				return failure(QStringLiteral("edit.rootDefinition"), { idText(found->id()) });
			if (found->locked == locked)
				return CommandResult();

			Transaction transaction(context.project, locked ? QStringLiteral("block.lock") : QStringLiteral("block.unlock"));
			transaction.edit(found->id())->locked = locked;
			CommitResult commit = transaction.commit();
			CommandResult result;
			if (!commit.errors.empty())
			{
				result.ok = false;
				result.diagnostics = std::move(commit.errors);
				return result;
			}
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}
	}

	void addBlockLockCommands(CommandRegistry& registry)
	{
		const ArgumentInfo definition{ QStringLiteral("definition"), Type::Text, false, QStringLiteral("block definition id or English name; default: the current block") };

		registry.add({ QStringLiteral("block.lock"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Locks a block: its content is stored protected in the file and its sheets cannot be opened.")),
					   { definition }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Lock")), {}, QStringLiteral(":/icons/commands/block.lock.svg") },
					 projectOpen, [](CommandContext& context, const Args& args) { return setLocked(context, args, true); });

		registry.add({ QStringLiteral("block.unlock"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Unlocks a locked block: its content is stored readable again and its sheets can be opened.")),
					   { definition }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Unlock")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) { return setLocked(context, args, false); });
	}
}
