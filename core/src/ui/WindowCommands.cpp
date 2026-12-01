// @file WindowCommands.cpp
// @brief WindowCommands: the main window's own commands, its block and simulation actions and the output tools.
#include "ui/WindowCommands.h"
#include "commands/ProjectSession.h"
#include "model/Definition.h"
#include "simulation/SimulationRunner.h"
#include "ui/AboutDialog.h"
#include "ui/ActionHub.h"
#include "ui/BlockNameDialog.h"
#include "ui/BlockParametersDialog.h"
#include "ui/Clipboard.h"
#include "ui/CommandPalette.h"
#include "ui/ComponentBrowser.h"
#include "ui/FindBar.h"
#include "ui/MainWindow.h"
#include "ui/OutputTools.h"
#include "ui/ScriptsPanel.h"
#include "ui/SettingsDialogs.h"
#include "ui/SheetView.h"
#include <QAction>
#include <QCursor>
#include <QMenu>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

		QString iconPath(const char* id)
		{
			return QStringLiteral(":/icons/commands/") + QString::fromLatin1(id) + QStringLiteral(".svg");
		}

		CommandResult success()
		{
			return CommandResult();
		}
	}

	WindowCommands::WindowCommands(MainWindow& window, ProjectSession& session)
		: m_window(window)
		, m_session(session)
	{
	}

	WindowCommands::~WindowCommands() = default;

	void WindowCommands::addCommands()
	{
		MainWindow* window = &m_window;
		ProjectSession* session = &m_session;
		CommandRegistry& registry = m_session.registry();
		const unsigned anyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;

		registry.add({ QStringLiteral("view.fit"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Fits the sheet into the view.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Fit")),
					   QKeySequence(Qt::Key_F), iconPath("view.fit") },
					 {}, [window](CommandContext&, const QVariantMap&) {
						 window->currentView()->fit();
						 return success();
					 });
		registry.add({ QStringLiteral("view.zoomIn"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zooms in around the centre of the view.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zoom In")),
					   QKeySequence(QKeySequence::ZoomIn), iconPath("view.zoomIn") },
					 {}, [window](CommandContext&, const QVariantMap&) {
						 SheetView* view = window->currentView();
						 view->setZoom(view->zoom() * SheetView::kWheelFactor, QPointF(view->width(), view->height()) / 2);
						 return success();
					 });
		registry.add({ QStringLiteral("view.zoomOut"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zooms out around the centre of the view.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zoom Out")),
					   QKeySequence(QKeySequence::ZoomOut), iconPath("view.zoomOut") },
					 {}, [window](CommandContext&, const QVariantMap&) {
						 SheetView* view = window->currentView();
						 view->setZoom(view->zoom() / SheetView::kWheelFactor, QPointF(view->width(), view->height()) / 2);
						 return success();
					 });
		registry.add({ QStringLiteral("view.find"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the find bar: tags, notations, definition and sheet names in all blocks.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Find")), QKeySequence(Qt::CTRL | Qt::Key_F), iconPath("view.find") },
					 {}, [window](CommandContext&, const QVariantMap&) {
						 window->findBar().open();
						 return success();
					 });
		// Command palette (T-207).
		registry.add({ QStringLiteral("view.commandPalette"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the command palette: runs a command by its name; @ jumps to a device tag, + places a library part.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Command Palette")), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), iconPath("view.commandPalette") },
					 {}, [window](CommandContext&, const QVariantMap&) {
						 window->commandPalette().open();
						 return success();
					 });
		// The overlay switches of the sheet view (view.toggleFlow with key C, view.toggleLegend).
		addSheetViewCommands(registry, [window]() { return window->currentView(); });

		// Keyboard-only operation (T-056): the selection by one grid step.
		const struct
		{
			const char* id;
			const char* description;
			const char* title;
			Qt::Key key;
			int dx;
			int dy;
		} nudges[] = {
			{ "edit.nudgeLeft", QT_TRANSLATE_NOOP("Commands", "Moves the selection one grid step to the left."), QT_TRANSLATE_NOOP("Commands", "Move Left"),
			  Qt::Key_Left, -1, 0 },
			{ "edit.nudgeRight", QT_TRANSLATE_NOOP("Commands", "Moves the selection one grid step to the right."), QT_TRANSLATE_NOOP("Commands", "Move Right"),
			  Qt::Key_Right, 1, 0 },
			{ "edit.nudgeUp", QT_TRANSLATE_NOOP("Commands", "Moves the selection one grid step up."), QT_TRANSLATE_NOOP("Commands", "Move Up"), Qt::Key_Up, 0, -1 },
			{ "edit.nudgeDown", QT_TRANSLATE_NOOP("Commands", "Moves the selection one grid step down."), QT_TRANSLATE_NOOP("Commands", "Move Down"), Qt::Key_Down,
			  0, 1 },
		};
		for (const auto& nudge : nudges)
		{
			const int dx = nudge.dx;
			const int dy = nudge.dy;
			// English source texts, marked for translation above (QT_TRANSLATE_NOOP "Commands").
			registry.add({ QString::fromLatin1(nudge.id), QString::fromLatin1(nudge.description), {}, CommandFlag::EditMode, QString::fromLatin1(nudge.title),
						   QKeySequence(Qt::CTRL | nudge.key), iconPath("edit.move") },
						 [](const CommandContext& context) { return !context.selection.empty(); },
						 [session, dx, dy](CommandContext& context, const QVariantMap&) {
							 QVariantList elements;
							 for (Id id : context.selection)
								 elements.append(qulonglong(id));
							 return session->registry().run(QStringLiteral("edit.move"), context, { { "elements", elements }, { "dx", dx }, { "dy", dy } });
						 });
		}

		registry.add({ QStringLiteral("dialog.settings"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the application settings: general, appearance, language and shortcuts.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Settings")), {}, iconPath("dialog.settings") },
					 {}, [window](CommandContext&, const QVariantMap&) {
						 window->scriptsPanel().installMethods();	// I-058: installed on first use
						 SettingsDialog dialog(window, &window->scriptsPanel().engine());	// T-206: the Scripts page
						 dialog.setUpdates(&window->updates());	// T-223: Check now
						 dialog.exec();
						 return success();
					 });
		registry.add({ QStringLiteral("dialog.projectSettings"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the project settings; OK runs project.setSettings (one undo step).")), {},
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Project Settings")), {}, iconPath("dialog.projectSettings") },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [window](CommandContext& context, const QVariantMap&) {
						 ProjectSettingsDialog dialog(context.project, window);
						 if (dialog.exec() != QDialog::Accepted || dialog.changes().isEmpty())
							 return success();
						 window->actionHub().run(QStringLiteral("project.setSettings"), dialog.changes());	// its own undo step; a failure is reported there
						 return success();
					 });

		registry.add({ QStringLiteral("view.searchParts"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Shows the component browser and focuses its filter field.")), {}, CommandFlag::EditMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Search Parts")), QKeySequence(Qt::Key_Slash), iconPath("view.searchParts") },
					 {}, [window](CommandContext&, const QVariantMap&) {
						 window->componentBrowser().focusSearch();
						 return success();
					 });

		BlockParametersDialog::addCommand(m_session, window);	// T-078
		ProjectPropertiesDialog::addCommand(m_session, window);	// T-114
		// Blocks (T-077): the appearance editor as a centre tab.
		registry.add({ QStringLiteral("dialog.blockAppearance"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the appearance editor of a block (default: the current one) as a tab: pins, size, title, description and image.")),
					   { { QStringLiteral("definition"), Type::Text, false, QStringLiteral("block definition id or English name; default: the current block") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Appearance")), {}, iconPath("dialog.blockAppearance") },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [window](CommandContext& context, const QVariantMap& args) {
						 const QString text = args.value(QStringLiteral("definition")).toString();
						 const Definition* definition = args.contains(QStringLiteral("definition")) ? context.project.definition(QUuid::fromString(text))
																									: context.project.definition(context.block);
						 if (!definition)
							 for (const auto& entry : context.project.definitions())
								 if (localized(entry.second.name, QStringLiteral("en")) == text)
									 definition = &entry.second;
						 const QString shown = definition ? definition->id().toString(QUuid::WithoutBraces) : text;
						 CommandResult refused;
						 refused.ok = false;
						 if (!definition)
							 refused.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.unknownDefinition"), { shown }, {}, Diagnostic::Source::Command });
						 else if (definition->kind() != Definition::Kind::Block)
							 refused.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.notBlock"), { shown }, {}, Diagnostic::Source::Command });
						 else if (definition->id() == context.project.root)
							 refused.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.rootDefinition"), { shown }, {}, Diagnostic::Source::Command });
						 if (!refused.diagnostics.empty())
							 return refused;
						 window->openAppearanceEditor(definition->id());
						 return success();
					 });

		registry.add({ QStringLiteral("help.about"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Shows the version and the licences.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "About")), {},
					   iconPath("help.about") },
					 {}, [window](CommandContext&, const QVariantMap&) {
						 AboutDialog about(window);
						 about.exec();
						 return success();
					 });
	}

	void WindowCommands::installClipboard(ActionHub& hub)
	{
		setUpClipboard(hub);
	}

	void WindowCommands::installEditActions(ActionHub& hub, std::function<bool()> blockTabVisible, std::function<void()> check)
	{
		MainWindow* window = &m_window;
		ProjectSession* session = &m_session;
		const auto projectOpen = [session]() { return !session->context().project.root.isNull(); };
		const auto hasSelection = [session]() { return !session->context().selection.empty(); };
		const auto runner = [session]() { return session->context().runner.get(); };

		for (const char* id : { "edit.rotate", "edit.mirror", "edit.delete" })
			hub.setEnabledCondition(QString::fromLatin1(id), hasSelection);
		hub.setEnabledCondition(QStringLiteral("sim.start"), projectOpen);
		hub.setEnabledCondition(QStringLiteral("erc.run"), projectOpen);
		installBlockActions(hub, blockTabVisible);
		hub.setHandler(QStringLiteral("erc.run"), [check](bool) { check(); });
		// Pause is a toggle; only a threaded run can run on (sim.notThreaded).
		hub.setEnabledCondition(QStringLiteral("sim.pause"), [runner]() { return runner() && runner()->threaded(); });
		hub.setCheckedState(QStringLiteral("sim.pause"), [runner]() { return runner() && runner()->threaded() && !runner()->running(); });
		hub.setHandler(QStringLiteral("sim.pause"), [window](bool paused) { window->actionHub().run(QStringLiteral("sim.pause"), { { "paused", paused } }); });
		hub.setEnabledCondition(QStringLiteral("sim.step"), [runner]() { return runner() && !runner()->running(); });
		// Snapshots (T-183): taken and restored while paused; Restore opens the list of the run's snapshots, oldest first.
		hub.setEnabledCondition(QStringLiteral("sim.snapshot"), [runner]() { return runner() && !runner()->running(); });
		hub.setEnabledCondition(QStringLiteral("sim.restore"), [runner]() { return runner() && !runner()->running(); });
		QMenu* snapshotMenu = new QMenu(window);
		snapshotMenu->setObjectName(QStringLiteral("menu.sim.restore"));
		if (QAction* restore = hub.action(QStringLiteral("sim.restore")))
			restore->setMenu(snapshotMenu);
		hub.setHandler(QStringLiteral("sim.restore"), [snapshotMenu](bool) { snapshotMenu->popup(QCursor::pos()); });
		connect(session, &ProjectSession::commandFinished, snapshotMenu, [window, snapshotMenu, runner]() {
			// Removed with deleteLater: the rebuild runs inside the slot of one of these actions.
			for (QAction* old : snapshotMenu->actions())
			{
				snapshotMenu->removeAction(old);
				old->deleteLater();
			}
			const std::vector<SimulationRunner::SnapshotInfo> list = runner() ? runner()->snapshots() : std::vector<SimulationRunner::SnapshotInfo>();
			for (std::size_t k = 0; k < list.size(); ++k)
			{
				QAction* entry = new QAction(list[k].name, snapshotMenu);
				entry->setObjectName(QStringLiteral("sim.restore.%1").arg(k));
				entry->setToolTip(tr("Goes back to the state at %1 s").arg(list[k].time, 0, 'f', 3));
				connect(entry, &QAction::triggered, window, [window, name = list[k].name]() { window->actionHub().run(QStringLiteral("sim.restore"), { { "name", name } }); });
				snapshotMenu->addAction(entry);
			}
		});
	}

	void WindowCommands::installBlockActions(ActionHub& hub, const std::function<bool()>& blockTabVisible)
	{
		MainWindow* window = &m_window;
		ProjectSession* session = &m_session;
		// "Block <n>": the lowest n no definition has as its English name (as block.fromSelection names a block).
		const auto freeBlockName = [session]() {
			const auto& all = session->context().project.definitions();
			for (int number = 1;; ++number)
			{
				const QString name = QStringLiteral("Block %1").arg(number);
				if (std::none_of(all.begin(), all.end(), [&name](const auto& entry) { return localized(entry.second.name, QStringLiteral("en")) == name; }))
					return name;
			}
		};
		// The name first; Esc or Cancel changes nothing.
		hub.setHandler(QStringLiteral("block.fromSelection"), [window, freeBlockName](bool) {
			const QString name = BlockNameDialog::ask(window, tr("Create Block from Selection"), freeBlockName());
			if (!name.isEmpty())
				window->actionHub().run(QStringLiteral("block.fromSelection"), { { "name", name } });
		});
		// A new block opens in the current view (it has no instance yet).
		hub.setHandler(QStringLiteral("block.new"), [window, session, freeBlockName](bool) {
			const QString name = BlockNameDialog::ask(window, tr("New Block"), freeBlockName());
			if (name.isEmpty())
				return;
			const CommandResult result = window->actionHub().run(QStringLiteral("block.new"), { { "name", name } });
			const Definition* block = result.ok ? session->context().project.definition(QUuid::fromString(result.data.toString())) : nullptr;
			if (block && !block->sheets().empty())
				window->showLocation(block->id(), block->sheets().front().id());
		});
		// A new sheet shows at once.
		hub.setHandler(QStringLiteral("sheet.add"), [window, session](bool) {
			const CommandResult result = window->actionHub().run(QStringLiteral("sheet.add"));
			if (!result.ok)
				return;
			const CommandContext& context = session->context();
			window->showLocation(context.block, Id(result.data.toULongLong()), context.instancePath);
		});
		hub.setEnabledCondition(QStringLiteral("dialog.blockAppearance"), blockTabVisible);
		// Lock (T-085): one toggle button for the shown block; checked while it is locked, unchecking runs block.unlock.
		hub.setEnabledCondition(QStringLiteral("block.lock"), blockTabVisible);
		hub.setCheckedState(QStringLiteral("block.lock"), [window, session]() {
			const SheetView* view = window->currentView();
			const Definition* block = view ? session->context().project.definition(view->block()) : nullptr;
			return block && block->locked;
		});
		hub.setHandler(QStringLiteral("block.lock"), [window, session](bool locked) {
			const SheetView* view = window->currentView();
			const QString block = (view ? view->block() : session->context().block).toString(QUuid::WithoutBraces);	// not the selected instance's (T-096)
			window->actionHub().run(locked ? QStringLiteral("block.lock") : QStringLiteral("block.unlock"), { { QStringLiteral("definition"), block } });
		});
	}

	void WindowCommands::installViewActions(ActionHub& hub)
	{
		MainWindow* window = &m_window;
		// The overlay switches are checkable and follow the view.
		hub.setCheckedState(QStringLiteral("view.toggleFlow"), [window]() { return window->currentView()->flowVisible(); });
		hub.setCheckedState(QStringLiteral("view.toggleLegend"), [window]() { return window->currentView()->legendEnabled(); });
		for (const QString id : { QStringLiteral("view.toggleFlow"), QStringLiteral("view.toggleLegend") })
			hub.setHandler(id, [window, id](bool on) { window->actionHub().run(id, { { "on", on } }); });

		// Output (T-120): file.print (Ctrl+P), dialog.export and dialog.exportReports; registered before the shortcuts.
		new PrintTools(hub, window);
		ExportDialog::install(hub, window);
		ReportExportDialog::install(hub, window);
	}
}
