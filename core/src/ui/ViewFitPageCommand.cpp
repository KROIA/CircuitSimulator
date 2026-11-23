// @file ViewFitPageCommand.cpp
// @brief view.fitPage (T-104): the focused sheet view zooms to the paper of its sheet (SheetView::fitRect), enabled
// while the shown sheet has a format.
#include "model/SheetFormat.h"
#include "ui/SheetView.h"

namespace CircuitSimulator
{
	namespace
	{
		// The paper of the sheet `view` shows in grid units; empty without a view or on a `none` sheet.
		QRectF paperOf(const SheetView* view)
		{
			if (!view || !view->project())
				return QRectF();
			return sheetLayout(*view->project(), view->block(), view->sheet()).paper;
		}
	}

	void addViewFitPageCommand(CommandRegistry& registry, std::function<SheetView*()> view)
	{
		CommandInfo info;
		info.id = QStringLiteral("view.fitPage");
		info.description = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Fits the paper of the current sheet into the view: frame, zones and title block."));
		info.flags = CommandFlag::EditMode | CommandFlag::SimulationMode;
		info.title = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Fit Page"));
		info.defaultShortcut = QKeySequence(Qt::SHIFT | Qt::Key_F);	// F fits the content (T-113)
		info.icon = QStringLiteral(":/icons/commands/view.fitPage.svg");
		registry.add(
			info, [view](const CommandContext&) { return !paperOf(view()).isEmpty(); },
			[view](CommandContext&, const QVariantMap&) {
				view()->fitRect(paperOf(view()));
				return CommandResult();
			});
	}
}
