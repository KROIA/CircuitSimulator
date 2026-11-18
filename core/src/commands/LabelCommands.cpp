// @file LabelCommands.cpp
// @brief edit.setLabel (T-116): changes the kind or rotation of a label.
#include "LabelCommands.h"
#include "edit/Transaction.h"
#include <QStringList>
#include <cmath>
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

		// The kinds a label can be set to (as edit.placeLabel names them).
		std::optional<Label::Kind> labelKind(const QString& text)
		{
			if (text == QLatin1String("net"))
				return Label::Kind::Net;
			if (text == QLatin1String("pageReference"))
				return Label::Kind::PageReference;
			if (text == QLatin1String("potential"))
				return Label::Kind::Potential;
			return std::nullopt;
		}

		CommandResult setLabel(CommandContext& context, const Args& args)
		{
			const QString command = QStringLiteral("edit.setLabel");
			const Id id = Id(args.value(QStringLiteral("label")).toULongLong());
			const Definition* block = std::as_const(context.project).definition(context.block);
			const Label* label = block ? block->label(id) : nullptr;
			if (!label)
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unknownElement"), { QString::number(id) });
			if (label->kind == Label::Kind::Unknown)
				return failure(Diagnostic::Source::Edit, QStringLiteral("edit.unsupportedLabel"),
							   { QString::number(id), label->raw.value(QStringLiteral("kind")).toString() });
			Label::Kind kind = label->kind;
			if (args.contains(QStringLiteral("kind")))
			{
				const std::optional<Label::Kind> chosen = labelKind(args.value(QStringLiteral("kind")).toString());
				if (!chosen)
					return failure(Diagnostic::Source::Command, QStringLiteral("command.badArgument"), { command, QStringLiteral("kind") });
				kind = *chosen;
			}
			int rotation = label->rotation;
			if (args.contains(QStringLiteral("rotation")))
			{
				const double value = args.value(QStringLiteral("rotation")).toDouble();
				rotation = std::isfinite(value) ? int(std::lround(value)) : -1;
				if (rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270)
					return failure(Diagnostic::Source::Edit, QStringLiteral("edit.badRotation"), { args.value(QStringLiteral("rotation")).toString() });
			}

			Transaction transaction(context.project, command);
			Label* changed = transaction.edit(context.block)->label(id);
			changed->kind = kind;
			changed->rotation = rotation;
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

	void addLabelCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("edit.setLabel"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Changes the kind (net label, page reference, potential) or the rotation of a label; arguments not given stay.")),
					   { { QStringLiteral("label"), Type::Id, true, QStringLiteral("label id in the current block") },
						 { QStringLiteral("kind"), Type::Text, false, QStringLiteral("net, pageReference or potential") },
						 { QStringLiteral("rotation"), Type::Number, false, QStringLiteral("0, 90, 180 or 270: where the text goes") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Set Label")), {}, {} },
					 {}, setLabel);
	}
}
