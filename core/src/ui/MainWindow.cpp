// @file MainWindow.cpp
// @brief MainWindow: window commands, panels, sheet tabs, ribbon on the action hub, session wiring, mode status and title.
#include "ui/MainWindow.h"
#include "ui/AppearanceEditor.h"
#include "ui/AppTheme.h"
#include "ui/AppSettingsStore.h"
#include "ui/CentreArea.h"
#include "ui/CentreViews.h"
#include "ui/CommandPalette.h"
#include "ui/FileWorkflow.h"
#include "ui/FindBar.h"
#include "ui/FocusNavigator.h"
#include "ui/ComponentBrowser.h"
#include "ui/ExportTools.h"
#include "ui/LibraryTools.h"
#include "ui/MainRibbon.h"
#include "ui/ProjectNavigator.h"
#include "ui/MessagesPanel.h"
#include "ui/MouseNavigation.h"
#include "ui/PageNavigator.h"
#include "ui/PagesPanel.h"
#include "ui/PanelDocks.h"
#include "ui/PhasorPanel.h"
#include "ui/ScopePanel.h"
#include "ui/ScriptsPanel.h"
#include "ui/PropertiesPanel.h"
#include "ui/RecoveryDialog.h"
#include "ui/RenumberDialog.h"
#include "ui/SheetFormatBox.h"
#include "ui/SheetToolSet.h"
#include "ui/SheetView.h"
#include "ui/SimulationControls.h"
#include "ui/StatusBar.h"
#include "ui/SymbolEditors.h"
#include "ui/TestsPanel.h"
#include "ui/Translations.h"
#include "ui/UpdateNotice.h"
#include "ui/WindowCommands.h"
#include "file/ProjectFile.h"
#include "model/Binding.h"
#include "model/Keys.h"
#include "model/SheetFormat.h"
#include "RibbonWidget.h"
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QLabel>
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
		m_pageNavigator = std::make_unique<PageNavigator>(*m_session, *m_centreViews);	// the report view, Home and End, the page numbers (T-157, T-166)
		connect(m_centreViews.get(), &CentreViews::currentViewChanged, this, &MainWindow::followCurrentView);
		connect(m_centreViews.get(), &CentreViews::activePageChanged, this, &MainWindow::followActivePage);
		connect(m_centreViews.get(), &CentreViews::viewAdded, this, &MainWindow::connectView);
		connect(m_centreViews.get(), &CentreViews::viewLocationMoved, this, [this]() {	// pushed into or out of a block (T-070)
			updateBlockTab();
			m_pageNavigator->updateShownPage();	// T-157
			m_pageNavigator->schedulePageNumbers();	// T-166
		});
		connect(m_centreViews.get(), &CentreViews::lockRefused, this, [this](const Diagnostic& diagnostic) { showLockRefusal(diagnostic); });	// T-085
		m_centreViews->setCurrentView(m_centreViews->addView({}, 0, nullptr));	// follows the session until a project opens

		m_docks = std::make_unique<PanelDocks>(*this, *m_session);	// the library, properties and messages docks
		m_docks->messages().setView(currentView());
		m_docks->messages().setLocator([this](const QUuid& block, Id sheet, const InstancePath& path) { return showLocation(block, sheet, path); });
		m_commands = std::make_unique<WindowCommands>(*this, *m_session);	// the window's own commands and actions (T-226)
		addWindowCommands();
		m_hub = new ActionHub(*m_session, this);
		m_centreViews->setActionHub(m_hub);
		m_pageNavigator->setActionHub(m_hub);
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
		m_pageNavigator->setPagesPanel(m_docks->pagesPanel());	// its opener; its rebuilds followed queued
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
		m_mainRibbon = std::make_unique<MainRibbon>(*this, *m_session, *m_hub, [this]() -> const SheetView* { return currentView(); });
		m_mainRibbon->build(*m_files, *m_docks->componentBrowser(), *m_tools, *m_symbolEditors);
		m_focus = std::make_unique<FocusNavigator>(*this, [this]() { return panes(); }, [this]() -> QWidget* { return currentView(); });
		m_focus->setRibbon(m_mainRibbon->bar(), m_mainRibbon->ribbon());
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
			m_pageNavigator->schedulePageNumbers();	// T-166: also while the Pages panel is hidden (it rebuilds only when asked then)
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
		m_pageNavigator->shutDown();	// T-166: no page numbers any more; the Pages panel disconnected
		m_destroying = true;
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
		m_mainRibbon->deleteSheetFormat();	// reads the hub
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
		m_commands->addCommands();	// view.fit, the zoom, find, the palette, the nudges, the dialogs (T-226)
		CentreViews::addCommands(registry, [this]() { return m_centreViews.get(); });	// view.split, view.splitDown, view.closeTab, view.openInNewTab
		PageNavigator::addCommands(registry, [this]() { return m_pageNavigator.get(); });	// T-157: view.previousPage, view.nextPage, view.firstPage, view.lastPage
		SymbolEditors::addCommands(registry, [this]() { return m_symbolEditors; });	// T-118

		// Keyboard-only operation (T-056): the focus from pane to pane.
		FocusNavigator::addCommands(registry, [this]() { return m_focus.get(); });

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
	}

	void MainWindow::updateBlockTab()
	{
		if (m_mainRibbon && m_hub)	// no hub: closing
			m_mainRibbon->updateBlockTab();
	}

	void MainWindow::setUpActions()
	{
		m_commands->installClipboard(*m_hub);	// edit.copyImage, and copy, cut and paste on the system clipboard
		m_tools->installActions([this]() { return currentView(); });	// move mode (T-137, T-138), the tool conditions
		m_centreViews->installActions(*m_hub);	// view.openInNewTab: one block instance selected (T-145)
		m_commands->installEditActions(
			*m_hub, [this]() { return m_mainRibbon && m_mainRibbon->blockTabVisible(); }, [this]() { check(); });	// the selection, blocks, pause, step, snapshots
		m_simulation = new SimulationControls(*m_hub, this);	// speed (sim.start, sim.speed), Save Recording
		m_docks->installActions(*m_hub);	// view.panel.*
		m_commands->installViewActions(*m_hub);	// the overlay switches; print and export, before the shortcuts

		// Shortcuts work while the ribbon tab of a button is hidden or another one is current.
		addActions(m_hub->actions());
		// Home and End (T-157) only where they cannot mean anything else: sheet views, the report view, the Pages panel.
		m_pageNavigator->installHomeEnd(*this);
		m_docks->componentBrowser()->setPartActions(m_tools->createPartActions(*this));	// after the hub actions
	}

	void MainWindow::setUpThemes()
	{
		m_theme = new AppTheme(this);
		addThemeCommands(m_session->registry(), *m_theme);
		m_mainRibbon->addThemeGroup(*m_theme);	// the last group of the View tab
		const auto apply = [this](Theme::Kind kind)
		{
			m_centreViews->setTheme(kind);	// the sheet views and the appearance editors
			m_focus->setColour(Theme::get(kind).sel);
			if (ComponentBrowser* browser = m_docks->componentBrowser())
				browser->setTheme(kind);	// part thumbnails in the new theme
			m_symbolEditors->setTheme(kind);
			m_docks->scopePanel()->setTheme(kind);
			m_docks->phasorPanel()->setTheme(kind);
			m_tools->setTheme(kind);	// the part icons
			m_mainRibbon->setTheme(kind);	// the tab colours (BUG-4)
		};
		connect(m_theme, &AppTheme::changed, this, apply);
		apply(m_theme->kind());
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
		return { m_mainRibbon ? m_mainRibbon->bar() : nullptr, m_docks->dock(QStringLiteral("library")), m_docks->dock(QStringLiteral("project")), m_docks->dock(QStringLiteral("pages")), currentView(),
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
		m_mainRibbon->setSimulating(simulating);	// Home and Insert hidden, Simulation current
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
		m_pageNavigator->updateShownPage();	// T-157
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
		if (SheetFormatBox* format = m_mainRibbon ? m_mainRibbon->sheetFormat() : nullptr)
			format->refresh();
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

	ReportPageView* MainWindow::reportView() const
	{
		return m_pageNavigator->reportView();
	}

	bool MainWindow::showDocumentPage(int index)
	{
		return m_pageNavigator->showDocumentPage(index);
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
}
