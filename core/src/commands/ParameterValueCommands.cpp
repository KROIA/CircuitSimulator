// @file ParameterValueCommands.cpp
// @brief block.removeParameterValue (T-078).
#include "ParameterValueCommands.h"
#include "edit/Transaction.h"
#include <QStringList>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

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

		// An instance of `block` named by an id, `#17`, or the tag (a leading `-` ignored, any case) of the device bound
		// to exactly one instance; 0 when it names nothing or more than one.
		Id instanceOf(const Definition& block, const QVariant& value)
		{
			if (value.typeId() != QMetaType::QString)
			{
				const Instance* instance = block.instance(Id(value.toULongLong()));
				return instance ? instance->id() : 0;
			}
			QString text = value.toString().trimmed();
			if (text.startsWith(QLatin1Char('#')))
			{
				bool ok = false;
				const Id number = text.mid(1).toUInt(&ok);
				return ok && block.instance(number) ? number : 0;
			}
			if (text.startsWith(QLatin1Char('-')))
				text = text.mid(1);
			Id found = 0;
			int count = 0;
			for (const Sheet& sheet : block.sheets())
				for (const Instance& instance : sheet.instances())
					if (const Device* device = block.device(instance.device()); device && device->tag.compare(text, Qt::CaseInsensitive) == 0)
					{
						found = instance.id();
						++count;
					}
			return count == 1 ? found : 0;
		}
	}

	void addParameterValueCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("block.removeParameterValue"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Removes the value an instance keeps for a parameter, e.g. an orphaned one whose key the part no longer declares.")),
					   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("instance id or notation (A1, #17) of the current block; default: the selected instance") },
						 { QStringLiteral("key"), Type::Text, true, {} } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Remove Parameter Value")), {}, {} },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [](CommandContext& context, const QVariantMap& args) {
						 const QString id = QStringLiteral("block.removeParameterValue");
						 const QString key = args.value(QStringLiteral("key")).toString();
						 const Definition* current = context.project.definition(context.block);
						 Id instance = 0;
						 if (current && args.contains(QStringLiteral("instance")))
							 instance = instanceOf(*current, args.value(QStringLiteral("instance")));
						 else if (current && context.selection.size() == 1 && current->instance(context.selection.front()))
							 instance = context.selection.front();
						 if (instance == 0)
							 return failure(Diagnostic::Source::Command, QStringLiteral("command.badArgument"), { id, QStringLiteral("instance") });
						 const Instance* placed = current->instance(instance);
						 if (placed->parameters.find(key) == placed->parameters.end())
							 return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownKey"), { key });

						 Transaction transaction(context.project, id);
						 transaction.edit(context.block)->instance(instance)->parameters.erase(key);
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
					 });
	}
}
