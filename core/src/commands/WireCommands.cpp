// @file WireCommands.cpp
// @brief edit.moveWireVertex (T-093).
#include "WireCommands.h"
#include "edit/Operations.h"
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

		constexpr unsigned kEdit = CommandFlag::EditMode | CommandFlag::ChangesDocument;

		QPoint pointOf(const QVariant& value)
		{
			if (value.typeId() == QMetaType::QPoint)
				return value.toPoint();
			const QVariantList pair = value.toList();
			return pair.size() == 2 ? QPoint(int(std::lround(pair[0].toDouble())), int(std::lround(pair[1].toDouble()))) : QPoint();
		}
	}

	void addWireCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("edit.moveWireVertex"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Moves one corner or end of a wire to a grid point; the wire stays orthogonal and attached wires follow.")),
					   { { QStringLiteral("wire"), Type::Id, true, QStringLiteral("wire id in the current block") },
						 { QStringLiteral("vertex"), Type::Number, true, QStringLiteral("0-based index of the point in the wire") },
						 { QStringLiteral("to"), Type::Point, true, QStringLiteral("[x, y]") } },
					   kEdit, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Move Wire Corner")), {}, {} },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [](CommandContext& context, const QVariantMap& args) {
						 const QString id = QStringLiteral("edit.moveWireVertex");
						 const Id wire = Id(args.value(QStringLiteral("wire")).toULongLong());
						 const int vertex = int(std::lround(args.value(QStringLiteral("vertex")).toDouble()));
						 const QPoint to = pointOf(args.value(QStringLiteral("to")));
						 CommandResult result;
						 Transaction transaction(context.project, id);
						 if (!moveWireVertex(transaction, context.block, wire, vertex, to))
						 {
							 Diagnostic refusal;
							 refusal.source = Diagnostic::Source::Edit;
							 refusal.code = QStringLiteral("edit.refused");
							 refusal.arguments = QStringList{ id };
							 result.ok = false;
							 result.diagnostics.push_back(transaction.refusal() ? *transaction.refusal() : refusal);
							 return result;
						 }
						 const Definition* block = transaction.project().definition(context.block);
						 const Wire* moved = block ? block->wire(wire) : nullptr;
						 const auto found = moved ? std::find(moved->points.begin(), moved->points.end(), to) : std::vector<QPoint>::const_iterator();
						 const int index = moved && found != moved->points.end() ? int(found - moved->points.begin()) : -1;
						 CommitResult commit = transaction.commit();
						 if (!commit.errors.empty())
						 {
							 result.ok = false;
							 result.diagnostics = std::move(commit.errors);
							 return result;
						 }
						 result.data = index;
						 result.changes = std::move(commit.changes);
						 result.project = std::move(commit.project);
						 return result;
					 });
	}
}
