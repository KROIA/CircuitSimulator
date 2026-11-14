// @file BlockLockCommands.cpp
// @brief block.lock and block.unlock (T-085; default block and recursive, T-096).
#include "BlockLockCommands.h"
#include <algorithm>
#include <set>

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

		// The block the command acts on without `definition`: the definition of the single selected instance when it
		// places a block, else the current block.
		QUuid defaultBlock(const CommandContext& context)
		{
			const Definition* shown = context.project.definition(context.block);
			const Instance* instance = shown && context.selection.size() == 1 ? shown->instance(context.selection.front()) : nullptr;
			const Definition* placed = instance ? context.project.definition(instance->definition) : nullptr;
			return placed && placed->kind() == Definition::Kind::Block ? placed->id() : context.block;
		}

		// `block` and, with `recursive`, every block it places directly or nested that can change: authored (not from a
		// library), not the root; in id order after `block`.
		std::vector<QUuid> blocksToSet(const Project& project, const QUuid& block, bool recursive)
		{
			std::vector<QUuid> blocks{ block };
			if (!recursive)
				return blocks;
			std::set<QUuid> reached{ block };
			std::vector<QUuid> open{ block };
			std::set<QUuid> nested;
			while (!open.empty())
			{
				const Definition* current = project.definition(open.back());
				open.pop_back();
				if (!current)
					continue;
				for (const Sheet& sheet : current->sheets())
					for (const Instance& instance : sheet.instances())
					{
						const Definition* placed = project.definition(instance.definition);
						if (!placed || !reached.insert(placed->id()).second)
							continue;
						open.push_back(placed->id());
						if (placed->kind() == Definition::Kind::Block && !placed->readOnly() && placed->id() != project.root)
							nested.insert(placed->id());
					}
			}
			blocks.insert(blocks.end(), nested.begin(), nested.end());
			return blocks;
		}

		// Sets the lock of the named block (default: defaultBlock) and, with `recursive`, of its nested blocks in one
		// transaction.
		CommandResult setLocked(CommandContext& context, const Args& args, bool locked)
		{
			const Project& project = context.project;
			const QString text = args.contains(QStringLiteral("definition")) ? args.value(QStringLiteral("definition")).toString() : idText(defaultBlock(context));
			const Definition* found = findDefinition(project, text);
			if (!found)
				return failure(QStringLiteral("edit.unknownDefinition"), { text });
			if (found->kind() != Definition::Kind::Block)
				return failure(QStringLiteral("edit.notBlock"), { idText(found->id()) });
			if (found->id() == project.root)
				return failure(QStringLiteral("edit.rootDefinition"), { idText(found->id()) });
			std::vector<QUuid> blocks = blocksToSet(project, found->id(), args.value(QStringLiteral("recursive")).toBool());
			blocks.erase(std::remove_if(blocks.begin(), blocks.end(), [&project, locked](const QUuid& id) { return project.definition(id)->locked == locked; }),
						 blocks.end());
			if (blocks.empty())
				return CommandResult();

			Transaction transaction(context.project, locked ? QStringLiteral("block.lock") : QStringLiteral("block.unlock"));
			for (const QUuid& id : blocks)
				transaction.edit(id)->locked = locked;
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
		const ArgumentInfo definition{ QStringLiteral("definition"), Type::Text, false,
									   QStringLiteral("block definition id or English name; default: the selected block instance's block, else the current block") };
		const ArgumentInfo recursive{ QStringLiteral("recursive"), Type::Bool, false, QStringLiteral("also every block it places, nested, that is not from a library; default false") };

		registry.add({ QStringLiteral("block.lock"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Locks a block: its content is stored protected in the file and its sheets cannot be opened.")),
					   { definition, recursive }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Lock")), {}, QStringLiteral(":/icons/commands/block.lock.svg") },
					 projectOpen, [](CommandContext& context, const Args& args) { return setLocked(context, args, true); });

		registry.add({ QStringLiteral("block.unlock"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Unlocks a locked block: its content is stored readable again and its sheets can be opened.")),
					   { definition, recursive }, kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Unlock")), {}, {} },
					 projectOpen, [](CommandContext& context, const Args& args) { return setLocked(context, args, false); });
	}
}
