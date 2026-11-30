// @file InstanceTextCommands.cpp
// @brief edit.setInstanceText (T-116): the offset and visibility of one text of a placed instance.
#include "InstanceTextCommands.h"
#include "edit/Transaction.h"
#include "render/AnimationState.h"
#include <QStringList>
#include <cmath>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;
		constexpr double kMaxOffset = 1000;	// grid units

		CommandResult badArgument(const QString& command, const QString& argument)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Command;
			diagnostic.code = QStringLiteral("command.badArgument");
			diagnostic.arguments = QStringList{ command, argument };
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		CommandResult setInstanceText(CommandContext& context, const Args& args)
		{
			const QString command = QStringLiteral("edit.setInstanceText");
			const Id id = Id(args.value(QStringLiteral("instance")).toULongLong());
			const Definition* block = std::as_const(context.project).definition(context.block);
			const Instance* instance = block ? block->instance(id) : nullptr;
			if (!instance)
				return badArgument(command, QStringLiteral("instance"));
			const QString key = args.value(QStringLiteral("key")).toString().trimmed();
			if (key.isEmpty())
				return badArgument(command, QStringLiteral("key"));

			const auto found = instance->texts.find(key);
			InstanceText text = found != instance->texts.end() ? found->second : InstanceText();
			for (const char* axis : { "x", "y" })
			{
				const QString name = QString::fromLatin1(axis);
				if (!args.contains(name))
					continue;
				bool ok = false;
				const double value = args.value(name).toDouble(&ok);
				if (!ok || !std::isfinite(value) || std::abs(value) > kMaxOffset)
					return badArgument(command, name);
				(name == QLatin1String("x") ? text.offset.rx() : text.offset.ry()) = value;
			}
			if (args.contains(QStringLiteral("hidden")))
			{
				text.hidden = args.value(QStringLiteral("hidden")).toBool();
				if (text.hidden)
					text.shown = false;
			}
			if (args.contains(QStringLiteral("shown")))
			{
				// T-220: shown over the symbol's default; stored only where the symbol hides it by default.
				const bool shown = args.value(QStringLiteral("shown")).toBool();
				const Definition* definition = std::as_const(context.project).definition(instance->definition);
				const Symbol* symbol = definition ? symbolOf(*definition, context.project.settings.symbolStandard) : nullptr;
				const bool byDefault = !symbol || !symbol->mirror || symbol->mirror->shown;
				text.hidden = !shown;
				text.shown = shown && !byDefault;
			}

			Transaction transaction(context.project, command);
			Instance* changed = transaction.edit(context.block)->instance(id);
			if (text.offset.isNull() && !text.hidden && !text.shown && text.extra.isEmpty())
				changed->texts.erase(key);	// back where the symbol puts it
			else
				changed->texts[key] = text;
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

	void addInstanceTextCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("edit.setInstanceText"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Moves or hides a text of a placed part, e.g. its cross-reference text (key xref); arguments not given stay.")),
					   { { QStringLiteral("instance"), Type::Id, true, QStringLiteral("instance id in the current block") },
						 { QStringLiteral("key"), Type::Text, true, QStringLiteral("symbol text field key, or xref for the cross-reference text") },
						 { QStringLiteral("x"), Type::Number, false, QStringLiteral("offset in grid units, in the part's frame") },
						 { QStringLiteral("y"), Type::Number, false, QStringLiteral("offset in grid units, in the part's frame") },
						 { QStringLiteral("hidden"), Type::Bool, false, QStringLiteral("hides the text") },
						 { QStringLiteral("shown"), Type::Bool, false, QStringLiteral("shows or hides the text, also a contact mirror its symbol hides by default") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Text Placement")), {}, {} },
					 {}, setInstanceText);
	}
}
