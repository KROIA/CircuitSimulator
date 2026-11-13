// @file ViewDownCommand.cpp
// @brief view.down (T-094): the focused sheet view goes down one level (SheetView::openChild), default key PageDown.
#include "ui/SheetView.h"

namespace CircuitSimulator
{
	void addViewDownCommand(CommandRegistry& registry, std::function<SheetView*()> view)
	{
		CommandInfo info;
		info.id = QStringLiteral("view.down");
		info.description = QStringLiteral(QT_TRANSLATE_NOOP(
			"Commands", "Goes down one level: into the selected block instance, else back into the block the view last came up from."));
		info.flags = CommandFlag::EditMode | CommandFlag::SimulationMode;
		info.title = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Down One Level"));
		info.defaultShortcut = QKeySequence(Qt::Key_PageDown);
		registry.add(
			info, [view](const CommandContext&) { return view() && view()->canOpenChild(); },
			[view](CommandContext&, const QVariantMap&) {
				view()->openChild();
				return CommandResult();
			});
	}
}
