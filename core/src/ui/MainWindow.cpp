// @file MainWindow.cpp
// @brief MainWindow: window commands, panels, sheet tabs, ribbon on the action hub, session wiring, mode status and title.
#include "ui/MainWindow.h"
#include "ui/AboutDialog.h"
#include "ui/AppearanceEditor.h"
#include "ui/AppTheme.h"
#include "ui/AppSettingsStore.h"
#include "ui/BlockNameDialog.h"
#include "ui/BlockParametersDialog.h"
#include "ui/CentreArea.h"
#include "ui/CentreViews.h"
#include "ui/Clipboard.h"
#include "ui/CommandPalette.h"
#include "ui/FileWorkflow.h"
#include "ui/FindBar.h"
#include "ui/FocusNavigator.h"
#include "ui/ComponentBrowser.h"
#include "ui/ExportTools.h"
#include "ui/LibraryTools.h"
#include "ui/ProjectNavigator.h"
#include "ui/MessagesPanel.h"
#include "ui/MouseNavigation.h"
#include "ui/OutputTools.h"
#include "ui/PagesPanel.h"
#include "ui/PanelDocks.h"
#include "ui/PhasorPanel.h"
#include "ui/ScopePanel.h"
#include "ui/ScriptsPanel.h"
#include "ui/PropertiesPanel.h"
#include "ui/RecoveryDialog.h"
#include "ui/RenumberDialog.h"
#include "ui/SettingsDialogs.h"
#include "ui/SheetFormatBox.h"
#include "ui/SheetToolSet.h"
#include "ui/SheetView.h"
#include "ui/SimulationControls.h"
#include "ui/StatusBar.h"
#include "ui/SymbolEditors.h"
#include "ui/TestsPanel.h"
#include "ui/Translations.h"
#include "ui/UpdateNotice.h"
#include "file/ProjectFile.h"
#include "model/Binding.h"
#include "model/Keys.h"
#include "model/SheetFormat.h"
#include "RibbonWidget.h"
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QCursor>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QToolBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kMessageTimeout = 15000;	// ms a message stays in the status bar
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

	MainWindow::MainWindow(QWidget* parent)
		: QMainWindow(parent)
	{
		setObjectName("mainWindow");
		resize(1280, 800);

		m_session = new ProjectSession(this);
		m_session->setThreaded(true);
		AppSettingsStore& settings = AppSettingsStore::instance();
		m_session->setUndoLimit(settings.undoLimit());
		connect(&settings, &AppSettingsStore::undoLimitChanged, m_session, &ProjectSession::setUndoLimit);
		for (const Project& library : loadStandardLibraries())	// in browser order (T-198)
			m_session->addLibrary(library);

		// The find bar (T-087) sits above the sheet tabs.
		QWidget* centre = new QWidget(this);
		QVBoxLayout* centreLayout = new QVBoxLayout(centre);
		centreLayout->setContentsMargins(0, 0, 0, 0);
		centreLayout->setSpacing(0);
		m_findBar = new FindBar(*m_session, centre);
		m_findBar->setLocator([this](const QUuid& block, Id sheet, const InstancePath& path) { return showLocation(block, sheet, path); });
		connect(m_findBar, &FindBar::lockRefused, this, [this](const Diagnostic& diagnostic) { showLockRefusal(diagnostic); });
		connect(m_findBar, &FindBar::closed, this, [this]() { currentView()->setFocus(Qt::OtherFocusReason); });
		centreLayout->addWidget(m_findBar);
		// Sheet tabs (T-065, T-126): plain document tabs in groups, no dock widgets.
		CentreArea* centreArea = new CentreArea(centre);
		centreLayout->addWidget(centreArea, 1);
		setCentralWidget(centre);
		// The sheet views and editor tabs (T-226); the window follows them, from the first view on.
		m_centreViews = std::make_unique<CentreViews>(*m_session, *centreArea);
		connect(m_centreViews.get(), &CentreViews::currentViewChanged, this, &MainWindow::followCurrentView);
		connect(m_centreViews.get(), &CentreViews::activePageChanged, this, &MainWindow::followActivePage);
		connect(m_centreViews.get(), &CentreViews::viewAdded, this, &MainWindow::connectView);
		connect(m_centreViews.get(), &CentreViews::viewLocationMoved, this, [this]() {	// pushed into or out of a block (T-070)
			updateBlockTab();
			updateShownPage();	// T-157
			schedulePageNumbers();	// T-166
		});
		connect(m_centreViews.get(), &CentreViews::lockRefused, this, [this](const Diagnostic& diagnostic) { showLockRefusal(diagnostic); });	// T-085
		connect(m_centreViews.get(), &CentreViews::pageClosing, this, [this](QWidget* page) {
			if (page == m_reportView)
				m_reportView = nullptr;
		});
		connect(m_centreViews.get(), &CentreViews::resetting, this, [this]() {
			if (m_reportView)
				m_centreViews->closePage(m_reportView);	// T-157
		});
		m_centreViews->setCurrentView(m_centreViews->addView({}, 0, nullptr));	// follows the session until a project opens

		m_docks = std::make_unique<PanelDocks>(*this, *m_session);	// the library, properties and messages docks
		m_docks->messages().setView(currentView());
		m_docks->messages().setLocator([this](const QUuid& block, Id sheet, const InstancePath& path) { return showLocation(block, sheet, path); });
		addWindowCommands();
		m_hub = new ActionHub(*m_session, this);
		m_centreViews->setActionHub(m_hub);
		m_docks->propertiesPanel().setActionHub(m_hub);	// action keys clashing with command shortcuts
		// The command palette (T-207) floats over the centre area.
		m_palette = new CommandPalette(*m_hub, centre);
		m_palette->setLocator([this](const QUuid& block, Id sheet, const InstancePath& path) { return showLocation(block, sheet, path); });
		connect(m_palette, &CommandPalette::lockRefused, this, [this](const Diagnostic& diagnostic) { showLockRefusal(diagnostic); });
		connect(m_palette, &CommandPalette::closed, this, [this]() {
			if (!m_destroying)
				currentView()->setFocus(Qt::OtherFocusReason);
		});
		new MouseNavigation(*this, *m_hub);	// mouse buttons of view.back, view.forward, ... (T-094)
		m_files = new FileWorkflow(*this, *m_session, *m_hub);
		connect(m_files, &FileWorkflow::projectReplaced, this, [this]() { m_centreViews->refit(); });	// fits the new sheets
		connect(m_files, &FileWorkflow::failed, this, &MainWindow::showFailure);
		m_tools = std::make_unique<SheetToolSet>(*m_session, *m_hub);
		m_centreViews->setToolChooser([this]() -> SheetTool* { return &m_tools->modeTool(m_session->context().simulating()); });
		m_symbolEditors = new SymbolEditors(*this, *m_hub);	// T-118
		m_centreViews->setSymbolEditors(m_symbolEditors);
		m_files->setEditorPrompt([this]() { return m_symbolEditors->confirmCloseAll(); });	// T-144
		m_docks->addHubPanels(*m_hub);	// the component browser, Pages, Scope, Scripts, Tests and Phasors
		// Library files that fail to load (T-097): library.unreadable warnings in the Messages panel.
		const auto reportUnreadable = [this](const std::vector<Diagnostic>& diagnostics) {
			if (diagnostics.empty())
				return;
			CommandResult result;
			result.ok = false;
			result.diagnostics = diagnostics;
			m_docks->messages().addFailure(QString(), result);
		};
		ComponentBrowser* library = m_docks->componentBrowser();
		reportUnreadable(library->unreadable());	// the load while the browser was made
		connect(library, &ComponentBrowser::librariesUnreadable, this, reportUnreadable);
		m_docks->pagesPanel()->setOpener([this](int index) { return showDocumentPage(index); });
		connect(m_docks->pagesPanel(), &PagesPanel::refreshed, this, &MainWindow::followPages, Qt::QueuedConnection);
		// The Scope panel shows when a signal is added (scope.add, T-173).
		connect(m_docks->scopePanel(), &ScopePanel::signalAdded, this, [this]() { m_docks->showPanel(QStringLiteral("scope")); });
		TestsPanel* tests = m_docks->testsPanel();
		tests->setJumper([this](const Diagnostic& diagnostic) { return m_docks->messages().jumpTo(diagnostic); });
		tests->setReporter([this](const CommandResult& failures) { m_docks->messages().addFailure(QStringLiteral("test.run"), failures); });
		tests->setReplayer([this](const QString& path) { return m_simulation->replay(path); });
		ProjectNavigator* navigator = ProjectNavigator::addDock(*this, *m_docks->dock(QStringLiteral("library")));	// "dock.project", tabbed with the component browser (T-074)
		m_docks->adopt(QStringLiteral("project"), *qobject_cast<QDockWidget*>(navigator->parentWidget()));
		m_docks->addPanelCommand("project", QT_TRANSLATE_NOOP("Commands", "Project"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Project panel; without `visible` it toggles."));
		setUpActions();
		// test.runAll from the ribbon or the palette runs in the Tests panel, on its worker (T-206).
		m_hub->setHandler(QStringLiteral("test.runAll"), [this](bool) {
			m_docks->showPanel(QStringLiteral("tests"));
			m_docks->testsPanel()->runAll();
		});
		m_hub->setEnabledCondition(QStringLiteral("test.runAll"), [this]() { return !m_docks->testsPanel()->isBusy() && m_docks->testsPanel()->testCount() > 0; });
		connect(m_docks->testsPanel(), &TestsPanel::busyChanged, m_hub, [this]() { m_hub->refresh(); });
		createRibbon();
		m_focus = std::make_unique<FocusNavigator>(*this, [this]() { return panes(); }, [this]() -> QWidget* { return currentView(); });
		m_focus->setRibbon(m_ribbonBar, m_ribbon);
		setUpThemes();
		for (SheetView* view : m_centreViews->views())
			view->setTool(&m_tools->selectTool());

		m_status = new StatusBar(*m_session, *currentView(), this);
		setStatusBar(m_status);
		connect(&m_docks->messages(), &MessagesPanel::countsChanged, m_status, &StatusBar::setCounts);
		connect(m_status, &StatusBar::messagesRequested, this, [this]() { m_docks->showMessages(); });
		m_updates = new UpdateNotice(*this, *m_files);	// T-223: its notice in the status bar

		connect(m_session, &ProjectSession::modeChanged, this, [this]() { updateMode(); });
		connect(m_session, &ProjectSession::commandFinished, this, [this](const QString& id) {
			m_centreViews->followSession(id);	// before the mode: a replaced project has its views again
			updateMode();		// pause, open
		});
		connect(m_session, &ProjectSession::locationChanged, this,
				[this](const QUuid& block, Id sheet, const InstancePath& path) { showLocation(block, sheet, path); });
		connect(m_session, &ProjectSession::documentChanged, this, [this]() {
			m_centreViews->updateTabs();	// renamed blocks and sheets
			m_centreViews->closeAppearanceEditors(false);	// of deleted blocks
			updateBlockTab();
			schedulePageNumbers();	// T-166: also while the Pages panel is hidden (it rebuilds only when asked then)
		});
		connect(m_hub, &ActionHub::commandFailed, this, [this](const QString& id, const CommandResult& result) {
			QAction* failed = m_hub->action(id);
			showFailure(tr("%1 failed").arg(failed ? failed->text() : id), id, result);
			if (id == QLatin1String("sim.start"))
				m_docks->showMessages();	// compile errors keep the project in edit mode (D1)
		});
		updateMode();
		statusBar()->showMessage(tr("Open a project, or an example through File > Open Example."), kMessageTimeout);

		// Keyboard-only operation: Tab leaves the panels' item views (F6 and Tab move between panes).
		m_docks->leaveItemViewsOnTab();
		connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* now) {
			m_centreViews->followFocus(now);	// the focused view becomes current, a centre page active (T-143)
			m_focus->noteFocus(now);
			m_symbolEditors->focusChanged(now);	// the Symbol ribbon tab (T-118)
			m_focus->update();
		});
	}

	MainWindow::~MainWindow()
	{
		m_docks->shutDown();	// T-167: no dock title bar updates any more; the docks' signals disconnected
		m_destroying = true;	// T-166: the destruction may run queued calls (page numbers)
		if (PagesPanel* shownPages = m_docks->pagesPanel())
			disconnect(shownPages, nullptr, this, nullptr);
		disconnect(qApp, &QApplication::focusChanged, this, nullptr);
		// A panel field losing the focus while its dock is deleted may still commit an edit (documentChanged); the
		// window's views and tabs may be gone by then, so the window stops following the session here.
		disconnect(m_session, nullptr, this, nullptr);
		disconnect(m_session, nullptr, m_symbolEditors, nullptr);	// T-144: the session's undo stack still reports clean when it goes
		m_focus.reset();
		for (SheetView* view : m_centreViews->views())
			view->setTool(nullptr);	// the tools go before the views
		// The hub's conditions and the file workflow read the session, which as the first child is deleted first;
		// panels hidden while being deleted must not refresh it then. The component browser and the sheet format
		// dropdown read the hub.
		m_docks->deleteComponentBrowser();
		delete m_sheetFormat;
		m_sheetFormat = nullptr;
		delete m_files;
		m_files = nullptr;
		delete m_palette;	// reads the hub
		m_palette = nullptr;
		delete m_hub;
		m_hub = nullptr;
		m_centreViews->setActionHub(nullptr);
	}

	void MainWindow::addWindowCommands()
	{
		CommandRegistry& registry = m_session->registry();
		const unsigned anyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;

		registry.add({ QStringLiteral("view.fit"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Fits the sheet into the view.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Fit")),
					   QKeySequence(Qt::Key_F), iconPath("view.fit") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 currentView()->fit();
						 return success();
					 });
		registry.add({ QStringLiteral("view.zoomIn"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zooms in around the centre of the view.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zoom In")),
					   QKeySequence(QKeySequence::ZoomIn), iconPath("view.zoomIn") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 SheetView* view = currentView();
						 view->setZoom(view->zoom() * SheetView::kWheelFactor, QPointF(view->width(), view->height()) / 2);
						 return success();
					 });
		registry.add({ QStringLiteral("view.zoomOut"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zooms out around the centre of the view.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zoom Out")),
					   QKeySequence(QKeySequence::ZoomOut), iconPath("view.zoomOut") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 SheetView* view = currentView();
						 view->setZoom(view->zoom() / SheetView::kWheelFactor, QPointF(view->width(), view->height()) / 2);
						 return success();
					 });
		registry.add({ QStringLiteral("view.find"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the find bar: tags, notations, definition and sheet names in all blocks.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Find")), QKeySequence(Qt::CTRL | Qt::Key_F), iconPath("view.find") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_findBar->open();
						 return success();
					 });
		// Command palette (T-207).
		registry.add({ QStringLiteral("view.commandPalette"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the command palette: runs a command by its name; @ jumps to a device tag, + places a library part.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Command Palette")), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), iconPath("view.commandPalette") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_palette->open();
						 return success();
					 });
		CentreViews::addCommands(registry, [this]() { return m_centreViews.get(); });	// view.split, view.splitDown, view.closeTab, view.openInNewTab
		addPageCommands();	// T-157
		// The overlay switches of the sheet view (view.toggleFlow with key C, view.toggleLegend).
		addSheetViewCommands(registry, [this]() { return currentView(); });
		SymbolEditors::addCommands(registry, [this]() { return m_symbolEditors; });	// T-118

		// Keyboard-only operation (T-056): the focus from pane to pane; the selection by one grid step.
		FocusNavigator::addCommands(registry, [this]() { return m_focus.get(); });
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
						 [this, dx, dy](CommandContext& context, const QVariantMap&) {
							 QVariantList elements;
							 for (Id id : context.selection)
								 elements.append(qulonglong(id));
							 return m_session->registry().run(QStringLiteral("edit.move"), context, { { "elements", elements }, { "dx", dx }, { "dy", dy } });
						 });
		}

		// English source texts; the action hub translates titles and descriptions (context "Commands").
		struct Panel
		{
			const char* name;
			const char* title;
			const char* description;
		};
		const Panel panels[] = {
			{ "library", QT_TRANSLATE_NOOP("Commands", "Component Browser"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the component browser; without `visible` it toggles.") },
			{ "properties", QT_TRANSLATE_NOOP("Commands", "Properties"),
			  QT_TRANSLATE_NOOP("Commands", "Shows or hides the Properties panel; without `visible` it toggles.") },
			{ "messages", QT_TRANSLATE_NOOP("Commands", "Messages"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Messages panel; without `visible` it toggles.") }
		};
		for (const auto& [name, title, description] : panels)
			m_docks->addPanelCommand(name, title, description);

		SheetToolSet::addCommands(registry, [this]() { return m_tools.get(); }, [this]() { return currentView(); });	// tool.*, insert.part, T-113

		registry.add({ QStringLiteral("dialog.settings"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the application settings: general, appearance, language and shortcuts.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Settings")), {}, iconPath("dialog.settings") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_docks->scriptsPanel()->installMethods();	// I-058: installed on first use
						 SettingsDialog dialog(this, &m_docks->scriptsPanel()->engine());	// T-206: the Scripts page
						 dialog.setUpdates(m_updates);	// T-223: Check now
						 dialog.exec();
						 return success();
					 });
		registry.add({ QStringLiteral("dialog.projectSettings"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the project settings; OK runs project.setSettings (one undo step).")), {},
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Project Settings")), {}, iconPath("dialog.projectSettings") },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [this](CommandContext& context, const QVariantMap&) {
						 ProjectSettingsDialog dialog(context.project, this);
						 if (dialog.exec() != QDialog::Accepted || dialog.changes().isEmpty())
							 return success();
						 m_hub->run(QStringLiteral("project.setSettings"), dialog.changes());	// its own undo step; a failure is reported there
						 return success();
					 });

		registry.add({ QStringLiteral("view.searchParts"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Shows the component browser and focuses its filter field.")), {}, CommandFlag::EditMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Search Parts")), QKeySequence(Qt::Key_Slash), iconPath("view.searchParts") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_docks->componentBrowser()->focusSearch();
						 return success();
					 });

		BlockParametersDialog::addCommand(*m_session, this);	// T-078
		ProjectPropertiesDialog::addCommand(*m_session, this);	// T-114
		// Blocks (T-077): the appearance editor as a centre tab.
		registry.add({ QStringLiteral("dialog.blockAppearance"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the appearance editor of a block (default: the current one) as a tab: pins, size, title, description and image.")),
					   { { QStringLiteral("definition"), Type::Text, false, QStringLiteral("block definition id or English name; default: the current block") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Appearance")), {}, iconPath("dialog.blockAppearance") },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [this](CommandContext& context, const QVariantMap& args) {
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
						 openAppearanceEditor(definition->id());
						 return success();
					 });

		registry.add({ QStringLiteral("help.about"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Shows the version and the licences.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "About")), {},
					   iconPath("help.about") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 AboutDialog about(this);
						 about.exec();
						 return success();
					 });
	}

	void MainWindow::setUpBlockActions()
	{
		// "Block <n>": the lowest n no definition has as its English name (as block.fromSelection names a block).
		const auto freeBlockName = [this]() {
			const auto& all = m_session->context().project.definitions();
			for (int number = 1;; ++number)
			{
				const QString name = QStringLiteral("Block %1").arg(number);
				if (std::none_of(all.begin(), all.end(), [&name](const auto& entry) { return localized(entry.second.name, QStringLiteral("en")) == name; }))
					return name;
			}
		};
		// The name first; Esc or Cancel changes nothing.
		m_hub->setHandler(QStringLiteral("block.fromSelection"), [this, freeBlockName](bool) {
			const QString name = BlockNameDialog::ask(this, tr("Create Block from Selection"), freeBlockName());
			if (!name.isEmpty())
				m_hub->run(QStringLiteral("block.fromSelection"), { { "name", name } });
		});
		// A new block opens in the current view (it has no instance yet).
		m_hub->setHandler(QStringLiteral("block.new"), [this, freeBlockName](bool) {
			const QString name = BlockNameDialog::ask(this, tr("New Block"), freeBlockName());
			if (name.isEmpty())
				return;
			const CommandResult result = m_hub->run(QStringLiteral("block.new"), { { "name", name } });
			const Definition* block = result.ok ? m_session->context().project.definition(QUuid::fromString(result.data.toString())) : nullptr;
			if (block && !block->sheets().empty())
				showLocation(block->id(), block->sheets().front().id());
		});
		// A new sheet shows at once.
		m_hub->setHandler(QStringLiteral("sheet.add"), [this](bool) {
			const CommandResult result = m_hub->run(QStringLiteral("sheet.add"));
			if (!result.ok)
				return;
			const CommandContext& context = m_session->context();
			showLocation(context.block, Id(result.data.toULongLong()), context.instancePath);
		});
		m_hub->setEnabledCondition(QStringLiteral("dialog.blockAppearance"), [this]() { return m_ribbon && m_blockTab && m_ribbon->isTabVisible(m_blockTab); });
		// Lock (T-085): one toggle button for the shown block; checked while it is locked, unchecking runs block.unlock.
		m_hub->setEnabledCondition(QStringLiteral("block.lock"), [this]() { return m_ribbon && m_blockTab && m_ribbon->isTabVisible(m_blockTab); });
		m_hub->setCheckedState(QStringLiteral("block.lock"), [this]() {
			const SheetView* view = currentView();
			const Definition* block = view ? m_session->context().project.definition(view->block()) : nullptr;
			return block && block->locked;
		});
		m_hub->setHandler(QStringLiteral("block.lock"), [this](bool locked) {
			const SheetView* view = currentView();
			const QString block = (view ? view->block() : m_session->context().block).toString(QUuid::WithoutBraces);	// not the selected instance's (T-096)
			m_hub->run(locked ? QStringLiteral("block.lock") : QStringLiteral("block.unlock"), { { QStringLiteral("definition"), block } });
		});
	}

	void MainWindow::updateBlockTab()
	{
		const SheetView* view = currentView();
		if (!m_blockTab || !view || !m_hub)
			return;
		const Project* project = view->project();
		const Definition* block = project ? project->definition(view->block()) : nullptr;
		const bool visible = !m_session->context().simulating() && block && block->kind() == Definition::Kind::Block && block->id() != project->root;
		if (m_ribbon->isTabVisible(m_blockTab) != visible)
		{
			m_ribbon->setTabVisible(m_blockTab, visible);
			m_hub->refresh();
		}
	}

	void MainWindow::setUpActions()
	{
		const auto projectOpen = [this]() { return !m_session->context().project.root.isNull(); };
		const auto hasSelection = [this]() { return !m_session->context().selection.empty(); };
		const auto runner = [this]() { return m_session->context().runner.get(); };
		setUpClipboard(*m_hub);	// edit.copyImage, and copy, cut and paste on the system clipboard
		m_tools->installActions([this]() { return currentView(); });	// move mode (T-137, T-138), the tool conditions

		for (const char* id : { "edit.rotate", "edit.mirror", "edit.delete" })
			m_hub->setEnabledCondition(QString::fromLatin1(id), hasSelection);
		m_hub->setEnabledCondition(QStringLiteral("sim.start"), projectOpen);
		m_centreViews->installActions(*m_hub);	// view.openInNewTab: one block instance selected (T-145)
		m_hub->setEnabledCondition(QStringLiteral("erc.run"), projectOpen);
		setUpBlockActions();
		m_hub->setHandler(QStringLiteral("erc.run"), [this](bool) { check(); });
		// Pause is a toggle; only a threaded run can run on (sim.notThreaded).
		m_hub->setEnabledCondition(QStringLiteral("sim.pause"), [runner]() { return runner() && runner()->threaded(); });
		m_hub->setCheckedState(QStringLiteral("sim.pause"), [runner]() { return runner() && runner()->threaded() && !runner()->running(); });
		m_hub->setHandler(QStringLiteral("sim.pause"), [this](bool paused) { m_hub->run(QStringLiteral("sim.pause"), { { "paused", paused } }); });
		m_hub->setEnabledCondition(QStringLiteral("sim.step"), [runner]() { return runner() && !runner()->running(); });
		// Snapshots (T-183): taken and restored while paused; Restore opens the list of the run's snapshots, oldest first.
		m_hub->setEnabledCondition(QStringLiteral("sim.snapshot"), [runner]() { return runner() && !runner()->running(); });
		m_hub->setEnabledCondition(QStringLiteral("sim.restore"), [runner]() { return runner() && !runner()->running(); });
		QMenu* snapshotMenu = new QMenu(this);
		snapshotMenu->setObjectName(QStringLiteral("menu.sim.restore"));
		if (QAction* restore = m_hub->action(QStringLiteral("sim.restore")))
			restore->setMenu(snapshotMenu);
		m_hub->setHandler(QStringLiteral("sim.restore"), [snapshotMenu](bool) { snapshotMenu->popup(QCursor::pos()); });
		connect(m_session, &ProjectSession::commandFinished, snapshotMenu, [this, snapshotMenu, runner]() {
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
				connect(entry, &QAction::triggered, this, [this, name = list[k].name]() { m_hub->run(QStringLiteral("sim.restore"), { { "name", name } }); });
				snapshotMenu->addAction(entry);
			}
		});
		m_simulation = new SimulationControls(*m_hub, this);	// speed (sim.start, sim.speed), Save Recording
		m_docks->installActions(*m_hub);	// view.panel.*
		// The overlay switches are checkable and follow the view.
		m_hub->setCheckedState(QStringLiteral("view.toggleFlow"), [this]() { return currentView()->flowVisible(); });
		m_hub->setCheckedState(QStringLiteral("view.toggleLegend"), [this]() { return currentView()->legendEnabled(); });
		for (const QString id : { QStringLiteral("view.toggleFlow"), QStringLiteral("view.toggleLegend") })
			m_hub->setHandler(id, [this, id](bool on) { m_hub->run(id, { { "on", on } }); });

		// Output (T-120): file.print (Ctrl+P), dialog.export and dialog.exportReports; registered before the shortcuts.
		new PrintTools(*m_hub, this);
		ExportDialog::install(*m_hub, this);
		ReportExportDialog::install(*m_hub, this);

		// Shortcuts work while the ribbon tab of a button is hidden or another one is current.
		addActions(m_hub->actions());
		// Home and End (T-157) only where they cannot mean anything else: sheet views, the report view, the Pages panel.
		for (const char* id : { "view.firstPage", "view.lastPage" })
			if (QAction* action = m_hub->action(QString::fromLatin1(id)))
			{
				removeAction(action);
				action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
				m_docks->pagesPanel()->addAction(action);
				for (SheetView* view : m_centreViews->views())
					view->addAction(action);
			}
		m_docks->componentBrowser()->setPartActions(m_tools->createPartActions(*this));	// after the hub actions
	}

	void MainWindow::createRibbon()
	{
		using namespace RibbonWidget;
		QToolBar* bar = new QToolBar(tr("Ribbon"), this);
		bar->setObjectName("ribbon");
		bar->setMovable(false);
		bar->setFloatable(false);
		bar->toggleViewAction()->setVisible(false);	// no "hide the ribbon" in the toolbar context menu
		addToolBar(Qt::TopToolBarArea, bar);
		m_ribbonBar = bar;
		m_ribbon = new Ribbon(bar);	// tab colours: setUpThemes() (BUG-4)

		// 06 section 2, with the groups that have commands so far.
		RibbonTab* file = addTab(QStringLiteral("file"), tr("File"));
		RibbonButtonGroup* project = new RibbonButtonGroup(tr("Project"), file);
		addButtons(project, { "file.new", "file.open" });
		RibbonButton* recent = new RibbonButton(m_files->recentAction(), project);
		recent->setObjectName(QStringLiteral("ribbon.") + m_files->recentAction()->objectName());
		recent->setPopupMode(QToolButton::InstantPopup);
		// Open Example (T-146): the examples of the data folder, else the built-in ones (FileWorkflow).
		RibbonButton* example = new RibbonButton(m_files->exampleAction(), project);
		example->setObjectName(QStringLiteral("ribbon.") + m_files->exampleAction()->objectName());
		example->setPopupMode(QToolButton::InstantPopup);
		addButtons(project, { "file.save", "file.saveAs", "file.close" });
		// Output (06 section 2; T-110, T-120): Print, the Export and Export Reports dialogs, and the quick exports with
		// only a save prompt.
		new ExportTools(*m_hub, this);
		addButtons(new RibbonButtonGroup(tr("Output"), file),
				   { "file.print", "dialog.export", "dialog.exportReports", "file.exportPdf", "file.exportSvg", "file.exportPng" });
		addButtons(new RibbonButtonGroup(tr("Settings"), file), { "dialog.projectProperties", "dialog.projectSettings", "dialog.settings" });
		addButtons(new RibbonButtonGroup(tr("Help"), file), { "help.about" });

		m_homeTab = addTab(QStringLiteral("home"), tr("Home"));
		addButtons(new RibbonButtonGroup(tr("Clipboard"), m_homeTab), { "edit.paste", "edit.cut", "edit.copy", "edit.duplicate", "edit.copyImage", "edit.delete" });
		addButtons(new RibbonButtonGroup(tr("History"), m_homeTab), { "edit.undo", "edit.redo" });
		addButtons(new RibbonButtonGroup(tr("Selection"), m_homeTab), { "edit.selectAll" });	// T-194
		addButtons(new RibbonButtonGroup(tr("Tools"), m_homeTab), { "tool.select", "tool.wire", "tool.bind" });
		addButtons(new RibbonButtonGroup(tr("Arrange"), m_homeTab), { "edit.rotate", "edit.mirror" });
		addButtons(new RibbonButtonGroup(tr("Find"), m_homeTab), { "view.find", "view.commandPalette" });

		// The parts are in the component browser (T-127); the Insert tab keeps the recently used ones and the Port parts.
		m_insertTab = addTab(QStringLiteral("insert"), tr("Insert"));
		RibbonButtonGroup* recentParts = new RibbonButtonGroup(tr("Recently used"), m_insertTab);
		for (QAction* action : m_docks->componentBrowser()->recentActions())	// hidden while unused
		{
			RibbonButton* button = new RibbonButton(action, recentParts);
			button->setObjectName(QStringLiteral("ribbon.") + action->objectName());
			button->setVisible(action->isVisible());
			connect(action, &QAction::changed, button, [button, action]() { button->setVisible(action->isVisible()); });
		}
		// The Port parts go to the group "Block": in, out, bidirectional (T-077).
		std::vector<std::pair<int, QAction*>> ports;
		const Project* library = m_session->context().libraries.empty() ? nullptr : &m_session->context().libraries.front();
		for (const PlaceTool::PartAction& part : m_tools->partActions())
		{
			const Definition* definition = library ? library->definition(QUuid::fromString(part.action->objectName().mid(int(qstrlen("tool.place."))))) : nullptr;
			if (!definition || definition->behaviour != Keys::kPort)
				continue;
			const ParameterDecl* direction = definition->parameter(Keys::kDirection);
			const QString* value = direction ? std::get_if<QString>(&direction->defaultValue) : nullptr;
			ports.emplace_back(!value ? 3 : *value == Keys::kIn ? 0 : *value == Keys::kOut ? 1 : 2, part.action);
		}
		std::stable_sort(ports.begin(), ports.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		if (m_hub->action(QStringLiteral("dialog.newPart")))	// T-119's New Part dialog, where the window has it
			addButtons(new RibbonButtonGroup(tr("Part"), m_insertTab), { "dialog.newPart" });
		RibbonButtonGroup* blocks = new RibbonButtonGroup(tr("Block"), m_insertTab);
		addButtons(blocks, { "block.new" });
		for (const auto& port : ports)
			(new RibbonButton(port.second, blocks))->setObjectName(QStringLiteral("ribbon.") + port.second->objectName());
		RibbonButtonGroup* sheetGroup = new RibbonButtonGroup(tr("Sheet"), m_insertTab);
		addButtons(sheetGroup, { "sheet.add" });
		m_sheetFormat = new SheetFormatBox(*m_hub, sheetGroup);	// T-128: the current sheet's format
		if (QHBoxLayout* buttons = sheetGroup->findChild<QHBoxLayout*>(QStringLiteral("horizontalLayout")))
			buttons->addWidget(m_sheetFormat);
		addButtons(new RibbonButtonGroup(tr("Labels"), m_insertTab), InsertTools::kLabelCommands);	// T-113
		addButtons(new RibbonButtonGroup(tr("Drawing"), m_insertTab), InsertTools::kDrawingCommands);
		addButtons(new RibbonButtonGroup(tr("Bus"), m_insertTab), { "bus.types" });	// T-097: Project panel, Bus types

		RibbonTab* view = addTab(QStringLiteral("view"), tr("View"));
		addButtons(new RibbonButtonGroup(tr("Zoom"), view), { "view.fit", "view.fitPage", "view.zoomIn", "view.zoomOut" });
		addButtons(new RibbonButtonGroup(tr("Show"), view), { "view.toggleFlow", "view.toggleLegend" });
		addButtons(new RibbonButtonGroup(tr("Window"), view), { "view.split", "view.splitDown", "view.closeTab" });
		addButtons(new RibbonButtonGroup(tr("Pages"), view), { "view.previousPage", "view.nextPage" });	// T-157
		addButtons(new RibbonButtonGroup(tr("Panels"), view), { "view.panel.library", "view.panel.project", "view.panel.pages", "view.panel.properties", "view.panel.messages", "view.panel.scope", "view.panel.phasor" });

		m_simulationTab = addTab(QStringLiteral("simulation"), tr("Simulation"));
		RibbonButtonGroup* run = new RibbonButtonGroup(tr("Run"), m_simulationTab);
		addButtons(run, { "sim.start", "sim.stop", "sim.pause", "sim.step", "sim.speed", "dialog.runUntil", "sim.pauseWhen" });	// T-182
		// Looked up in the group: the tabs are not children of m_ribbon yet, so the speed button kept the split mode before.
		for (const char* menu : { "ribbon.sim.speed", "ribbon.sim.pauseWhen" })
			if (QToolButton* button = run->findChild<QToolButton*>(QString::fromLatin1(menu)))
				button->setPopupMode(QToolButton::InstantPopup);
		addButtons(new RibbonButtonGroup(tr("Recording"), m_simulationTab), { "sim.saveRecording", "sim.replay", "dialog.saveTestScript" });	// T-204
		// T-183: take a snapshot (named after the time), restore one from the list.
		RibbonButtonGroup* snapshots = new RibbonButtonGroup(tr("Snapshots"), m_simulationTab);
		addButtons(snapshots, { "sim.snapshot", "sim.restore" });
		if (QToolButton* button = snapshots->findChild<QToolButton*>(QStringLiteral("ribbon.sim.restore")))
			button->setPopupMode(QToolButton::InstantPopup);
		// T-173: the Scope panel's switch (as in View > Panels, so named apart) with Clear and Export.
		RibbonButtonGroup* scope = new RibbonButtonGroup(tr("Scope"), m_simulationTab);
		if (QAction* action = m_hub->action(QStringLiteral("view.panel.scope")))
			(new RibbonButton(action, scope))->setObjectName(QStringLiteral("ribbon.simulation.view.panel.scope"));
		addButtons(scope, { "scope.clear", "scope.export" });
		// T-177: the Phasors panel's switch (named apart from View > Panels) and its export.
		RibbonButtonGroup* measuring = new RibbonButtonGroup(tr("Measuring"), m_simulationTab);
		if (QAction* action = m_hub->action(QStringLiteral("view.panel.phasor")))
			(new RibbonButton(action, measuring))->setObjectName(QStringLiteral("ribbon.simulation.view.panel.phasor"));
		addButtons(measuring, { "phasor.export" });
		addButtons(new RibbonButtonGroup(tr("Check"), m_simulationTab), { "erc.run" });
		// The same overlay switches as in the View tab; the object names keep the tab apart.
		RibbonButtonGroup* overlays = new RibbonButtonGroup(tr("Overlays"), m_simulationTab);
		for (const char* id : { "view.toggleFlow", "view.toggleLegend" })
			if (QAction* action = m_hub->action(QString::fromLatin1(id)))
				(new RibbonButton(action, overlays))->setObjectName(QStringLiteral("ribbon.simulation.") + QString::fromLatin1(id));

		// Tools (T-083): Library group: open (a second process), export, update (LibraryTools: the dialog first, T-084).
		RibbonTab* tools = addTab(QStringLiteral("tools"), tr("Tools"));
		RibbonButtonGroup* libraryGroup = new RibbonButtonGroup(tr("Library"), tools);
		new LibraryTools(*m_hub, this);
		addButtons(libraryGroup, { "library.open", "library.export", "library.update" });
		RenumberDialog::install(*m_hub, this, tools);	// T-117: Devices group, Renumber (dialog.renumber)
		// Automation (T-206): the Scripts and Tests panels and Run All Tests (test.runAll, in the Tests panel).
		RibbonButtonGroup* automation = new RibbonButtonGroup(tr("Automation"), tools);
		addButtons(automation, { "view.panel.scripts", "view.panel.tests", "test.runAll" });

		// Block (T-077): only while a block below the root is shown (updateBlockTab): Appearance, Parameters (T-078) and
		// the Lock toggle (T-085).
		m_blockTab = addTab(QStringLiteral("block"), tr("Block"));
		RibbonButtonGroup* block = new RibbonButtonGroup(tr("Block"), m_blockTab);
		addButtons(block, { "dialog.blockAppearance", "dialog.blockParameters", "block.lock" });
		m_ribbon->setTabVisible(m_blockTab, false);
		updateBlockTab();

		// Symbol (T-118): only while a symbol editor has the focus (SymbolEditors).
		RibbonTab* symbol = addTab(QStringLiteral("symbol"), tr("Symbol"));
		addButtons(new RibbonButtonGroup(tr("Tools"), symbol), SymbolEditors::kToolCommands);
		addButtons(new RibbonButtonGroup(tr("Arrange"), symbol), SymbolEditors::kArrangeCommands);
		m_symbolEditors->setRibbonTab(m_ribbon, symbol, m_ribbonBar);
	}

	void MainWindow::setUpThemes()
	{
		using namespace RibbonWidget;
		m_theme = new AppTheme(this);
		addThemeCommands(m_session->registry(), *m_theme);
		if (RibbonTab* view = findChild<RibbonTab*>(QStringLiteral("ribbon.tab.view")))
		{
			RibbonButtonGroup* group = new RibbonButtonGroup(tr("Theme"), view);
			for (QAction* action : createThemeActions(*m_hub, *m_theme, this))
				(new RibbonButton(action, group))->setObjectName(QStringLiteral("ribbon.") + action->objectName());
		}

		// RibbonWidget paints unselected tabs white and hovered ones light blue, so with a dark palette their
		// (white) titles vanish; the selected tab and the borders keep the palette of the ribbon's creation (BUG-4).
		// Until the library takes the colours from the palette: the window colour, the palette's highlight when
		// hovered, its mid colour for the borders; set again on every theme switch.
		QWidget* tabs = m_ribbon->getTabWidget();
		const QString libraryStyle = tabs->styleSheet();
		const auto apply = [this, tabs, libraryStyle](Theme::Kind kind)
		{
			m_centreViews->setTheme(kind);	// the sheet views and the appearance editors
			m_focus->setColour(Theme::get(kind).sel);
			if (ComponentBrowser* browser = m_docks->componentBrowser())
				browser->setTheme(kind);	// part thumbnails in the new theme
			m_symbolEditors->setTheme(kind);
			m_docks->scopePanel()->setTheme(kind);
			m_docks->phasorPanel()->setTheme(kind);
			m_tools->setTheme(kind);	// the part icons
			const QPalette colours = AppTheme::palette(kind);
			tabs->setStyleSheet(libraryStyle
				// T-214: the tab widget's own background too; the library gives it a white Window colour, which a
				// style sheet rule replaces (a palette set next to the style sheet does not survive its repolish).
				+ QStringLiteral("QTabWidget { background-color: %1; }"
								 " QTabWidget::pane { border-top: 1px solid %3; }"
								 " QTabBar::tab { color: %4; }"
								 " QTabBar::tab:!selected { background-color: %1; border-bottom: 1px solid %3; }"
								 " QTabBar::tab:!selected:hover { background-color: %2; color: %5; }"
								 " QTabBar::tab:selected, QTabBar::tab:selected:hover { background-color: %1; border-top: 1px solid %3;"
								 " border-right: 1px solid %3; border-left: 1px solid %3; border-bottom: 1px solid %1; color: %4; }")
					  .arg(colours.color(QPalette::Window).name(), colours.color(QPalette::Highlight).name(), colours.color(QPalette::Mid).name(),
						   colours.color(QPalette::WindowText).name(), colours.color(QPalette::HighlightedText).name()));
		};
		connect(m_theme, &AppTheme::changed, this, apply);
		apply(m_theme->kind());
	}

	RibbonWidget::RibbonTab* MainWindow::addTab(const QString& name, const QString& title)
	{
		RibbonWidget::RibbonTab* tab = new RibbonWidget::RibbonTab(title, QString(), m_ribbon);
		tab->setObjectName(QStringLiteral("ribbon.tab.") + name);
		return tab;
	}

	void MainWindow::addButtons(RibbonWidget::RibbonButtonGroup* group, const QStringList& ids)
	{
		for (const QString& id : ids)
			if (QAction* action = m_hub->action(id))
				(new RibbonWidget::RibbonButton(action, group))->setObjectName(QStringLiteral("ribbon.") + id);
	}

	void MainWindow::restoreLayout()
	{
		m_docks->restoreLayout();
		m_centreViews->setTabsPersistent(m_docks->layoutRestored());	// the open tabs per project from now on
	}

	void MainWindow::showEvent(QShowEvent* event)
	{
		QMainWindow::showEvent(event);
		m_docks->windowShown();
	}

	void MainWindow::closeEvent(QCloseEvent* event)
	{
		QMainWindow::closeEvent(event);
		if (event->isAccepted() && m_docks->layoutRestored())
		{
			m_docks->saveLayout();
			m_centreViews->saveTabs();
		}
	}

	std::vector<QWidget*> MainWindow::panes() const
	{
		return { m_ribbonBar, m_docks->dock(QStringLiteral("library")), m_docks->dock(QStringLiteral("project")), m_docks->dock(QStringLiteral("pages")), currentView(),
				 m_docks->dock(QStringLiteral("properties")), m_docks->dock(QStringLiteral("phasor")), m_docks->dock(QStringLiteral("messages")),
				 m_docks->dock(QStringLiteral("scope")), m_docks->dock(QStringLiteral("scripts")), m_docks->dock(QStringLiteral("tests")) };
	}

	QWidget* MainWindow::focusedPane() const
	{
		return m_focus ? m_focus->focusedPane() : nullptr;
	}

	bool MainWindow::focusNextPrevChild(bool next)
	{
		if (m_focus && m_focus->moveInOrder(next))
			return true;
		return QMainWindow::focusNextPrevChild(next);
	}

	void MainWindow::placeDropped(const QString& definition, const QPoint& grid)
	{
		// One edit.place, one undo step; the part becomes the selection as with the place tool.
		const CommandResult result = m_hub->run(QStringLiteral("edit.place"), { { "definition", definition }, { "x", grid.x() }, { "y", grid.y() }, { "rotation", 0 } });
		if (result.ok)
			m_session->setSelection({ Id(result.data.toULongLong()) });
	}

	bool MainWindow::openProject(const QString& path)
	{
		return m_files->open(path);
	}

	bool MainWindow::offerRecovery()
	{
		std::vector<AutosaveEntry> entries = Autosave::leftovers();
		if (entries.empty())
			return false;
		RecoveryDialog dialog(std::move(entries), this);
		if (dialog.exec() != QDialog::Accepted || !dialog.chosen())
			return false;
		return m_files->restore(*dialog.chosen());
	}

	void MainWindow::check()
	{
		const CommandResult result = m_hub->run(QStringLiteral("erc.run"), { { QStringLiteral("scope"), QStringLiteral("project") } });
		if (!result.ok)
			return;
		m_docks->messages().setCheckResults(result.diagnostics, m_session->context().project.root);	// the whole project, from its root (T-108)
		if (result.diagnostics.empty())
			statusBar()->showMessage(tr("Check: no problems found."), kMessageTimeout);
		else
		{
			statusBar()->showMessage(tr("Check: %n problem(s).", nullptr, int(result.diagnostics.size())), kMessageTimeout);
			m_docks->showMessages();
		}
	}

	void MainWindow::updateMode()
	{
		const CommandContext& context = m_session->context();
		const bool simulating = context.simulating();

		m_tools->followMode(m_centreViews->views(), currentView(), simulating);	// every view operates while simulating
		m_files->exampleAction()->setEnabled(m_session->isEnabled(QStringLiteral("file.open")));
		m_ribbon->setTabVisible(m_homeTab, !simulating);
		m_ribbon->setTabVisible(m_insertTab, !simulating);
		if (simulating)
			m_ribbon->setCurrentTab(m_simulationTab);
		updateBlockTab();
	}

	void MainWindow::showFailure(const QString& what, const QString& command, const CommandResult& result)
	{
		m_docks->messages().addFailure(command, result);
		const QString first = result.diagnostics.empty() ? QString() : MessagesPanel::messageText(result.diagnostics.front());
		statusBar()->showMessage(first.isEmpty() ? what : what + QStringLiteral(": ") + first, kMessageTimeout);
	}

	void MainWindow::showLockRefusal(const Diagnostic& diagnostic)
	{
		CommandResult result;
		result.ok = false;
		result.diagnostics.push_back(diagnostic);
		const QString id = QStringLiteral("view.open");
		QAction* open = m_hub ? m_hub->action(id) : nullptr;
		showFailure(tr("%1 failed").arg(open ? open->text() : id), id, result);
	}

	void MainWindow::setActivePage(QWidget* page)
	{
		m_centreViews->setActivePage(page);
	}

	void MainWindow::followActivePage(QWidget* page)
	{
		updateShownPage();	// T-157
		if (!m_docks || !m_symbolEditors)
			return;	// still building the window
		// A symbol editor shows its pages while it is open; any other page (and a closing editor) the PropertiesPanel.
		SymbolEditor* editor = qobject_cast<SymbolEditor*>(page);
		m_docks->showPropertiesPage(editor && m_symbolEditors->editor(editor->definition()) == editor ? editor->panel() : nullptr);
	}

	PropertiesPanel& MainWindow::propertiesPanel()
	{
		return m_docks->propertiesPanel();
	}

	MessagesPanel& MainWindow::messages()
	{
		return m_docks->messages();
	}

	ComponentBrowser& MainWindow::componentBrowser()
	{
		return *m_docks->componentBrowser();
	}

	ProjectNavigator& MainWindow::projectNavigator()
	{
		return *m_docks->projectNavigator();
	}

	PagesPanel& MainWindow::pagesPanel()
	{
		return *m_docks->pagesPanel();
	}

	ScopePanel& MainWindow::scopePanel()
	{
		return *m_docks->scopePanel();
	}

	ScriptsPanel& MainWindow::scriptsPanel()
	{
		return *m_docks->scriptsPanel();
	}

	TestsPanel& MainWindow::testsPanel()
	{
		return *m_docks->testsPanel();
	}

	PhasorPanel& MainWindow::phasorPanel()
	{
		return *m_docks->phasorPanel();
	}

	PagesPanel* MainWindow::pages() const
	{
		return m_docks ? m_docks->pagesPanel() : nullptr;
	}

	QWidget* MainWindow::propertiesContent() const
	{
		return m_docks ? m_docks->propertiesContent() : nullptr;
	}

	SheetView* MainWindow::currentView() const
	{
		return m_centreViews ? m_centreViews->currentView() : nullptr;
	}

	void MainWindow::connectView(SheetView* view)
	{
		connect(view, &SheetView::definitionDropped, this, [this, view](const QString& definition, const QPoint& grid) {
			m_centreViews->setCurrentView(view);
			placeDropped(definition, grid);
		});
		connect(view, &SheetView::elementActivated, this, [this, view]() {
			m_centreViews->setCurrentView(view);
			m_docks->showProperties();
		});
		schedulePageNumbers();
		if (m_hub)	// Home and End (T-157)
			for (const char* id : { "view.firstPage", "view.lastPage" })
				if (QAction* action = m_hub->action(QString::fromLatin1(id)))
					view->addAction(action);
		connect(view, &SheetView::openRefused, this, [this](const Diagnostic& diagnostic) { showLockRefusal(diagnostic); });	// T-085
		connect(view, &SheetView::hoveredBlockChanged, this, [this, view]() {	// view.down follows the mouse (I-013)
			if (view == currentView() && m_hub)
				m_hub->refresh();
		});
		connect(view, &SheetView::statusHintChanged, this, [this, view]() {
			if (view == currentView() && m_status)
				m_status->setBindMode(m_tools->isBindTool(view->tool()));
		});
	}

	void MainWindow::followCurrentView(SheetView* view)
	{
		if (m_status)
		{
			m_status->setView(*view);
			m_status->setBindMode(m_tools->isBindTool(view->tool()));
		}
		if (m_docks)
			m_docks->messages().setView(view);
		setActivePage(view);
		if (m_hub)
			m_hub->refresh();
		if (m_sheetFormat)
			m_sheetFormat->refresh();
		updateBlockTab();
		if (m_focus)
			m_focus->update();
	}

	void MainWindow::activateView(SheetView& view)
	{
		m_centreViews->activateView(view);
	}

	SheetView* MainWindow::showLocation(const QUuid& block, Id sheet, const InstancePath& path)
	{
		return m_centreViews->showLocation(block, sheet, path);
	}

	SheetView* MainWindow::viewShowing(const SheetView* except, const QUuid& block, Id sheet, const InstancePath& path, bool anySheet) const
	{
		return m_centreViews->viewShowing(except, block, sheet, path, anySheet);
	}

	void MainWindow::addCentreTab(QWidget* widget, const QString& title)
	{
		m_centreViews->addCentreTab(widget, title);
	}

	AppearanceEditor* MainWindow::appearanceEditor(const QUuid& definition) const
	{
		return m_centreViews->appearanceEditor(definition);
	}

	AppearanceEditor* MainWindow::openAppearanceEditor(const QUuid& definition)
	{
		return m_centreViews->openAppearanceEditor(definition);
	}

	void MainWindow::addPageCommands()
	{
		// English source texts; the action hub translates titles and descriptions (context "Commands").
		struct PageCommand
		{
			const char* id;
			const char* title;
			const char* description;
			QKeySequence key;
			int step;
		};
		const PageCommand commands[] = {
			{ "view.previousPage", QT_TRANSLATE_NOOP("Commands", "Previous Page"),
			  QT_TRANSLATE_NOOP("Commands", "Shows the page before the shown one in the document: a sheet, or a page of the BOM or wire list."),
			  QKeySequence(Qt::CTRL | Qt::Key_PageUp), -1 },
			{ "view.nextPage", QT_TRANSLATE_NOOP("Commands", "Next Page"),
			  QT_TRANSLATE_NOOP("Commands", "Shows the page after the shown one in the document: a sheet, or a page of the BOM or wire list."),
			  QKeySequence(Qt::CTRL | Qt::Key_PageDown), 1 },
			{ "view.firstPage", QT_TRANSLATE_NOOP("Commands", "First Page"), QT_TRANSLATE_NOOP("Commands", "Shows the first page of the document."),
			  QKeySequence(Qt::Key_Home), -2 },
			{ "view.lastPage", QT_TRANSLATE_NOOP("Commands", "Last Page"), QT_TRANSLATE_NOOP("Commands", "Shows the last page of the document."),
			  QKeySequence(Qt::Key_End), 2 },
		};
		for (const PageCommand& command : commands)
		{
			const int step = command.step;
			m_session->registry().add({ QString::fromLatin1(command.id), QString::fromLatin1(command.description), {}, CommandFlag::EditMode | CommandFlag::SimulationMode,
										QString::fromLatin1(command.title), command.key, iconPath(command.id) },
									  [this, step](const CommandContext&) { return pageTarget(step) >= 0; },
									  [this, step](CommandContext&, const QVariantMap&) {
										  const int target = pageTarget(step);
										  if (target >= 0)
											  showDocumentPage(target);
										  return success();
									  });
		}
	}

	ReportPageView* MainWindow::reportView() const
	{
		return m_reportView;
	}

	int MainWindow::pageTarget(int step)
	{
		const int count = pages() ? pages()->pageCount() : 0;
		if (count == 0)
			return -1;
		const int current = pages()->currentIndex();
		int target = 0;
		if (step == -2)
			target = 0;
		else if (step == 2)
			target = count - 1;
		else if (current < 0)
			target = step > 0 ? 0 : count - 1;	// no page shown: Next starts at the first, Previous at the last
		else
			target = current + step;
		return target < 0 || target >= count || target == current ? -1 : target;
	}

	bool MainWindow::showDocumentPage(int index)
	{
		if (!pages() || index < 0 || index >= pages()->pageCount())
			return false;
		const int count = pages()->pageCount();
		const DocumentPage page = pages()->pages()[std::size_t(index)];
		// A row chosen in the Pages panel keeps the focus there, so the keyboard can walk on.
		QPointer<QWidget> focus = QApplication::focusWidget();
		const bool keepFocus = focus && pages()->isAncestorOf(focus);
		if (page.report)
		{
			if (!m_reportView)
			{
				m_reportView = new ReportPageView(*m_session, &m_centreViews->centre());
				m_reportView->addActions({ m_hub->action(QStringLiteral("view.firstPage")), m_hub->action(QStringLiteral("view.lastPage")) });
				connect(m_reportView, &ReportPageView::pageStep, this, [this](int step) {
					const int target = pageTarget(step);
					if (target >= 0)
						showDocumentPage(target);
				});
				addCentreTab(m_reportView, pages()->title(index));
			}
			m_reportView->setPage(page, index + 1, count);
			m_centreViews->centre().setTitle(m_reportView, pages()->title(index));
			m_centreViews->centre().showPage(m_reportView);
			setActivePage(m_reportView);
			m_reportView->setFocus(Qt::OtherFocusReason);
		}
		else
		{
			// The view that shows the sheet already, else the current sheet view moves there (one history step).
			SheetView* view = viewShowing(nullptr, page.block, page.sheet, {}, false);
			if (!view)
			{
				view = currentView();
				view->setLocation(page.block, page.sheet, true);
				m_session->setLocation(page.block, page.sheet, view->instancePath());	// the current view's location
				m_centreViews->updateTabs();
			}
			activateView(*view);
		}
		updateShownPage();
		if (keepFocus && focus)
			focus->setFocus(Qt::OtherFocusReason);
		return true;
	}

	void MainWindow::updateShownPage()
	{
		if (!pages())
			return;
		PagesPanel::Shown shown;
		if (m_reportView && m_centreViews->activePage() == m_reportView)
		{
			shown.report = m_reportView->reportName();
			shown.reportPage = m_reportView->page().reportPage;
		}
		else if (SheetView* view = qobject_cast<SheetView*>(m_centreViews->activePage()))
		{
			shown.block = view->block();
			shown.sheet = view->sheet();
		}
		pages()->setShown(shown);
	}

	void MainWindow::followPages()
	{
		// The report view shows its page as rebuilt (renamed sheets, another page count); a page that went closes it.
		if (m_reportView)
		{
			PagesPanel::Shown shown;
			shown.report = m_reportView->reportName();
			shown.reportPage = m_reportView->page().reportPage;
			const int index = pages()->indexOf(shown);
			if (index < 0)
				m_centreViews->closePage(m_reportView);
			else
			{
				m_reportView->setPage(pages()->pages()[std::size_t(index)], index + 1, pages()->pageCount());
				m_centreViews->centre().setTitle(m_reportView, pages()->title(index));
			}
		}
		updateShownPage();
		updatePageNumbers();
	}

	bool MainWindow::event(QEvent* event)
	{
		if (event->type() == QEvent::LayoutRequest && m_docks)
			m_docks->scheduleTitleBars();	// docks tabbed, untabbed or moved
		return QMainWindow::event(event);
	}

	bool MainWindow::dockTitleBarHidden(const QDockWidget& dock)
	{
		return PanelDocks::titleBarHidden(dock);
	}

	void MainWindow::updateDockTitleBars()
	{
		if (m_docks)
			m_docks->updateTitleBars();
	}

	void MainWindow::schedulePageNumbers()
	{
		if (m_pageNumbersPending || m_destroying)
			return;
		m_pageNumbersPending = true;
		QTimer::singleShot(0, this, [this]() {
			m_pageNumbersPending = false;
			updatePageNumbers();
		});
	}

	void MainWindow::updatePageNumbers()
	{
		if (!pages() || !m_session || m_destroying)
			return;
		const Project& project = m_session->context().project;
		for (SheetView* view : m_centreViews->views())
		{
			int number = 0;
			int count = 0;
			// Only a sheet with paper shows a title block; the others do not make the pages rebuild.
			if (project.definition(view->block()) && sheetLayout(project, view->block(), view->sheet()).hasPaper())
			{
				PagesPanel::Shown shown;
				shown.block = view->block();
				shown.sheet = view->sheet();
				const int index = pages()->indexOf(shown);
				if (index >= 0)
				{
					number = index + 1;
					count = pages()->pageCount();
				}
			}
			view->setDocumentPage(number, count);
		}
	}
}
