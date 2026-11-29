// @file DocumentCommands.cpp
// @brief sheet.setFormat and sheet.setFields (T-100; T-218: title block layout and circuit).
#include "DocumentCommands.h"
#include <algorithm>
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

		bool isPlainLine(const QString& text)
		{
			return std::none_of(text.begin(), text.end(), [](QChar c) { return c.category() == QChar::Other_Control; });
		}

		bool currentIsBlock(const CommandContext& context)
		{
			const Definition* block = context.project.definition(context.block);
			return block && block->kind() == Definition::Kind::Block;
		}

		// Runs `change` on a copy of the sheet `args.sheet` of the current block and commits it in one transaction
		// labelled `command`; a refusal of `change` is its argument name.
		template <typename Change>
		CommandResult changeSheet(CommandContext& context, const QString& command, const Args& args, Change change)
		{
			const Id id = Id(args.value(QStringLiteral("sheet")).toULongLong());
			const Definition* block = std::as_const(context.project).definition(context.block);
			const Sheet* current = block ? block->sheet(id) : nullptr;
			if (!current)
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownElement"), { QString::number(id) });
			if (current->kind != Sheet::Kind::Schematic)
				return badArgument(command, QStringLiteral("sheet"));
			Sheet sheet = *current;
			if (const QString bad = change(sheet); !bad.isEmpty())
				return badArgument(command, bad);
			Transaction transaction(context.project, command);
			*transaction.edit(context.block)->sheet(id) = sheet;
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

	void addDocumentCommands(CommandRegistry& registry)
	{
		const ArgumentInfo sheet{ QStringLiteral("sheet"), Type::Id, true, QStringLiteral("sheet id of the current block") };

		registry.add({ QStringLiteral("sheet.setFormat"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the paper format of a sheet: none, or A0 to A4 portrait or landscape with frame and title block.")),
					   { sheet, { QStringLiteral("format"), Type::Text, true, QStringLiteral("none, or A0 to A4 with -portrait or -landscape, e.g. A3-landscape") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Sheet Format")), {}, {} },
					 currentIsBlock, [](CommandContext& context, const Args& args) {
						 return changeSheet(context, QStringLiteral("sheet.setFormat"), args, [&args](Sheet& changed) {
							 const QString format = args.value(QStringLiteral("format")).toString();
							 if (!isSheetFormat(format))
								 return QStringLiteral("format");
							 changed.format = format;
							 return QString();
						 });
					 });

		registry.add({ QStringLiteral("sheet.setFields"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Sets the function (=) and location (+) aspects, the circuit, the title block layout and the custom title-block fields of a sheet; arguments not given stay.")),
					   { sheet,
						 { QStringLiteral("function"), Type::Text, false, QStringLiteral("function aspect without '=', e.g. A1") },
						 { QStringLiteral("location"), Type::Text, false, QStringLiteral("location aspect without '+', e.g. S2") },
						 { QStringLiteral("circuit"), Type::Text, false, QStringLiteral("the circuit the sheet shows (compact title block), one line") },
						 { QStringLiteral("titleBlock"), Type::Text, false, QStringLiteral("title block layout: project (the project's), none, compact or iso") },
						 { QStringLiteral("fields"), Type::Records, false, QStringLiteral("custom title-block fields {key, text}; replace all; key not empty, both one line") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Sheet Fields")), {}, {} },
					 currentIsBlock, [](CommandContext& context, const Args& args) {
						 return changeSheet(context, QStringLiteral("sheet.setFields"), args, [&args](Sheet& changed) {
							 const std::pair<const char*, QString*> aspects[] = { { "function", &changed.function }, { "location", &changed.location } };
							 for (const auto& [name, aspect] : aspects)
							 {
								 const QString key = QString::fromLatin1(name);
								 if (!args.contains(key))
									 continue;
								 const QString text = args.value(key).toString();
								 if (!isPlainLine(text) || text.contains(QLatin1Char('=')) || text.contains(QLatin1Char('+')) || text.contains(QLatin1Char('-')))
									 return key;
								 *aspect = text;
							 }
							 if (args.contains(QStringLiteral("circuit")))
							 {
								 const QString circuit = args.value(QStringLiteral("circuit")).toString();
								 if (!isPlainLine(circuit))
									 return QStringLiteral("circuit");
								 changed.circuit = circuit;
							 }
							 if (args.contains(QStringLiteral("titleBlock")))
							 {
								 const QString text = args.value(QStringLiteral("titleBlock")).toString();
								 const std::optional<TitleBlockStyle> style = titleBlockStyleOf(text);
								 if (!style && text != QLatin1String("project"))
									 return QStringLiteral("titleBlock");
								 changed.titleBlock = style;
							 }
							 if (args.contains(QStringLiteral("fields")))
							 {
								 changed.fields.clear();
								 for (const QVariant& record : args.value(QStringLiteral("fields")).toList())
								 {
									 const QVariantMap field = record.toMap();
									 const QString key = field.value(QStringLiteral("key")).toString();
									 const QString text = field.value(QStringLiteral("text")).toString();
									 if (key.isEmpty() || !isPlainLine(key) || !isPlainLine(text) || changed.fields.count(key))
										 return QStringLiteral("fields");
									 changed.fields[key] = text;
								 }
							 }
							 return QString();
						 });
					 });
	}
}
