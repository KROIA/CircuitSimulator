// @file WireCommands.cpp
// @brief edit.moveWireVertex (T-093) and edit.selectConnection (T-129).
#include "WireCommands.h"
#include "edit/Operations.h"
#include "model/Wires.h"
#include <QKeySequence>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <set>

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

		CommandResult refused(const QString& code, const QStringList& arguments)
		{
			Diagnostic refusal;
			refusal.source = Diagnostic::Source::Edit;
			refusal.code = code;
			refusal.arguments = arguments;
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(refusal);
			return result;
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

		registry.add({ QStringLiteral("edit.selectConnection"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Selects the whole net of a wire on its sheet: every wire segment of it.")),
					   { { QStringLiteral("wire"), Type::Id, false, QStringLiteral("wire id in the current block; default: the first wire of the selection") },
						 { QStringLiteral("connection"), Type::Bool, false,
						   QStringLiteral("true (the double click): the segments up to junctions, pins and labels first, again the whole net; default false") } },
					   CommandFlag::EditMode | CommandFlag::SimulationMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Select Net")),
					   QKeySequence(Qt::Key_U), {} },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [](CommandContext& context, const QVariantMap& args) {
						 const Definition* block = context.project.definition(context.block);
						 Id wire = 0;
						 if (args.contains(QStringLiteral("wire")))
							 wire = Id(args.value(QStringLiteral("wire")).toULongLong());
						 else if (block)
						 {
							 const auto first = std::find_if(context.selection.begin(), context.selection.end(), [block](Id id) { return block->wire(id) != nullptr; });
							 if (first == context.selection.end())
								 return refused(QStringLiteral("edit.noElements"), {});
							 wire = *first;
						 }
						 if (!block || wire == 0 || !block->wire(wire))
							 return refused(QStringLiteral("edit.unknownElement"), { QString::number(wire) });

						 // U (I-037): the whole net at once. The double click (connection: true) takes the connection
						 // first; again while the selection is still what the last call selected: the whole net. So is a
						 // selection that already is the connection (I-034: a segment between a pin and a junction is its
						 // own connection, so the first call would change nothing).
						 std::vector<Id> selected = context.selection;
						 std::sort(selected.begin(), selected.end());
						 const bool selectedHere = std::binary_search(selected.begin(), selected.end(), wire);
						 bool again = !args.value(QStringLiteral("connection")).toBool()
									  || (context.connectionRun.block == context.block && context.connectionRun.wires == selected && selectedHere);
						 std::vector<Id> ids;
						 if (!again)
						 {
							 ids = connectedSegments(context.project, *block, wire);
							 std::vector<Id> connection = ids;
							 std::sort(connection.begin(), connection.end());
							 again = selectedHere && connection == selected;
						 }
						 if (again)
							 ids = sheetNetWires(context.project, *block, wire);
						 context.connectionRun = { context.block, ids };
						 context.selection = ids;
						 QVariantList data;
						 for (Id id : ids)
							 data.append(qulonglong(id));
						 CommandResult result;
						 result.data = data;
						 return result;
					 });
	}
}
