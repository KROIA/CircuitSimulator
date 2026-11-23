// @file MoveModeCommands.cpp
// @brief edit.moveSelection (M, T-137) and the interactive edit.paste and edit.duplicate (T-138): they start the
// select tool's move mode in the focused sheet view.
#include "file/Fragment.h"
#include "ui/SelectTool.h"
#include "ui/SheetView.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

namespace CircuitSimulator
{
	void addMoveModeCommands(ActionHub& hub, SelectTool& tool, std::function<SheetView*()> view)
	{
		CommandInfo move;
		move.id = QStringLiteral("edit.moveSelection");
		move.description = QStringLiteral(QT_TRANSLATE_NOOP(
			"Commands", "Moves the selection with the mouse until a click places it (one undo step); R rotates and Shift+M mirrors it meanwhile, Esc or a right click cancels."));
		move.flags = CommandFlag::EditMode;
		move.title = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Move with Mouse"));
		move.defaultShortcut = QKeySequence(Qt::Key_M);
		move.icon = QStringLiteral(":/icons/commands/edit.move.svg");
		hub.session().registry().add(
			move,
			[view](const CommandContext& context) {
				const SheetView* shown = view();
				return shown && shown->project() && !context.selection.empty();
			},
			[view, &tool](CommandContext&, const QVariantMap&) {
				SheetView* shown = view();
				shown->setTool(&tool);
				CommandResult result;
				result.data = tool.startMove(*shown);	// false: nothing of the selection on the shown sheet
				return result;
			});

		// The keys, the ribbon and the menu paste into move mode; the command itself (scripts, CLI) pastes at once.
		hub.setHandler(QStringLiteral("edit.paste"), [&hub, &tool, view](bool) {
			const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
			if (!mime || !mime->hasFormat(QString::fromLatin1(kFragmentMimeType)) || tool.floating())
				return;
			const QByteArray fragment = mime->data(QString::fromLatin1(kFragmentMimeType));
			SheetView* shown = view();
			if (shown && shown->project())
			{
				shown->setTool(&tool);
				if (tool.startPaste(*shown, fragment, hub.session().context().cursor, QStringLiteral("edit.paste")))
					return;
			}
			hub.run(QStringLiteral("edit.paste"), { { QStringLiteral("fragment"), QString::fromUtf8(fragment) } });	// reports why
		});
		// Duplicate: the copy starts at the mouse when it is over the view, else 2 grid right and down as edit.duplicate.
		hub.setHandler(QStringLiteral("edit.duplicate"), [&hub, &tool, view](bool) {
			if (tool.floating())
				return;
			const CommandContext& context = hub.session().context();
			SheetView* shown = view();
			const std::optional<QPoint> anchor = fragmentAnchor(makeFragment(context.project, context.block, context.selection));
			if (shown && shown->project() && anchor)
			{
				const QPoint at = shown->underMouse() ? shown->cursorGrid() : *anchor + QPoint(2, 2);
				shown->setTool(&tool);
				if (tool.startPaste(*shown, writeFragment(context.project, context.block, context.selection), at, QStringLiteral("edit.duplicate")))
					return;
			}
			hub.run(QStringLiteral("edit.duplicate"));	// reports why
		});
	}
}
