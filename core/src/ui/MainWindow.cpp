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
#include "ui/Clipboard.h"
#include "ui/CommandPalette.h"
#include "ui/FileWorkflow.h"
#include "ui/FindBar.h"
#include "ui/ComponentBrowser.h"
#include "ui/ExportTools.h"
#include "ui/LibraryTools.h"
#include "ui/ProjectNavigator.h"
#include "ui/MessagesPanel.h"
#include "ui/MouseNavigation.h"
#include "ui/OutputTools.h"
#include "ui/PagesPanel.h"
#include "ui/PhasorPanel.h"
#include "ui/ScopePanel.h"
#include "ui/ScriptsPanel.h"
#include "ui/PropertiesPanel.h"
#include "ui/RecoveryDialog.h"
#include "ui/RenumberDialog.h"
#include "ui/SettingsDialogs.h"
#include "ui/SheetFormatBox.h"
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
		// The standard libraries of the session: its first libraries (the window adds them before any user library).
		std::vector<const Project*> standardLibraries(const ProjectSession& session)
		{
			const std::vector<Project>& libraries = session.context().libraries;
			const std::size_t count = std::size_t(standardLibraryPaths().size());
			std::vector<const Project*> standard;
			for (std::size_t k = 0; k < libraries.size() && k < count; ++k)
				standard.push_back(&libraries[k]);
			return standard;
		}

		using Type = ArgumentInfo::Type;

		QString iconPath(const char* id)
		{
			return QStringLiteral(":/icons/commands/") + QString::fromLatin1(id) + QStringLiteral(".svg");
		}

		CommandResult success()
		{
			return CommandResult();
		}

		constexpr int kFocusFrameWidth = 2;	// pixels
		constexpr int kDockTitleRetryMs = 100;	// a dock title bar update waits for the mouse buttons' release (T-167)

		// The widgets of `pane` that Tab stops at, in the window's focus chain order.
		QList<QWidget*> focusables(QWidget* pane)
		{
			QList<QWidget*> found;
			QWidget* widget = pane;
			do
			{
				if ((widget == pane || pane->isAncestorOf(widget)) && widget->isVisible() && widget->isEnabled()
					&& (widget->focusPolicy() & Qt::TabFocus) == Qt::TabFocus && !widget->focusProxy())
					found.append(widget);
				widget = widget->nextInFocusChain();
			} while (widget && widget != pane);
			return found;
		}
	}

	// The focus indicator: a frame over the pane that holds the focus, following its geometry.
	class FocusFrame : public QWidget
	{
	public:
		explicit FocusFrame(QWidget* parent)
			: QWidget(parent)
		{
			setObjectName(QStringLiteral("focusFrame"));
			setAttribute(Qt::WA_TransparentForMouseEvents);
			setFocusPolicy(Qt::NoFocus);
			hide();
		}

		QWidget* target() const { return m_target; }

		void setTarget(QWidget* target)
		{
			if (target != m_target)
			{
				if (m_target)
					m_target->removeEventFilter(this);
				m_target = target;
				if (target)
					target->installEventFilter(this);
			}
			follow();
		}

		void setColour(const QColor& colour)
		{
			m_colour = colour;
			update();
		}

	protected:
		bool eventFilter(QObject* watched, QEvent* event) override
		{
			if (watched == m_target)
				switch (event->type())
				{
				case QEvent::Move:
				case QEvent::Resize:
				case QEvent::Show:
				case QEvent::Hide:
				case QEvent::ParentChange:
					follow();
					break;
				default:
					break;
				}
			return QWidget::eventFilter(watched, event);
		}

		void paintEvent(QPaintEvent* event) override
		{
			CS_UNUSED(event);
			QPainter painter(this);
			painter.setPen(QPen(m_colour, kFocusFrameWidth, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
			painter.setBrush(Qt::NoBrush);
			const double inset = kFocusFrameWidth / 2.0;
			painter.drawRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset));
		}

	private:
		void follow()
		{
			QWidget* host = parentWidget();
			if (!m_target || !host || !m_target->isVisible() || m_target->window() != host->window())
			{
				hide();
				return;
			}
			setGeometry(QRect(m_target->mapTo(host, QPoint(0, 0)), m_target->size()));
			raise();
			show();
		}

		QPointer<QWidget> m_target;
		QColor m_colour = Qt::blue;
	};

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
		m_operateTool = std::make_unique<OperateTool>(*m_session);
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
		connect(m_findBar, &FindBar::closed, this, [this]() { m_view->setFocus(Qt::OtherFocusReason); });
		centreLayout->addWidget(m_findBar);
		// Sheet tabs (T-065, T-126): plain document tabs in groups, no dock widgets.
		m_centre = new CentreArea(centre);
		centreLayout->addWidget(m_centre, 1);
		setCentralWidget(centre);
		connect(m_centre, &CentreArea::pageActivated, this, [this](QWidget* page) {
			setActivePage(page);	// the Properties dock follows (T-143)
			if (SheetView* view = qobject_cast<SheetView*>(page))
				setCurrentView(view);
			else if (SymbolEditor* editor = qobject_cast<SymbolEditor*>(page))
				editor->canvas().setFocus(Qt::OtherFocusReason);	// shows the Symbol ribbon tab
		});
		connect(m_centre, &CentreArea::closeRequested, this, [this](QWidget* page) { closePage(page); });
		connect(m_centre, &CentreArea::splitRequested, this, [this](QWidget* page, Qt::Orientation orientation) { splitPage(page, orientation); });
		setCurrentView(addView({}, 0, nullptr));	// follows the session until a project opens

		addPanel(QStringLiteral("library"), tr("Component Browser"), Qt::LeftDockWidgetArea);	// T-127: the component browser
		addPanel(QStringLiteral("properties"), tr("Properties"), Qt::RightDockWidgetArea);
		addPanel(QStringLiteral("messages"), tr("Messages"), Qt::BottomDockWidgetArea);
		QDockWidget* properties = m_panels.at(QStringLiteral("properties"));
		delete properties->widget();
		// T-143: a stack, so the dock can show a symbol editor's pages instead (setActivePage).
		m_propertiesStack = new QStackedWidget(properties);
		m_propertiesStack->setObjectName(QStringLiteral("properties.stack"));
		m_properties = new PropertiesPanel(*m_session, m_propertiesStack);
		m_propertiesStack->addWidget(m_properties);
		properties->setWidget(m_propertiesStack);
		QDockWidget* messagesDock = m_panels.at(QStringLiteral("messages"));
		delete messagesDock->widget();
		m_messages = new MessagesPanel(*m_session, messagesDock);
		m_messages->setView(m_view);
		m_messages->setLocator([this](const QUuid& block, Id sheet, const InstancePath& path) { return showLocation(block, sheet, path); });
		messagesDock->setWidget(m_messages);
		addWindowCommands();
		m_hub = new ActionHub(*m_session, this);
		m_properties->setActionHub(m_hub);	// action keys clashing with command shortcuts
		// The command palette (T-207) floats over the centre area.
		m_palette = new CommandPalette(*m_hub, centre);
		m_palette->setLocator([this](const QUuid& block, Id sheet, const InstancePath& path) { return showLocation(block, sheet, path); });
		connect(m_palette, &CommandPalette::lockRefused, this, [this](const Diagnostic& diagnostic) { showLockRefusal(diagnostic); });
		connect(m_palette, &CommandPalette::closed, this, [this]() {
			if (!m_destroying)
				m_view->setFocus(Qt::OtherFocusReason);
		});
		new MouseNavigation(*this, *m_hub);	// mouse buttons of view.back, view.forward, ... (T-094)
		m_files = new FileWorkflow(*this, *m_session, *m_hub);
		connect(m_files, &FileWorkflow::projectReplaced, this, [this]() {	// fits the new sheets
			for (SheetView* view : m_views)
				view->setLocation(view->block(), view->sheet(), true, view->instancePath());
		});
		connect(m_files, &FileWorkflow::failed, this, &MainWindow::showFailure);
		m_selectTool = std::make_unique<SelectTool>(*m_hub);
		m_wireTool = std::make_unique<WireTool>(*m_hub);
		m_placeTool = std::make_unique<PlaceTool>(*m_hub);
		m_bindTool = std::make_unique<BindTool>(*m_hub);
		m_insertTools = std::make_unique<InsertTools>(*m_hub);
		m_symbolEditors = new SymbolEditors(*this, *m_hub);	// T-118
		m_files->setEditorPrompt([this]() { return m_symbolEditors->confirmCloseAll(); });	// T-144
		QDockWidget* libraryDock = m_panels.at(QStringLiteral("library"));
		delete libraryDock->widget();
		m_library = new ComponentBrowser(*m_hub, libraryDock);
		libraryDock->setWidget(m_library);
		// Library files that fail to load (T-097): library.unreadable warnings in the Messages panel.
		const auto reportUnreadable = [this](const std::vector<Diagnostic>& diagnostics) {
			if (diagnostics.empty())
				return;
			CommandResult result;
			result.ok = false;
			result.diagnostics = diagnostics;
			m_messages->addFailure(QString(), result);
		};
		reportUnreadable(m_library->unreadable());	// the load while the browser was made
		connect(m_library, &ComponentBrowser::librariesUnreadable, this, reportUnreadable);
		// Pages (T-157): the document's pages, a tab of the component browser's dock area (T-159), before the Project
		// panel joins it: Component Browser, Pages, Project. Every dock area shows its tabs above the docks.
		setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
		// T-167: tabbed docks have no title bar, so a dock leaves its tab group by dragging its tab out, which takes
		// GroupedDragging (without it a tab drag only reorders).
		setDockOptions(dockOptions() | QMainWindow::GroupedDragging);
		QDockWidget* pagesDock = new QDockWidget(tr("Pages"), this);
		pagesDock->setObjectName(QStringLiteral("dock.pages"));
		m_pages = new PagesPanel(*m_hub, pagesDock);
		m_pages->setOpener([this](int index) { return showDocumentPage(index); });
		pagesDock->setWidget(m_pages);
		addDockWidget(Qt::LeftDockWidgetArea, pagesDock);
		tabifyDockWidget(libraryDock, pagesDock);
		pagesDock->hide();	// like the other panels at start; the default layout shows it
		m_panels.emplace(QStringLiteral("pages"), pagesDock);
		addPanelCommand("pages", QT_TRANSLATE_NOOP("Commands", "Pages"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Pages panel, the list of the document's pages; without `visible` it toggles."));
		connect(m_pages, &PagesPanel::refreshed, this, &MainWindow::followPages, Qt::QueuedConnection);
		// Scope (T-173): the timing diagram of chosen signals, a tab of the Messages panel's dock area; hidden at start,
		// it shows when a signal is added (scope.add).
		QDockWidget* scopeDock = new QDockWidget(tr("Scope"), this);
		scopeDock->setObjectName(QStringLiteral("dock.scope"));
		m_scope = new ScopePanel(*m_hub, scopeDock);
		scopeDock->setWidget(m_scope);
		addDockWidget(Qt::BottomDockWidgetArea, scopeDock);
		tabifyDockWidget(messagesDock, scopeDock);
		scopeDock->hide();
		m_panels.emplace(QStringLiteral("scope"), scopeDock);
		addPanelCommand("scope", QT_TRANSLATE_NOOP("Commands", "Scope"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Scope panel, the timing diagram of chosen signals; without `visible` it toggles."));
		connect(m_scope, &ScopePanel::signalAdded, this, [scopeDock]() {
			scopeDock->show();
			scopeDock->raise();
		});
		// Scripts and Tests (T-206, Tools > Automation): the macro editor and the scenario tests, tabs of the Messages
		// panel's dock area; hidden at start. The macro methods are installed on first use (I-058).
		QDockWidget* scriptsDock = new QDockWidget(tr("Scripts"), this);
		scriptsDock->setObjectName(QStringLiteral("dock.scripts"));
		m_scripts = new ScriptsPanel(*m_session, scriptsDock);
		scriptsDock->setWidget(m_scripts);
		addDockWidget(Qt::BottomDockWidgetArea, scriptsDock);
		tabifyDockWidget(messagesDock, scriptsDock);
		scriptsDock->hide();
		m_panels.emplace(QStringLiteral("scripts"), scriptsDock);
		addPanelCommand("scripts", QT_TRANSLATE_NOOP("Commands", "Scripts"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Scripts panel, the editor of macros that run on the open project; without `visible` it toggles."));
		QDockWidget* testsDock = new QDockWidget(tr("Tests"), this);
		testsDock->setObjectName(QStringLiteral("dock.tests"));
		m_tests = new TestsPanel(*m_session, testsDock);
		m_tests->setJumper([this](const Diagnostic& diagnostic) { return m_messages->jumpTo(diagnostic); });
		m_tests->setReporter([this](const CommandResult& failures) { m_messages->addFailure(QStringLiteral("test.run"), failures); });
		m_tests->setReplayer([this](const QString& path) { return m_simulation->replay(path); });
		testsDock->setWidget(m_tests);
		addDockWidget(Qt::BottomDockWidgetArea, testsDock);
		tabifyDockWidget(messagesDock, testsDock);
		testsDock->hide();
		m_panels.emplace(QStringLiteral("tests"), testsDock);
		addPanelCommand("tests", QT_TRANSLATE_NOOP("Commands", "Tests"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Tests panel, the project's scenario tests and their results; without `visible` it toggles."));
		// Phasors (T-177): the phasor diagram of the selected part or wire while simulating, a tab of the Properties
		// panel's dock area; hidden at start. It joins the Properties panel on its first show (unless a saved layout
		// placed it): a tab group holding only hidden docks would give the Properties panel a narrower first width.
		QDockWidget* phasorDock = new QDockWidget(tr("Phasors"), this);
		phasorDock->setObjectName(QStringLiteral("dock.phasor"));
		m_phasor = new PhasorPanel(*m_hub, phasorDock);
		phasorDock->setWidget(m_phasor);
		addDockWidget(Qt::RightDockWidgetArea, phasorDock);
		phasorDock->hide();
		connect(phasorDock, &QDockWidget::visibilityChanged, this, [this, properties, phasorDock](bool visible) {
			if (!visible || m_phasorPlaced)
				return;
			m_phasorPlaced = true;
			QTimer::singleShot(0, this, [this, properties, phasorDock]() {	// not inside the dock layout's show
				if (phasorDock->isFloating() || properties->isFloating() || dockWidgetArea(properties) != dockWidgetArea(phasorDock))
					return;
				const bool shown = !phasorDock->isHidden();
				tabifyDockWidget(properties, phasorDock);
				if (shown)
				{
					phasorDock->show();
					phasorDock->raise();
				}
			});
		});
		m_panels.emplace(QStringLiteral("phasor"), phasorDock);
		addPanelCommand("phasor", QT_TRANSLATE_NOOP("Commands", "Phasors"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Phasors panel, the phasor diagram of the selected part or wire; without `visible` it toggles."));
		m_navigator = ProjectNavigator::addDock(*this, *libraryDock);	// "dock.project", tabbed with the component browser (T-074)
		m_panels.emplace(QStringLiteral("project"), qobject_cast<QDockWidget*>(m_navigator->parentWidget()));
		for (const auto& [name, dock] : m_panels)	// T-167: the title bars follow tabbing, floating, moves and shows
		{
			connect(dock, &QDockWidget::topLevelChanged, this, &MainWindow::scheduleDockTitleBars);
			connect(dock, &QDockWidget::dockLocationChanged, this, &MainWindow::scheduleDockTitleBars);
			connect(dock, &QDockWidget::visibilityChanged, this, &MainWindow::scheduleDockTitleBars);
		}
		addPanelCommand("project", QT_TRANSLATE_NOOP("Commands", "Project"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Project panel; without `visible` it toggles."));
		setUpActions();
		// test.runAll from the ribbon or the palette runs in the Tests panel, on its worker (T-206).
		m_hub->setHandler(QStringLiteral("test.runAll"), [this, testsDock](bool) {
			testsDock->show();
			testsDock->raise();
			m_tests->runAll();
		});
		m_hub->setEnabledCondition(QStringLiteral("test.runAll"), [this]() { return !m_tests->isBusy() && m_tests->testCount() > 0; });
		connect(m_tests, &TestsPanel::busyChanged, m_hub, [this]() { m_hub->refresh(); });
		createRibbon();
		m_focusFrame = new FocusFrame(this);
		setUpThemes();
		for (SheetView* view : m_views)
			view->setTool(m_selectTool.get());

		m_status = new StatusBar(*m_session, *m_view, this);
		setStatusBar(m_status);
		connect(m_messages, &MessagesPanel::countsChanged, m_status, &StatusBar::setCounts);
		connect(m_status, &StatusBar::messagesRequested, this, [this]() { showMessages(); });
		m_updates = new UpdateNotice(*this, *m_files);	// T-223: its notice in the status bar

		connect(m_session, &ProjectSession::modeChanged, this, [this]() { updateMode(); });
		connect(m_session, &ProjectSession::commandFinished, this, [this](const QString& id) {
			followSession(id);	// before the mode: a replaced project has its views again
			updateMode();		// pause, open
		});
		connect(m_session, &ProjectSession::locationChanged, this,
				[this](const QUuid& block, Id sheet, const InstancePath& path) { showLocation(block, sheet, path); });
		connect(m_session, &ProjectSession::documentChanged, this, [this]() {
			updateTabs();	// renamed blocks and sheets
			closeAppearanceEditors(false);	// of deleted blocks
			updateBlockTab();
			schedulePageNumbers();	// T-166: also while the Pages panel is hidden (it rebuilds only when asked then)
		});
		connect(m_hub, &ActionHub::commandFailed, this, [this](const QString& id, const CommandResult& result) {
			QAction* failed = m_hub->action(id);
			showFailure(tr("%1 failed").arg(failed ? failed->text() : id), id, result);
			if (id == QLatin1String("sim.start"))
				showMessages();	// compile errors keep the project in edit mode (D1)
		});
		updateMode();
		statusBar()->showMessage(tr("Open a project, or an example through File > Open Example."), kMessageTimeout);

		// Keyboard-only operation: Tab leaves the panels' item views (F6 and Tab move between panes).
		for (const auto& [name, dock] : m_panels)
			for (QAbstractItemView* items : dock->findChildren<QAbstractItemView*>())
				items->setTabKeyNavigation(false);
		connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* now) {
			for (SheetView* view : m_views)	// the focused view becomes current
				if (now && (view == now || view->isAncestorOf(now)))
					setCurrentView(view);
			for (QWidget* widget = now; widget; widget = widget->parentWidget())	// a centre page is active (T-143)
				if (m_centre->groupOf(widget))
				{
					setActivePage(widget);
					break;
				}
			if (QWidget* pane = paneOf(now))
				m_lastFocus[pane] = now;
			m_symbolEditors->focusChanged(now);	// the Symbol ribbon tab (T-118)
			updateFocusFrame();
		});
	}

	MainWindow::~MainWindow()
	{
		m_destroying = true;	// T-166, T-167: the destruction may run queued calls (dock title bars, page numbers)
		// The docks emit visibilityChanged while QWidget deletes them, when the window is no MainWindow any more.
		for (const auto& [name, dock] : m_panels)
			disconnect(dock, nullptr, this, nullptr);
		if (m_pages)
			disconnect(m_pages, nullptr, this, nullptr);
		disconnect(qApp, &QApplication::focusChanged, this, nullptr);
		// A panel field losing the focus while its dock is deleted may still commit an edit (documentChanged); the
		// window's views and tabs may be gone by then, so the window stops following the session here.
		disconnect(m_session, nullptr, this, nullptr);
		disconnect(m_session, nullptr, m_symbolEditors, nullptr);	// T-144: the session's undo stack still reports clean when it goes
		delete m_focusFrame;
		m_focusFrame = nullptr;
		for (SheetView* view : m_views)
			view->setTool(nullptr);	// the tools go before the views
		// The hub's conditions and the file workflow read the session, which as the first child is deleted first;
		// panels hidden while being deleted must not refresh it then. The component browser and the sheet format
		// dropdown read the hub.
		delete m_library;
		m_library = nullptr;
		delete m_sheetFormat;
		m_sheetFormat = nullptr;
		delete m_files;
		m_files = nullptr;
		delete m_palette;	// reads the hub
		m_palette = nullptr;
		delete m_hub;
		m_hub = nullptr;
	}

	void MainWindow::addPanel(const QString& name, const QString& title, Qt::DockWidgetArea area)
	{
		// Placeholders until their content comes (Library T-044, Properties T-045, Messages T-047); hidden at start.
		QDockWidget* dock = new QDockWidget(title, this);
		dock->setObjectName(QStringLiteral("dock.") + name);
		QLabel* placeholder = new QLabel(tr("This panel is not available yet."), dock);
		placeholder->setAlignment(Qt::AlignCenter);
		placeholder->setEnabled(false);
		dock->setWidget(placeholder);
		addDockWidget(area, dock);
		dock->hide();
		m_panels.emplace(name, dock);
	}

	void MainWindow::addWindowCommands()
	{
		CommandRegistry& registry = m_session->registry();
		const unsigned anyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;

		registry.add({ QStringLiteral("view.fit"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Fits the sheet into the view.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Fit")),
					   QKeySequence(Qt::Key_F), iconPath("view.fit") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_view->fit();
						 return success();
					 });
		registry.add({ QStringLiteral("view.zoomIn"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zooms in around the centre of the view.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zoom In")),
					   QKeySequence(QKeySequence::ZoomIn), iconPath("view.zoomIn") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_view->setZoom(m_view->zoom() * SheetView::kWheelFactor, QPointF(m_view->width(), m_view->height()) / 2);
						 return success();
					 });
		registry.add({ QStringLiteral("view.zoomOut"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zooms out around the centre of the view.")), {}, anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Zoom Out")),
					   QKeySequence(QKeySequence::ZoomOut), iconPath("view.zoomOut") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_view->setZoom(m_view->zoom() / SheetView::kWheelFactor, QPointF(m_view->width(), m_view->height()) / 2);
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
		// Sheet tabs (T-065).
		registry.add({ QStringLiteral("view.split"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the current sheet in a second view beside the current one.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Split")), {}, iconPath("view.split") },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [this](CommandContext&, const QVariantMap&) {
						 splitPage(m_view, Qt::Horizontal);
						 return success();
					 });
		registry.add({ QStringLiteral("view.splitDown"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the current sheet in a second view below the current one.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Split Down")), {}, iconPath("view.splitDown") },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [this](CommandContext&, const QVariantMap&) {
						 splitPage(m_view, Qt::Vertical);
						 return success();
					 });
		registry.add({ QStringLiteral("view.closeTab"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Closes the current sheet tab; the last one stays.")), {}, anyMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Close Tab")), QKeySequence(Qt::CTRL | Qt::Key_F4), iconPath("view.closeTab") },
					 [this](const CommandContext&) { return m_views.size() > 1; },
					 [this](CommandContext&, const QVariantMap&) {
						 closeView(m_view);
						 return success();
					 });
		// Open in New Tab (T-145): edit mode only; while simulating a block is entered in the view itself.
		registry.add({ QStringLiteral("view.openInNewTab"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the block of a block instance in a tab of its own, or shows the tab that shows that block already.")),
					   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("block instance id on the current sheet; default: the only selected instance") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Open in New Tab")), {}, {} },
					 [](const CommandContext& context) { return !context.project.root.isNull(); },
					 [this](CommandContext& context, const QVariantMap& args) {
						 Id instance = Id(args.value(QStringLiteral("instance")).toULongLong());
						 if (!args.contains(QStringLiteral("instance")) && context.selection.size() == 1)
							 instance = context.selection.front();
						 const std::optional<SheetView::Place> place = m_view->instancePlace(instance);
						 CommandResult refused;
						 refused.ok = false;
						 if (!place)
						 {
							 refused.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.notBlock"), { QStringLiteral("#%1").arg(instance) }, {}, Diagnostic::Source::Command });
							 return refused;
						 }
						 if (SheetView* shown = viewShowing(m_view, place->block, place->sheet, place->path, true))
						 {
							 activateView(*shown);
							 return success();
						 }
						 const Definition* target = context.project.definition(place->block);
						 if (target && target->locked)
						 {
							 refused.diagnostics.push_back(SheetView::lockedRefusal(*target));
							 return refused;
						 }
						 SheetView* view = addView(place->block, place->sheet, nullptr, place->path);
						 updateTabs();
						 activateView(*view);
						 return success();
					 });
		addPageCommands();	// T-157
		// The overlay switches of the sheet view (view.toggleFlow with key C, view.toggleLegend).
		addSheetViewCommands(registry, [this]() { return m_view; });
		InsertTools::addCommands(registry, [this]() { return m_view; }, [this]() { return m_insertTools.get(); });	// T-113
		SymbolEditors::addCommands(registry, [this]() { return m_symbolEditors; });	// T-118

		// Keyboard-only operation (T-056): the focus from pane to pane; the selection by one grid step.
		registry.add({ QStringLiteral("view.nextPanel"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Moves the focus to the next pane: ribbon, Component Browser, sheet, Properties, Messages.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Next Pane")), QKeySequence(Qt::Key_F6), iconPath("view.nextPanel") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 focusPanel(1);
						 return success();
					 });
		registry.add({ QStringLiteral("view.previousPanel"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Moves the focus to the previous pane.")), {}, anyMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Previous Pane")),
					   QKeySequence(Qt::SHIFT | Qt::Key_F6), iconPath("view.previousPanel") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 focusPanel(-1);
						 return success();
					 });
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
			addPanelCommand(name, title, description);

		registry.add({ QStringLiteral("tool.select"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Selects and moves parts and wires.")), {}, CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Select")),
					   QKeySequence(Qt::Key_V), iconPath("tool.select") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_view->setTool(m_selectTool.get());
						 return success();
					 });
		registry.add({ QStringLiteral("tool.wire"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Draws wires.")), {}, CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Wire")), QKeySequence(Qt::Key_W),
					   iconPath("tool.wire") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_view->setTool(m_wireTool.get());
						 return success();
					 });
		registry.add({ QStringLiteral("tool.place"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Places parts of a definition (id or English name) with the mouse.")),
					   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("definition id or English name") } }, CommandFlag::EditMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Place Part")), {}, iconPath("tool.place") },
					 {}, [this](CommandContext&, const QVariantMap& args) {
						 const QString definition = args.value(QStringLiteral("definition")).toString();
						 if (!m_placeTool->setDefinition(definition))
						 {
							 CommandResult unknown;
							 unknown.ok = false;
							 unknown.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.unknownDefinition"), { definition }, {},
															 Diagnostic::Source::Command });
							 return unknown;
						 }
						 m_view->setTool(m_placeTool.get());
						 return success();
					 });
		// Bind (T-043): the tool armed with the given instance, else the only selected one.
		registry.add({ QStringLiteral("tool.bind"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Binds contacts to the device of a coil: armed with a coil or a contact.")),
					   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("instance id; default: the only selected instance") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Bind")), QKeySequence(Qt::Key_B), iconPath("tool.bind") },
					 {}, [this](CommandContext& context, const QVariantMap& args) {
						 Id instance = Id(args.value(QStringLiteral("instance")).toULongLong());
						 if (!args.contains(QStringLiteral("instance")) && context.selection.size() == 1)
							 instance = context.selection.front();
						 if (!m_bindTool->setSource(instance))
						 {
							 CommandResult refused;
							 refused.ok = false;
							 refused.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.notBindable"), {}, {}, Diagnostic::Source::Command });
							 return refused;
						 }
						 m_bindTool->setSticky(false);
						 m_view->setTool(m_bindTool.get());
						 return success();
					 });

		// Link Contacts... (T-162): the bind tool armed with the given pushbutton or switch, else the only selected one,
		// staying armed so that several separate contacts are linked one click each.
		registry.add({ QStringLiteral("tool.linkContacts"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Links separate contacts to a pushbutton or switch: click each contact.")),
					   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("instance id; default: the only selected instance") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Link Contacts...")), {}, iconPath("tool.bind") },
					 {}, [this](CommandContext& context, const QVariantMap& args) {
						 Id instance = Id(args.value(QStringLiteral("instance")).toULongLong());
						 if (!args.contains(QStringLiteral("instance")) && context.selection.size() == 1)
							 instance = context.selection.front();
						 const Definition* block = context.project.definition(context.block);
						 const Instance* source = block ? block->instance(instance) : nullptr;
						 const Definition* part = source ? context.project.definitionOf(*source) : nullptr;
						 if (!part || !isManualDriver(*part) || !m_bindTool->setSource(instance))
						 {
							 CommandResult refused;
							 refused.ok = false;
							 refused.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.notLinkable"), {}, {}, Diagnostic::Source::Command });
							 return refused;
						 }
						 m_view->setTool(m_bindTool.get());
						 m_bindTool->setSticky(true);
						 m_view->toolStateChanged();
						 return success();
					 });

		registry.add({ QStringLiteral("dialog.settings"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the application settings: general, appearance, language and shortcuts.")), {},
					   anyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Settings")), {}, iconPath("dialog.settings") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_scripts->installMethods();	// I-058: installed on first use
						 SettingsDialog dialog(this, &m_scripts->engine());	// T-206: the Scripts page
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

		// The component browser's name for tool.place (T-044).
		registry.add({ QStringLiteral("insert.part"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Places parts of a definition (id or English name) with the mouse; same as tool.place.")),
					   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("definition id or English name") } }, CommandFlag::EditMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Insert Part")), {}, iconPath("tool.place") },
					 {}, [this](CommandContext& context, const QVariantMap& args) { return m_session->registry().run(QStringLiteral("tool.place"), context, args); });
		registry.add({ QStringLiteral("view.searchParts"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Shows the component browser and focuses its filter field.")), {}, CommandFlag::EditMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Search Parts")), QKeySequence(Qt::Key_Slash), iconPath("view.searchParts") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_library->focusSearch();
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

	void MainWindow::addPanelCommand(const char* name, const char* title, const char* description)
	{
		// English source texts, marked for translation by the caller (QT_TRANSLATE_NOOP "Commands").
		QDockWidget* dock = m_panels.at(QString::fromLatin1(name));
		const QString id = QStringLiteral("view.panel.") + QString::fromLatin1(name);
		m_session->registry().add({ id, QString::fromLatin1(description),
									{ { QStringLiteral("visible"), Type::Bool, false, QStringLiteral("default: the opposite of now") } },
									CommandFlag::EditMode | CommandFlag::SimulationMode, QString::fromLatin1(title), {}, iconPath(qPrintable(id)) },
								  {}, [dock](CommandContext&, const QVariantMap& args) {
									  dock->setVisible(args.value(QStringLiteral("visible"), dock->isHidden()).toBool());
									  if (dock->isVisible())
										  dock->raise();	// a tabbed panel comes to the front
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
			const Definition* block = m_view ? m_session->context().project.definition(m_view->block()) : nullptr;
			return block && block->locked;
		});
		m_hub->setHandler(QStringLiteral("block.lock"), [this](bool locked) {
			const QString block = (m_view ? m_view->block() : m_session->context().block).toString(QUuid::WithoutBraces);	// not the selected instance's (T-096)
			m_hub->run(locked ? QStringLiteral("block.lock") : QStringLiteral("block.unlock"), { { QStringLiteral("definition"), block } });
		});
	}

	void MainWindow::updateBlockTab()
	{
		if (!m_blockTab || !m_view || !m_hub)
			return;
		const Project* project = m_view->project();
		const Definition* block = project ? project->definition(m_view->block()) : nullptr;
		const bool visible = !m_session->context().simulating() && block && block->kind() == Definition::Kind::Block && block->id() != project->root;
		if (m_ribbon->isTabVisible(m_blockTab) != visible)
		{
			m_ribbon->setTabVisible(m_blockTab, visible);
			m_hub->refresh();
		}
	}

	AppearanceEditor* MainWindow::appearanceEditor(const QUuid& definition) const
	{
		const auto found = m_appearanceTabs.find(definition);
		return found != m_appearanceTabs.end() ? found->second.data() : nullptr;
	}

	AppearanceEditor* MainWindow::openAppearanceEditor(const QUuid& definition)
	{
		const Project& project = m_session->context().project;
		const Definition* block = project.definition(definition);
		if (!block || block->kind() != Definition::Kind::Block || definition == project.root)
			return nullptr;
		AppearanceEditor* editor = appearanceEditor(definition);
		if (!editor)
		{
			// A centre tab beside the sheet tabs; its close button deletes it.
			editor = new AppearanceEditor(*m_hub, definition, m_centre);
			if (m_theme)
				editor->setTheme(m_theme->kind());
			m_appearanceTabs[definition] = editor;
			addCentreTab(editor, QString());
			updateTabs();	// its title
		}
		m_centre->showPage(editor);
		return editor;
	}

	void MainWindow::closeAppearanceEditors(bool all)
	{
		const Project& project = m_session->context().project;
		for (auto entry = m_appearanceTabs.begin(); entry != m_appearanceTabs.end();)
		{
			AppearanceEditor* editor = entry->second;
			const Definition* block = project.definition(entry->first);
			if (editor && !all && block && block->kind() == Definition::Kind::Block)
			{
				++entry;
				continue;
			}
			if (editor)
			{
				m_centre->removePage(editor);
				editor->deleteLater();
			}
			entry = m_appearanceTabs.erase(entry);
		}
	}

	void MainWindow::setUpActions()
	{
		const auto projectOpen = [this]() { return !m_session->context().project.root.isNull(); };
		const auto hasSelection = [this]() { return !m_session->context().selection.empty(); };
		const auto runner = [this]() { return m_session->context().runner.get(); };
		setUpClipboard(*m_hub);	// edit.copyImage, and copy, cut and paste on the system clipboard
		addMoveModeCommands(*m_hub, *m_selectTool, [this]() { return m_view; });	// M; paste and duplicate follow the mouse (T-137, T-138)

		for (const char* id : { "edit.rotate", "edit.mirror", "edit.delete" })
			m_hub->setEnabledCondition(QString::fromLatin1(id), hasSelection);
		m_hub->setEnabledCondition(QStringLiteral("sim.start"), projectOpen);
		m_hub->setEnabledCondition(QStringLiteral("tool.wire"), projectOpen);
		m_hub->setEnabledCondition(QStringLiteral("tool.place"), projectOpen);
		m_hub->setHandler(QStringLiteral("tool.place"), [this](bool) {	// without a part: the last one again
			if (!m_placeTool->definition().isNull())
				m_hub->run(QStringLiteral("tool.place"), { { "definition", m_placeTool->definition().toString(QUuid::WithoutBraces) } });
		});
		m_hub->setEnabledCondition(QStringLiteral("view.openInNewTab"), [this]() {	// one block instance selected (T-145)
			const CommandContext& context = m_session->context();
			return m_view && context.selection.size() == 1 && m_view->instancePlace(context.selection.front()).has_value();
		});
		// Bind and unbind follow the selection: one coil or contact; a bound contact among it.
		m_hub->setEnabledCondition(QStringLiteral("tool.bind"), [this]() {
			const CommandContext& context = m_session->context();
			const Definition* block = context.project.definition(context.block);
			const Instance* instance = block && context.selection.size() == 1 ? block->instance(context.selection.front()) : nullptr;
			return instance && bindRole(context.project, *instance) != BindRole::None;
		});
		// Link and unlink contacts (T-162): one pushbutton or switch with a device; unlink also needs a linked contact.
		const auto manualDriver = [this]() -> const Instance* {
			const CommandContext& context = m_session->context();
			const Definition* block = context.project.definition(context.block);
			const Instance* instance = block && context.selection.size() == 1 ? block->instance(context.selection.front()) : nullptr;
			const Definition* part = instance ? context.project.definitionOf(*instance) : nullptr;
			return part && isManualDriver(*part) && instance->device() != 0 ? instance : nullptr;
		};
		m_hub->setEnabledCondition(QStringLiteral("tool.linkContacts"), [manualDriver]() { return manualDriver() != nullptr; });
		// + and - (T-221): a selected pushbutton, switch or position switch gets a contact more or less.
		const auto contactListSelected = [this]() {
			const CommandContext& context = m_session->context();
			const Definition* block = context.project.definition(context.block);
			return block && std::any_of(context.selection.begin(), context.selection.end(), [&context, block](Id id) {
				const Instance* instance = block->instance(id);
				const Definition* part = instance ? context.project.definition(instance->definition) : nullptr;
				return part && takesContactList(*part);
			});
		};
		m_hub->setEnabledCondition(QStringLiteral("edit.addContact"), contactListSelected);
		m_hub->setEnabledCondition(QStringLiteral("edit.removeContact"), contactListSelected);
		m_hub->setEnabledCondition(QStringLiteral("edit.unlinkContacts"), [this, manualDriver]() {
			const Instance* instance = manualDriver();
			const CommandContext& context = m_session->context();
			const Definition* block = context.project.definition(context.block);
			return instance && block && !linkedInstances(context.project, *block, instance->id()).empty();
		});
		m_hub->setEnabledCondition(QStringLiteral("edit.unbind"), [this]() {
			const CommandContext& context = m_session->context();
			const Definition* block = context.project.definition(context.block);
			return block && std::any_of(context.selection.begin(), context.selection.end(), [&context, block](Id id) {
				const Instance* instance = block->instance(id);
				return instance && instance->device() != 0 && bindRole(context.project, *instance) == BindRole::Follower;
			});
		});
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
		for (const auto& [name, dock] : m_panels)
		{
			const QString id = QStringLiteral("view.panel.") + name;
			QDockWidget* panel = dock;
			m_hub->setCheckedState(id, [panel]() { return !panel->isHidden(); });
			m_hub->setHandler(id, [this, id](bool visible) { m_hub->run(id, { { "visible", visible } }); });
			connect(panel, &QDockWidget::visibilityChanged, m_hub, qOverload<>(&ActionHub::refresh));
		}
		// The overlay switches are checkable and follow the view.
		m_hub->setCheckedState(QStringLiteral("view.toggleFlow"), [this]() { return m_view->flowVisible(); });
		m_hub->setCheckedState(QStringLiteral("view.toggleLegend"), [this]() { return m_view->legendEnabled(); });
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
				m_pages->addAction(action);
				for (SheetView* view : m_views)
					view->addAction(action);
			}
		for (const Project* library : standardLibraries(*m_session))
		{
			std::vector<PlaceTool::PartAction> actions = PlaceTool::createPartActions(*m_hub, *library, this);
			m_partActions.insert(m_partActions.end(), actions.begin(), actions.end());
		}
		for (const PlaceTool::PartAction& part : m_partActions)
			addAction(part.action);
		m_library->setPartActions(m_partActions);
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
		for (QAction* action : m_library->recentActions())	// hidden while unused
		{
			RibbonButton* button = new RibbonButton(action, recentParts);
			button->setObjectName(QStringLiteral("ribbon.") + action->objectName());
			button->setVisible(action->isVisible());
			connect(action, &QAction::changed, button, [button, action]() { button->setVisible(action->isVisible()); });
		}
		// The Port parts go to the group "Block": in, out, bidirectional (T-077).
		std::vector<std::pair<int, QAction*>> ports;
		const Project* library = m_session->context().libraries.empty() ? nullptr : &m_session->context().libraries.front();
		for (const PlaceTool::PartAction& part : m_partActions)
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
			for (SheetView* sheet : m_views)
				sheet->setTheme(kind);
			m_focusFrame->setColour(Theme::get(kind).sel);
			if (m_library)
				m_library->setTheme(kind);	// part thumbnails in the new theme
			for (const auto& entry : m_appearanceTabs)
				if (entry.second)
					entry.second->setTheme(kind);
			m_symbolEditors->setTheme(kind);
			m_scope->setTheme(kind);
			m_phasor->setTheme(kind);
			for (const Project* library : standardLibraries(*m_session))
				PlaceTool::setPartIcons(m_partActions, *library, kind);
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
		const AppSettingsStore& settings = AppSettingsStore::instance();
		if (!settings.windowGeometry().isEmpty())
			restoreGeometry(settings.windowGeometry());
		// A layout of an older version (before T-159 the Pages panel was split below the browser) does not restore;
		// the default layout applies once and is saved with this version on close.
		// A layout saved with the Phasors panel (T-177) places it; QDataStream writes the object name as UTF-16 BE.
		const QString phasorName = QStringLiteral("dock.phasor");
		QByteArray phasorKey;
		for (const QChar c : phasorName)
		{
			phasorKey.append(char(c.unicode() >> 8));
			phasorKey.append(char(c.unicode() & 0xff));
		}
		const bool hadPhasor = m_phasorPlaced;
		m_phasorPlaced = m_phasorPlaced || settings.windowState().contains(phasorKey);
		if (settings.windowState().isEmpty() || !restoreState(settings.windowState(), kLayoutVersion))
		{
			m_phasorPlaced = hadPhasor;
			applyDefaultLayout();
		}
		m_library->setCollapsedSections(settings.componentBrowserCollapsed());
		m_saveLayout = true;
		scheduleDockTitleBars();	// T-167: the restored tab groups
	}

	void MainWindow::applyDefaultLayout()
	{
		// The component browser shows, in front of the Pages panel (T-157, T-159) and the Project panel tabbed with
		// it, 3 readable tiles wide. The Properties panel stays hidden; its size hint gives its width when it first
		// shows.
		QDockWidget* library = m_panels.at(QStringLiteral("library"));
		m_panels.at(QStringLiteral("pages"))->show();
		library->show();
		library->raise();
		// Sized before the window shows, the dock column collapses; so the sizes follow the show.
		m_defaultSizesPending = !isVisible();
		if (!m_defaultSizesPending)
			applyDefaultSizes();
	}

	void MainWindow::applyDefaultSizes()
	{
		QDockWidget* library = m_panels.at(QStringLiteral("library"));
		// In front of the Pages panel. Only now does the dock tab bar exist; and QWidget::raise() of the widget that
		// is the last child already does nothing, so the Pages panel is raised first.
		m_panels.at(QStringLiteral("pages"))->raise();
		library->raise();
		resizeDocks({ library }, { library->sizeHint().width() }, Qt::Horizontal);
	}

	void MainWindow::showEvent(QShowEvent* event)
	{
		QMainWindow::showEvent(event);
		if (m_defaultSizesPending)
		{
			m_defaultSizesPending = false;
			applyDefaultSizes();
		}
	}

	void MainWindow::closeEvent(QCloseEvent* event)
	{
		QMainWindow::closeEvent(event);
		if (event->isAccepted() && m_saveLayout)
		{
			AppSettingsStore::instance().setWindowLayout(saveGeometry(), saveState(kLayoutVersion));
			AppSettingsStore::instance().setComponentBrowserCollapsed(m_library->collapsedSections());
			saveTabs();
		}
	}

	std::vector<QWidget*> MainWindow::panes() const
	{
		return { m_ribbonBar, m_panels.at(QStringLiteral("library")), m_panels.at(QStringLiteral("project")), m_panels.at(QStringLiteral("pages")), m_view,
				 m_panels.at(QStringLiteral("properties")), m_panels.at(QStringLiteral("phasor")), m_panels.at(QStringLiteral("messages")),
				 m_panels.at(QStringLiteral("scope")), m_panels.at(QStringLiteral("scripts")), m_panels.at(QStringLiteral("tests")) };
	}

	QWidget* MainWindow::paneOf(const QWidget* widget) const
	{
		if (!widget || !m_view || !m_ribbonBar)
			return nullptr;
		for (QWidget* pane : panes())
			if (pane == widget || pane->isAncestorOf(widget))
				return pane;
		return nullptr;
	}

	QWidget* MainWindow::focusTarget(QWidget* pane) const
	{
		if (!pane->isVisible())
			return nullptr;
		if (pane == m_view)
			return m_view;
		const auto last = m_lastFocus.find(pane);
		if (last != m_lastFocus.end() && last->second && last->second->isVisible() && last->second->isEnabled() && pane->isAncestorOf(last->second)
			&& last->second->focusPolicy() != Qt::NoFocus)
			return last->second;
		if (pane == m_ribbonBar)
			if (QTabBar* tabs = m_ribbon->getTabWidget()->findChild<QTabBar*>(); tabs && tabs->isVisible())
				return tabs;
		const QList<QWidget*> widgets = focusables(pane);
		return widgets.isEmpty() ? nullptr : widgets.front();
	}

	void MainWindow::focusPanel(int step)
	{
		const std::vector<QWidget*> all = panes();
		const int count = int(all.size());
		const auto current = std::find(all.begin(), all.end(), paneOf(focusWidget()));
		int index = current == all.end() ? (step > 0 ? count - 1 : 0) : int(current - all.begin());
		for (int tried = 0; tried < count; ++tried)
		{
			index = (index + step + count) % count;
			if (QWidget* target = focusTarget(all[std::size_t(index)]))
			{
				if (target->window() != this)
					target->window()->activateWindow();	// a floating panel
				giveFocus(target, Qt::ShortcutFocusReason);
				return;
			}
		}
	}

	void MainWindow::giveFocus(QWidget* widget, Qt::FocusReason reason)
	{
		widget->setFocus(reason);
		if (QWidget* pane = paneOf(widget))
			m_lastFocus[pane] = widget;
		updateFocusFrame();
	}

	void MainWindow::updateFocusFrame()
	{
		if (m_focusFrame)
			m_focusFrame->setTarget(paneOf(focusWidget()));
	}

	QWidget* MainWindow::focusedPane() const
	{
		return m_focusFrame ? m_focusFrame->target() : nullptr;
	}

	bool MainWindow::focusNextPrevChild(bool next)
	{
		// Tab walks the panes in their order, not in the order the widgets were made.
		QList<QWidget*> order;
		for (QWidget* pane : panes())
			if (pane->isVisible() && pane->window() == this)
				order += focusables(pane);
		const qsizetype at = order.indexOf(focusWidget());
		if (at < 0)
			return QMainWindow::focusNextPrevChild(next);
		const qsizetype count = order.size();
		giveFocus(order[(at + (next ? 1 : count - 1)) % count], next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
		return true;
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
		m_messages->setCheckResults(result.diagnostics, m_session->context().project.root);	// the whole project, from its root (T-108)
		if (result.diagnostics.empty())
			statusBar()->showMessage(tr("Check: no problems found."), kMessageTimeout);
		else
		{
			statusBar()->showMessage(tr("Check: %n problem(s).", nullptr, int(result.diagnostics.size())), kMessageTimeout);
			showMessages();
		}
	}

	void MainWindow::updateMode()
	{
		const CommandContext& context = m_session->context();
		const bool simulating = context.simulating();

		// Every view operates while simulating; the current one last, as a tool may take the focus.
		std::vector<SheetView*> views = m_views;
		std::stable_partition(views.begin(), views.end(), [this](const SheetView* view) { return view != m_view; });
		for (SheetView* view : views)
			if (simulating)
				view->setTool(m_operateTool.get());
			else if (&view->tool() == m_operateTool.get())
				view->setTool(m_selectTool.get());
		m_files->exampleAction()->setEnabled(m_session->isEnabled(QStringLiteral("file.open")));
		m_ribbon->setTabVisible(m_homeTab, !simulating);
		m_ribbon->setTabVisible(m_insertTab, !simulating);
		if (simulating)
			m_ribbon->setCurrentTab(m_simulationTab);
		updateBlockTab();
	}

	void MainWindow::showFailure(const QString& what, const QString& command, const CommandResult& result)
	{
		m_messages->addFailure(command, result);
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

	void MainWindow::showProperties()
	{
		QDockWidget* dock = m_panels.at(QStringLiteral("properties"));
		dock->show();
		dock->raise();
		m_properties->focusTag();
	}

	void MainWindow::setActivePage(QWidget* page)
	{
		m_activePage = page;
		updateShownPage();	// T-157
		if (!m_propertiesStack || !m_symbolEditors)
			return;	// still building the window
		// A symbol editor shows its pages while it is open; any other page (and a closing editor) the PropertiesPanel.
		SymbolEditor* editor = qobject_cast<SymbolEditor*>(page);
		QWidget* panel = editor && m_symbolEditors->editor(editor->definition()) == editor ? editor->panel() : nullptr;
		if (!panel)
		{
			m_propertiesStack->setCurrentWidget(m_properties);
			return;
		}
		if (m_propertiesStack->indexOf(panel) < 0)
			m_propertiesStack->addWidget(panel);
		m_propertiesStack->setCurrentWidget(panel);
		QDockWidget* dock = m_panels.at(QStringLiteral("properties"));
		if (!m_symbolPagesShown && dock->isHidden())
		{
			dock->show();	// once, so the pages are found; after that the user decides
			dock->raise();
		}
		m_symbolPagesShown = true;
	}

	QWidget* MainWindow::propertiesContent() const
	{
		return m_propertiesStack ? m_propertiesStack->currentWidget() : nullptr;
	}

	void MainWindow::showMessages()
	{
		QDockWidget* dock = m_panels.at(QStringLiteral("messages"));
		dock->show();
		dock->raise();
	}

	SheetView* MainWindow::addView(const QUuid& block, Id sheet, SheetView* splitFrom, const InstancePath& path, Qt::Orientation split)
	{
		const int number = m_nextViewNumber++;
		SheetView* view = new SheetView(number, m_centre);
		view->setCurrent(false);	// setCurrentView decides
		view->setSession(m_session);
		if (!block.isNull())
			view->setLocation(block, sheet, true, path);
		if (m_theme)
			view->setTheme(m_theme->kind());
		if (m_selectTool)
			view->setTool(m_session->context().simulating() ? static_cast<SheetTool*>(m_operateTool.get()) : m_selectTool.get());
		view->refreshFrame();	// the frame at its instance path while simulating

		// A tab of the current view's group; a split goes into a new group beside the splitting view's.
		if (splitFrom && m_centre->groupOf(splitFrom))
			m_centre->splitPage(view, tabTitle(*view), m_centre->groupOf(splitFrom), split);
		else
			m_centre->addPage(view, tabTitle(*view), m_view ? m_centre->groupOf(m_view) : nullptr);
		m_views.push_back(view);

		connect(view, &SheetView::definitionDropped, this, [this, view](const QString& definition, const QPoint& grid) {
			setCurrentView(view);
			placeDropped(definition, grid);
		});
		connect(view, &SheetView::elementActivated, this, [this, view]() {
			setCurrentView(view);
			showProperties();
		});
		connect(view, &SheetView::locationMoved, this, [this]() {	// pushed into or out of a block (T-070)
			updateTabs();
			updateBlockTab();
			updateShownPage();	// T-157
			schedulePageNumbers();	// T-166
		});
		schedulePageNumbers();
		if (m_hub)	// Home and End (T-157)
			for (const char* id : { "view.firstPage", "view.lastPage" })
				if (QAction* action = m_hub->action(QString::fromLatin1(id)))
					view->addAction(action);
		connect(view, &SheetView::openRefused, this, [this](const Diagnostic& diagnostic) { showLockRefusal(diagnostic); });	// T-085
		// Tab reuse (T-145): in edit mode a double click, view.down or a breadcrumb click shows the tab that shows the
		// place already instead of moving this view; while simulating each view moves itself (its instance's state).
		view->setRedirect([this](SheetView& from, const QUuid& block, Id sheet, const InstancePath& path, bool anySheet) {
			if (m_session->context().simulating())
				return false;
			SheetView* shown = viewShowing(&from, block, sheet, path, anySheet);
			if (!shown)
				return false;
			activateView(*shown);
			return true;
		});
		connect(view, &SheetView::hoveredBlockChanged, this, [this, view]() {	// view.down follows the mouse (I-013)
			if (view == m_view && m_hub)
				m_hub->refresh();
		});
		connect(view, &SheetView::statusHintChanged, this, [this, view]() {
			if (view == m_view && m_status)
				m_status->setBindMode(&view->tool() == m_bindTool.get());
		});
		return view;
	}

	bool MainWindow::closeView(SheetView* view)
	{
		if (std::find(m_views.begin(), m_views.end(), view) == m_views.end() || m_views.size() <= 1)
			return false;
		if (view == m_view)
		{
			// Another tab of its group, else the newest other view.
			SheetView* next = nullptr;
			for (QWidget* sibling : m_centre->pages(m_centre->groupOf(view)))
				if (SheetView* other = qobject_cast<SheetView*>(sibling); other && other != view && !next)
					next = other;
			if (!next)
				for (SheetView* other : m_views)
					if (other != view)
						next = other;
			activateView(*next);
		}
		m_views.erase(std::find(m_views.begin(), m_views.end(), view));
		// Deleted later: the close may come from its tab's button or from a key the view is handling.
		view->setTool(nullptr);
		view->setSession(nullptr);
		view->setObjectName(QString());
		m_centre->removePage(view);
		view->deleteLater();
		updateTabs();
		return true;
	}

	void MainWindow::setCurrentView(SheetView* view)
	{
		if (!view || view == m_view)
			return;
		SheetView* previous = m_view;
		m_view = view;
		if (previous)
			previous->setCurrent(false);
		view->setCurrent(true);	// writes its location, selection and cursor into the session
		if (m_status)
		{
			m_status->setView(*view);
			m_status->setBindMode(&view->tool() == m_bindTool.get());
		}
		if (m_messages)
			m_messages->setView(view);
		setActivePage(view);
		if (m_hub)
			m_hub->refresh();
		if (m_sheetFormat)
			m_sheetFormat->refresh();
		updateBlockTab();
		updateFocusFrame();
	}

	void MainWindow::activateView(SheetView& view)
	{
		m_centre->showPage(&view);
		setCurrentView(&view);
		setActivePage(&view);
		view.setFocus(Qt::OtherFocusReason);
	}

	SheetView* MainWindow::showLocation(const QUuid& block, Id sheet, const InstancePath& path)
	{
		// A view at the same instance path first; else one of the same sheet moves to the path. A block below the root
		// without a path is any instance of it (a new view takes the first, SheetView's instance chooser).
		const bool anyPath = path.empty() && block != m_session->context().project.root;
		// A locked block (T-085) is not opened; a view that shows it already (locked while shown) may come forward.
		const Definition* target = m_session->context().project.definition(block);
		if (target && target->locked && std::none_of(m_views.begin(), m_views.end(), [&block](const SheetView* view) { return view->block() == block; }))
		{
			showLockRefusal(SheetView::lockedRefusal(*target));
			return nullptr;
		}
		for (const bool samePath : { true, false })
		{
			const auto shows = [&block, sheet, &path, samePath, anyPath](const SheetView* view) {
				return view->block() == block && view->sheet() == sheet && (!samePath || anyPath || view->instancePath() == path);
			};
			SheetView* found = m_view && shows(m_view) ? m_view : nullptr;
			for (SheetView* view : m_views)
				if (!found && shows(view))
					found = view;
			if (!found)
				continue;
			if (!anyPath && found->instancePath() != path)
				found->setLocation(block, sheet, false, path);
			if (found == m_view)
				m_session->setLocation(block, sheet, found->instancePath());
			if (found != m_view)
				activateView(*found);
			return found;
		}
		SheetView* view = addView(block, sheet, nullptr, path);
		updateTabs();
		activateView(*view);
		return view;
	}

	SheetView* MainWindow::viewShowing(const SheetView* except, const QUuid& block, Id sheet, const InstancePath& path, bool anySheet) const
	{
		// The same sheet at the same path first, then the same sheet, then (anySheet) another sheet; the oldest view wins a tie.
		SheetView* best = nullptr;
		int bestScore = 0;
		for (SheetView* view : m_views)
		{
			if (view == except || view->block() != block)
				continue;
			const int score = view->sheet() == sheet ? (view->instancePath() == path ? 3 : 2) : anySheet ? 1 : 0;
			if (score > bestScore)
			{
				best = view;
				bestScore = score;
			}
		}
		return best;
	}

	void MainWindow::addCentreTab(QWidget* widget, const QString& title)
	{
		m_centre->addPage(widget, title, m_view ? m_centre->groupOf(m_view) : nullptr);
		m_centre->showPage(widget);
	}

	void MainWindow::closePage(QWidget* page)
	{
		if (SheetView* view = qobject_cast<SheetView*>(page))
		{
			closeView(view);
			return;
		}
		for (auto entry = m_appearanceTabs.begin(); entry != m_appearanceTabs.end(); ++entry)
			if (entry->second == page)
			{
				m_appearanceTabs.erase(entry);
				break;
			}
		if (SymbolEditor* editor = qobject_cast<SymbolEditor*>(page))
		{
			QPointer<QWidget> alive(page);
			if (!m_symbolEditors->confirmClose(editor) || !alive)	// T-144: Save / Discard / Cancel
				return;
		}
		if (page == m_reportView)
			m_reportView = nullptr;
		m_symbolEditors->forget(page);
		m_centre->removePage(page);
		page->deleteLater();
	}

	void MainWindow::splitPage(QWidget* page, Qt::Orientation orientation)
	{
		if (SheetView* from = qobject_cast<SheetView*>(page))
		{
			// A second view of the same place, in a new group beside the view's.
			SheetView* view = addView(from->block(), from->sheet(), from, from->instancePath(), orientation);
			updateTabs();
			activateView(*view);
			return;
		}
		// Another page (an editor) has one view: it moves into the new group.
		QTabWidget* group = m_centre->groupOf(page);
		const QString title = group ? plainText(group->tabText(group->indexOf(page))) : QString();
		m_centre->splitPage(page, title, group, orientation);
		m_centre->showPage(page);
		updateTabs();
	}

	QString MainWindow::tabTitle(const SheetView& view) const
	{
		const Project* project = view.project();
		const Definition* block = project ? project->definition(view.block()) : nullptr;
		if (!block)
			return tr("Sheet");
		QString name;
		int number = 0;
		for (const Sheet& sheet : block->sheets())
		{
			++number;
			if (sheet.id() == view.sheet())
			{
				name = sheet.name.isEmpty() ? tr("Sheet %1").arg(number) : sheet.name;
				break;
			}
		}
		if (block->id() == project->root)
			return name;
		// Below the root the short instance path goes first ("A1/A3 Stage / Sheet 1").
		const QString path = instancePathText(*project, view.instancePath());
		const QString blockName = localized(block->name, uiLanguage());
		return tr("%1 / %2").arg(path.isEmpty() ? blockName : path + QLatin1Char(' ') + blockName, name);
	}

	void MainWindow::updateTabs()
	{
		const bool closable = m_views.size() > 1;	// the last tab stays
		for (SheetView* view : m_views)
		{
			m_centre->setTitle(view, tabTitle(*view));
			m_centre->setClosable(view, closable);
		}
		for (const auto& [definition, editor] : m_appearanceTabs)
			if (const Definition* block = editor && m_hub ? m_session->context().project.definition(definition) : nullptr)	// no hub: closing
				m_centre->setTitle(editor, tr("Appearance: %1").arg(localized(block->name, uiLanguage())));
		if (m_hub)
			m_hub->refresh();
	}

	void MainWindow::followSession(const QString& id)
	{
		if (!m_view)
			return;
		const CommandContext& context = m_session->context();
		if (id == QLatin1String("file.open") || id == QLatin1String("file.new") || id == QLatin1String("file.close"))
		{
			resetViews();
			return;
		}
		// Undo and redo (later also view.open) move the session: show the place they moved to.
		if (!context.block.isNull() && context.project.definition(context.block)
			&& (m_view->block() != context.block || m_view->sheet() != context.sheet || m_view->instancePath() != context.instancePath))
			showLocation(context.block, context.sheet, context.instancePath);
	}

	void MainWindow::resetViews()
	{
		saveTabs();	// of the project before
		closeAppearanceEditors(true);
		if (m_reportView)
			closePage(m_reportView);	// T-157
		m_symbolEditors->closeAll();
		const CommandContext& context = m_session->context();
		m_tabsProject = context.project.id;
		// The first view goes to the new project's location before it becomes current (and writes it back).
		SheetView* first = m_views.front();
		first->setLocation(context.block, context.sheet, false, context.instancePath);
		setCurrentView(first);
		while (m_views.size() > 1)
			closeView(m_views.back());
		restoreTabs();
		for (SheetView* view : m_views)
			view->clearHistory();	// places of the project before
		updateTabs();
	}

	void MainWindow::saveTabs() const
	{
		if (!m_saveLayout || m_tabsProject.isNull())
			return;
		AppSettingsStore::OpenTabs open;
		for (const SheetView* view : m_views)
			if (!view->block().isNull())
			{
				if (view == m_view)
					open.current = int(open.tabs.size());
				open.tabs.emplace_back(view->block(), view->sheet());
			}
		if (!open.tabs.empty())
			AppSettingsStore::instance().setOpenTabs(m_tabsProject, open);
	}

	void MainWindow::restoreTabs()
	{
		const Project& project = m_session->context().project;
		if (!m_saveLayout || project.id.isNull())
			return;
		const AppSettingsStore::OpenTabs open = AppSettingsStore::instance().openTabs(project.id);
		bool first = true;
		SheetView* current = nullptr;
		for (std::size_t index = 0; index < open.tabs.size(); ++index)
		{
			const auto& [block, sheet] = open.tabs[index];
			const Definition* definition = project.definition(block);
			if (!definition || !definition->sheet(sheet) || definition->locked)
				continue;	// removed or locked since
			SheetView* view = m_view;
			if (first)
			{
				m_view->setLocation(block, sheet, true);
				m_session->setLocation(block, sheet, m_view->instancePath());	// the current view's location
				first = false;
			}
			else
				view = addView(block, sheet, nullptr);
			if (int(index) == open.current)
				current = view;
		}
		if (current && current != m_view)
			activateView(*current);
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
		const int count = m_pages ? m_pages->pageCount() : 0;
		if (count == 0)
			return -1;
		const int current = m_pages->currentIndex();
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
		if (!m_pages || index < 0 || index >= m_pages->pageCount())
			return false;
		const int count = m_pages->pageCount();
		const DocumentPage page = m_pages->pages()[std::size_t(index)];
		// A row chosen in the Pages panel keeps the focus there, so the keyboard can walk on.
		QPointer<QWidget> focus = QApplication::focusWidget();
		const bool keepFocus = focus && m_pages->isAncestorOf(focus);
		if (page.report)
		{
			if (!m_reportView)
			{
				m_reportView = new ReportPageView(*m_session, m_centre);
				m_reportView->addActions({ m_hub->action(QStringLiteral("view.firstPage")), m_hub->action(QStringLiteral("view.lastPage")) });
				connect(m_reportView, &ReportPageView::pageStep, this, [this](int step) {
					const int target = pageTarget(step);
					if (target >= 0)
						showDocumentPage(target);
				});
				addCentreTab(m_reportView, m_pages->title(index));
			}
			m_reportView->setPage(page, index + 1, count);
			m_centre->setTitle(m_reportView, m_pages->title(index));
			m_centre->showPage(m_reportView);
			setActivePage(m_reportView);
			m_reportView->setFocus(Qt::OtherFocusReason);
		}
		else
		{
			// The view that shows the sheet already, else the current sheet view moves there (one history step).
			SheetView* view = viewShowing(nullptr, page.block, page.sheet, {}, false);
			if (!view)
			{
				view = m_view;
				view->setLocation(page.block, page.sheet, true);
				m_session->setLocation(page.block, page.sheet, view->instancePath());	// the current view's location
				updateTabs();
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
		if (!m_pages)
			return;
		PagesPanel::Shown shown;
		if (m_reportView && m_activePage == m_reportView)
		{
			shown.report = m_reportView->reportName();
			shown.reportPage = m_reportView->page().reportPage;
		}
		else if (SheetView* view = qobject_cast<SheetView*>(m_activePage.data()))
		{
			shown.block = view->block();
			shown.sheet = view->sheet();
		}
		m_pages->setShown(shown);
	}

	void MainWindow::followPages()
	{
		// The report view shows its page as rebuilt (renamed sheets, another page count); a page that went closes it.
		if (m_reportView)
		{
			PagesPanel::Shown shown;
			shown.report = m_reportView->reportName();
			shown.reportPage = m_reportView->page().reportPage;
			const int index = m_pages->indexOf(shown);
			if (index < 0)
				closePage(m_reportView);
			else
			{
				m_reportView->setPage(m_pages->pages()[std::size_t(index)], index + 1, m_pages->pageCount());
				m_centre->setTitle(m_reportView, m_pages->title(index));
			}
		}
		updateShownPage();
		updatePageNumbers();
	}

	bool MainWindow::event(QEvent* event)
	{
		if (event->type() == QEvent::LayoutRequest)
			scheduleDockTitleBars();	// docks tabbed, untabbed or moved
		return QMainWindow::event(event);
	}

	void MainWindow::scheduleDockTitleBars()
	{
		if (m_dockTitleBarsPending || m_destroying)
			return;
		m_dockTitleBarsPending = true;
		QTimer::singleShot(0, this, [this]() {
			m_dockTitleBarsPending = false;
			if (m_destroying)
				return;
			if (QApplication::mouseButtons() != Qt::NoButton)
			{
				// A drag may be running (a tab dragged out, a dock moved): a new title bar would end it. Later.
				m_dockTitleBarsPending = true;
				QTimer::singleShot(kDockTitleRetryMs, this, [this]() {
					m_dockTitleBarsPending = false;
					scheduleDockTitleBars();
				});
				return;
			}
			updateDockTitleBars();
		});
	}

	bool MainWindow::dockTitleBarHidden(const QDockWidget& dock)
	{
		const QWidget* bar = dock.titleBarWidget();
		return bar && bar->objectName() == dock.objectName() + QStringLiteral(".noTitle");
	}

	void MainWindow::updateDockTitleBars()
	{
		if (m_destroying)
			return;
		for (const auto& [name, dock] : m_panels)
		{
			// Tabbed: docked with another shown dock in its tab group (only then do tabs show), or in a floating tab
			// group (GroupedDragging's group window, whose frame and tabs name it).
			bool tabbed = false;
			if (!dock->isFloating() && !dock->isHidden())
			{
				QWidget* group = dock->parentWidget();
				if (group && group != this && group->inherits("QDockWidgetGroupWindow"))
				{
					const QList<QDockWidget*> docks = group->findChildren<QDockWidget*>(Qt::FindDirectChildrenOnly);
					tabbed = std::count_if(docks.begin(), docks.end(), [](const QDockWidget* other) { return !other->isHidden(); }) > 1;
				}
				else
				{
					const QList<QDockWidget*> others = tabifiedDockWidgets(dock);
					tabbed = std::any_of(others.begin(), others.end(), [](const QDockWidget* other) { return !other->isHidden() && !other->isFloating(); });
				}
			}
			if (tabbed == dockTitleBarHidden(*dock))
				continue;
			QWidget* old = dock->titleBarWidget();
			if (tabbed)
			{
				QWidget* none = new QWidget(dock);
				none->setObjectName(dock->objectName() + QStringLiteral(".noTitle"));
				dock->setTitleBarWidget(none);
			}
			else
				dock->setTitleBarWidget(nullptr);	// the normal title bar
			delete old;
		}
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
		if (!m_pages || !m_session || m_destroying)
			return;
		const Project& project = m_session->context().project;
		for (SheetView* view : m_views)
		{
			int number = 0;
			int count = 0;
			// Only a sheet with paper shows a title block; the others do not make the pages rebuild.
			if (project.definition(view->block()) && sheetLayout(project, view->block(), view->sheet()).hasPaper())
			{
				PagesPanel::Shown shown;
				shown.block = view->block();
				shown.sheet = view->sheet();
				const int index = m_pages->indexOf(shown);
				if (index >= 0)
				{
					number = index + 1;
					count = m_pages->pageCount();
				}
			}
			view->setDocumentPage(number, count);
		}
	}
}
