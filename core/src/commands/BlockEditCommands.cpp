// @file BlockEditCommands.cpp
// @brief block.fromSelection and block.dissolve (T-076).
#include "BlockEditCommands.h"
#include "edit/BlockOperations.h"
#include "render/HitTest.h"
#include <QStringList>
#include <algorithm>
#include <optional>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;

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

		CommandResult badArgument(const QString& command, const QString& argument)
		{
			return failure(Diagnostic::Source::Command, QStringLiteral("command.badArgument"), { command, argument });
		}

		// An instance or wire of `block` named by an id, `#17`, or the tag (a leading `-` ignored, any case) of the device
		// bound to exactly one instance; nullopt when it names nothing or more than one.
		std::optional<Id> elementOf(const Definition& block, const QVariant& value)
		{
			if (value.typeId() != QMetaType::QString)
				return Id(value.toULongLong());
			QString text = value.toString().trimmed();
			if (text.startsWith(QLatin1Char('#')))
			{
				bool ok = false;
				const Id number = text.mid(1).toUInt(&ok);
				return ok ? std::optional<Id>(number) : std::nullopt;
			}
			if (text.startsWith(QLatin1Char('-')))
				text = text.mid(1);
			std::vector<Id> found;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					if (const Device* device = block.device(instance.device()); device && device->tag.compare(text, Qt::CaseInsensitive) == 0)
						found.push_back(instance.id());
			return found.size() == 1 ? std::optional<Id>(found.front()) : std::nullopt;
		}

		// The `name` argument as ids, the selection when it is absent; nullopt for notation that names nothing.
		std::optional<std::vector<Id>> elementsOf(const CommandContext& context, const Args& args, const QString& name)
		{
			if (!args.contains(name))
				return context.selection;
			const Definition* block = context.project.definition(context.block);
			const QVariant value = args.value(name);
			const QVariantList items = value.typeId() == QMetaType::QVariantList ? value.toList() : QVariantList{ value };
			std::vector<Id> ids;
			for (const QVariant& item : items)
			{
				const std::optional<Id> id = block ? elementOf(*block, item) : std::nullopt;
				if (!id)
					return std::nullopt;
				ids.push_back(*id);
			}
			return ids;
		}

		// "Block <n>": the lowest n no definition has as its English name.
		QString freeBlockName(const Project& project)
		{
			for (int number = 1;; ++number)
			{
				const QString name = QStringLiteral("Block %1").arg(number);
				if (std::none_of(project.definitions().begin(), project.definitions().end(),
								 [&name](const auto& entry) { return localized(entry.second.name, QStringLiteral("en")) == name; }))
					return name;
			}
		}

		// Runs `change` in one transaction labelled with the command id; nullopt from `change` means it refused.
		template<typename Change>
		CommandResult commitEdit(CommandContext& context, const QString& id, Change change)
		{
			Transaction transaction(context.project, id);
			const std::optional<QVariant> data = change(transaction);
			if (!data)
			{
				if (transaction.refusal())
				{
					CommandResult result;
					result.ok = false;
					result.diagnostics.push_back(*transaction.refusal());
					return result;
				}
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.refused"), { id });
			}
			CommitResult commit = transaction.commit();
			if (!commit.errors.empty())
			{
				CommandResult result;
				result.ok = false;
				result.diagnostics = std::move(commit.errors);
				return result;
			}
			CommandResult result;
			result.data = *data;
			result.changes = std::move(commit.changes);
			result.project = std::move(commit.project);
			return result;
		}

		bool editingBlock(const CommandContext& context)
		{
			const Definition* block = context.project.definition(context.block);
			return block && block->kind() == Definition::Kind::Block;
		}
	}

	void addBlockEditCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("block.fromSelection"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Moves the selected instances, wires, labels and graphics into a new block and places it there; each cut net becomes a port.")),
					   { { QStringLiteral("elements"), Type::Elements, false, QStringLiteral("instances, wires, labels and graphics (ids or notation); default: the selection") },
						 { QStringLiteral("name"), Type::Text, false, QStringLiteral("English name of the new block; default: Block <n>") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Create Block from Selection")), {}, {} },
					 editingBlock, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("block.fromSelection");
						 const std::optional<std::vector<Id>> ids = elementsOf(context, args, QStringLiteral("elements"));
						 if (!ids)
							 return badArgument(id, QStringLiteral("elements"));
						 const QString name = args.contains(QStringLiteral("name")) ? args.value(QStringLiteral("name")).toString().trimmed()
																					: freeBlockName(context.project);
						 if (name.isEmpty() || name.contains(QLatin1Char('\n')))
							 return badArgument(id, QStringLiteral("name"));
						 // The texts of the parts that stay, as drawn: the block keeps clear of them (I-031).
						 std::vector<QRectF> texts;
						 const Definition* source = context.project.definition(context.block);
						 const Sheet* sheet = source && !ids->empty() ? source->sheetOf(ids->front()) : nullptr;
						 if (sheet)
							 for (const InstanceLabel& text : instanceLabels(context.project, *source, sheet->id(), context.project.settings.symbolStandard))
								 if (std::find(ids->begin(), ids->end(), text.instance) == ids->end())
									 texts.push_back(text.box);
						 Id created = 0;
						 CommandResult result = commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
							 created = createBlockFromSelection(t, context.block, *ids, name, context.libraries, texts);
							 if (created == 0)
								 return std::nullopt;
							 const Instance* instance = t.project().definition(context.block)->instance(created);
							 return QVariant(QVariantMap{ { QStringLiteral("definition"), instance->definition.toString(QUuid::WithoutBraces) },
														  { QStringLiteral("instance"), qulonglong(created) } });
						 });
						 if (result.ok)
							 context.selection = { created };
						 return result;
					 });

		registry.add({ QStringLiteral("block.dissolve"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Replaces a block instance by the content of its block; the ports become wires to the outer nets.")),
					   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("block instance id or notation (A1, #17); default: the selected instance") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Dissolve Block")), {}, {} },
					 editingBlock, [](CommandContext& context, const Args& args) {
						 const QString id = QStringLiteral("block.dissolve");
						 std::optional<Id> instance;
						 if (args.contains(QStringLiteral("instance")))
						 {
							 const Definition* block = context.project.definition(context.block);
							 instance = block ? elementOf(*block, args.value(QStringLiteral("instance"))) : std::nullopt;
						 }
						 else if (context.selection.size() == 1)
							 instance = context.selection.front();
						 if (!instance)
							 return badArgument(id, QStringLiteral("instance"));
						 std::vector<Id> added;
						 CommandResult result = commitEdit(context, id, [&](Transaction& t) -> std::optional<QVariant> {
							 added = dissolveInstance(t, context.block, *instance);
							 if (added.empty() && t.refusal())
								 return std::nullopt;
							 QVariantList list;
							 for (Id element : added)
								 list.append(qulonglong(element));
							 return QVariant(list);
						 });
						 if (result.ok)
							 context.selection = added;
						 return result;
					 });
	}
}
