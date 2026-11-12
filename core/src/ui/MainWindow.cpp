// @file MainWindow.cpp
// @brief MainWindow: window commands, panels, ribbon on the action hub, session wiring, mode status and title.
#include "ui/MainWindow.h"
#include "ui/AboutDialog.h"
#include "ui/SheetView.h"
#include "RibbonWidget.h"
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLocale>
#include <QStatusBar>
#include <QToolBar>
#include <tuple>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kMessageTimeout = 15000;	// ms a failure stays in the status bar
		constexpr int kShownFindings = 3;		// ERC lines shown in the status bar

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
		m_operateTool = std::make_unique<OperateTool>(*m_session);

		m_view = new SheetView(1, this);
		m_view->setSession(m_session);
		setCentralWidget(m_view);

		addPanel(QStringLiteral("library"), tr("Library"), Qt::LeftDockWidgetArea);
		addPanel(QStringLiteral("properties"), tr("Properties"), Qt::RightDockWidgetArea);
		addPanel(QStringLiteral("messages"), tr("Messages"), Qt::BottomDockWidgetArea);
		addWindowCommands();
		m_hub = new ActionHub(*m_session, this);
		setUpActions();
		createRibbon();
		m_selectTool = std::make_unique<SelectTool>(*m_hub);
		connect(m_view, &SheetView::statusHintChanged, this, [this](const QString& hint) { statusBar()->showMessage(hint); });
		m_view->setTool(m_selectTool.get());

		m_modeLabel = new QLabel(this);
		m_modeLabel->setObjectName("statusBar.mode");
		statusBar()->addPermanentWidget(m_modeLabel);

		connect(m_session, &ProjectSession::modeChanged, this, [this]() { updateMode(); });
		connect(m_session, &ProjectSession::commandFinished, this, [this]() { updateMode(); });	// pause, open
		connect(m_session, &ProjectSession::documentChanged, this, [this]() { updateTitle(); });
		connect(m_session, &ProjectSession::cleanChanged, this, [this](bool clean) { setWindowModified(!clean); });
		connect(m_hub, &ActionHub::commandFailed, this, [this](const QString& id, const CommandResult& result) {
			QAction* failed = m_hub->action(id);
			showFailure(tr("%1 failed").arg(failed ? failed->text() : id), result);
		});
		updateMode();
		updateTitle();
		statusBar()->showMessage(tr("Open a project, or an example from the File tab."));
	}

	MainWindow::~MainWindow()
	{
		m_view->setTool(nullptr);	// the operate tool goes before the view
		// The hub's conditions read the session, which as the first child is deleted first; panels hidden while
		// being deleted must not refresh it then.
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

		registry.add({ QStringLiteral("view.fit"), QStringLiteral("Fits the sheet into the view."), {}, anyMode, QStringLiteral("Fit"),
					   QKeySequence(Qt::Key_F), iconPath("view.fit") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_view->fit();
						 return success();
					 });
		registry.add({ QStringLiteral("view.zoomIn"), QStringLiteral("Zooms in around the centre of the view."), {}, anyMode, QStringLiteral("Zoom In"),
					   QKeySequence(QKeySequence::ZoomIn), iconPath("view.zoomIn") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_view->setZoom(m_view->zoom() * SheetView::kWheelFactor, QPointF(m_view->width(), m_view->height()) / 2);
						 return success();
					 });
		registry.add({ QStringLiteral("view.zoomOut"), QStringLiteral("Zooms out around the centre of the view."), {}, anyMode, QStringLiteral("Zoom Out"),
					   QKeySequence(QKeySequence::ZoomOut), iconPath("view.zoomOut") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_view->setZoom(m_view->zoom() / SheetView::kWheelFactor, QPointF(m_view->width(), m_view->height()) / 2);
						 return success();
					 });
		// The overlay switches of the sheet view (view.toggleFlow with key C, view.toggleLegend).
		addSheetViewCommands(registry, [this]() { return m_view; });

		// English source texts; the action hub translates the titles.
		const std::pair<const char*, const char*> panels[] = { { "library", "Library" }, { "properties", "Properties" }, { "messages", "Messages" } };
		for (const auto& [name, title] : panels)
		{
			QDockWidget* dock = m_panels.at(QString::fromLatin1(name));
			const QString id = QStringLiteral("view.panel.") + QString::fromLatin1(name);
			registry.add({ id, QStringLiteral("Shows or hides the %1 panel; without `visible` it toggles.").arg(QString::fromLatin1(title)),
						   { { QStringLiteral("visible"), Type::Bool, false, QStringLiteral("default: the opposite of now") } }, anyMode,
						   QString::fromLatin1(title), {}, iconPath(qPrintable(id)) },
						 {}, [dock](CommandContext&, const QVariantMap& args) {
							 dock->setVisible(args.value(QStringLiteral("visible"), dock->isHidden()).toBool());
							 return success();
						 });
		}

		registry.add({ QStringLiteral("tool.select"), QStringLiteral("Selects and moves parts and wires."), {}, CommandFlag::EditMode, QStringLiteral("Select"),
					   QKeySequence(Qt::Key_V), iconPath("tool.select") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 m_view->setTool(m_selectTool.get());
						 return success();
					 });
		// The other tools come with T-042 (wire) and T-043 (bind); until then they are disabled.
		const std::tuple<const char*, const char*, const char*, Qt::Key> tools[] = {
			{ "tool.wire", "Wire", "Draws wires.", Qt::Key_W },
			{ "tool.bind", "Bind", "Binds contacts to a device.", Qt::Key_B },
		};
		for (const auto& [id, title, description, key] : tools)
			registry.add({ QString::fromLatin1(id), QString::fromLatin1(description), {}, CommandFlag::EditMode, QString::fromLatin1(title), QKeySequence(key),
						   iconPath(id) },
						 [](const CommandContext&) { return false; }, [](CommandContext&, const QVariantMap&) { return success(); });

		registry.add({ QStringLiteral("help.about"), QStringLiteral("Shows the version and the licences."), {}, anyMode, QStringLiteral("About"), {},
					   iconPath("help.about") },
					 {}, [this](CommandContext&, const QVariantMap&) {
						 AboutDialog about(this);
						 about.exec();
						 return success();
					 });
	}

	void MainWindow::setUpActions()
	{
		const auto projectOpen = [this]() { return !m_session->context().project.root.isNull(); };
		const auto hasSelection = [this]() { return !m_session->context().selection.empty(); };
		const auto runner = [this]() { return m_session->context().runner.get(); };

		m_hub->setHandler(QStringLiteral("file.open"), [this](bool) { openWithDialog(); });
		m_hub->setHandler(QStringLiteral("file.save"), [this](bool) { save(); });
		m_hub->setEnabledCondition(QStringLiteral("file.save"), projectOpen);
		for (const char* id : { "edit.rotate", "edit.mirror", "edit.delete" })
			m_hub->setEnabledCondition(QString::fromLatin1(id), hasSelection);
		m_hub->setEnabledCondition(QStringLiteral("sim.start"), projectOpen);
		m_hub->setEnabledCondition(QStringLiteral("erc.run"), projectOpen);
		m_hub->setHandler(QStringLiteral("erc.run"), [this](bool) { check(); });
		// Pause is a toggle; only a threaded run can run on (sim.notThreaded).
		m_hub->setEnabledCondition(QStringLiteral("sim.pause"), [runner]() { return runner() && runner()->threaded(); });
		m_hub->setCheckedState(QStringLiteral("sim.pause"), [runner]() { return runner() && runner()->threaded() && !runner()->running(); });
		m_hub->setHandler(QStringLiteral("sim.pause"), [this](bool paused) { m_hub->run(QStringLiteral("sim.pause"), { { "paused", paused } }); });
		m_hub->setEnabledCondition(QStringLiteral("sim.step"), [runner]() { return runner() && !runner()->running(); });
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

		// Shortcuts work while the ribbon tab of a button is hidden or another one is current.
		addActions(m_hub->actions());

		// The examples are not commands (T-053 makes them "open as untitled copy").
		const QIcon example = ActionHub::iconFor(iconPath("file.example"));
		m_latch = new QAction(example, tr("Latch"), this);
		m_latch->setObjectName("file.example.latch");
		m_latch->setToolTip(tr("Open the example: self-holding circuit with a delayed lamp"));
		connect(m_latch, &QAction::triggered, this, [this]() { openProject(QStringLiteral(":/examples/latch.csim")); });
		m_starDelta = new QAction(example, tr("Star-delta"), this);
		m_starDelta->setObjectName("file.example.stardelta");
		m_starDelta->setToolTip(tr("Open the example: star-delta starter"));
		connect(m_starDelta, &QAction::triggered, this, [this]() { openProject(QStringLiteral(":/examples/stardelta.csim")); });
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
		m_ribbon = new Ribbon(bar);
		// RibbonWidget paints unselected tabs white and hovered ones light blue, so with a dark palette their
		// (white) titles vanish (BUG-4). Until the library takes the colours from the palette: the window colour,
		// and the palette's highlight when hovered.
		const QPalette colours = QApplication::palette();
		m_ribbon->getTabWidget()->setStyleSheet(m_ribbon->getTabWidget()->styleSheet()
			+ QStringLiteral("QTabBar::tab:!selected { background-color: %1; } QTabBar::tab:!selected:hover { background-color: %2; }")
				  .arg(colours.color(QPalette::Window).name(), colours.color(QPalette::Highlight).name()));

		// 06 section 2, with the groups that have commands so far.
		RibbonTab* file = addTab(QStringLiteral("file"), tr("File"));
		addButtons(new RibbonButtonGroup(tr("Project"), file), { "file.open", "file.save" });
		RibbonButtonGroup* examples = new RibbonButtonGroup(tr("Examples"), file);
		for (QAction* example : { m_latch, m_starDelta })
			(new RibbonButton(example, examples))->setObjectName(QStringLiteral("ribbon.") + example->objectName());
		addButtons(new RibbonButtonGroup(tr("Help"), file), { "help.about" });

		m_homeTab = addTab(QStringLiteral("home"), tr("Home"));
		addButtons(new RibbonButtonGroup(tr("Clipboard"), m_homeTab), { "edit.delete" });
		addButtons(new RibbonButtonGroup(tr("History"), m_homeTab), { "edit.undo", "edit.redo" });
		addButtons(new RibbonButtonGroup(tr("Tools"), m_homeTab), { "tool.select", "tool.wire", "tool.bind" });
		addButtons(new RibbonButtonGroup(tr("Arrange"), m_homeTab), { "edit.rotate", "edit.mirror" });

		m_insertTab = addTab(QStringLiteral("insert"), tr("Insert"));	// parts come with the library panel (T-044)

		RibbonTab* view = addTab(QStringLiteral("view"), tr("View"));
		addButtons(new RibbonButtonGroup(tr("Zoom"), view), { "view.fit", "view.zoomIn", "view.zoomOut" });
		addButtons(new RibbonButtonGroup(tr("Show"), view), { "view.toggleFlow", "view.toggleLegend" });
		addButtons(new RibbonButtonGroup(tr("Panels"), view), { "view.panel.library", "view.panel.properties", "view.panel.messages" });

		m_simulationTab = addTab(QStringLiteral("simulation"), tr("Simulation"));
		addButtons(new RibbonButtonGroup(tr("Run"), m_simulationTab), { "sim.start", "sim.stop", "sim.pause", "sim.step" });
		addButtons(new RibbonButtonGroup(tr("Check"), m_simulationTab), { "erc.run" });
		// The same overlay switches as in the View tab; the object names keep the tab apart.
		RibbonButtonGroup* overlays = new RibbonButtonGroup(tr("Overlays"), m_simulationTab);
		for (const char* id : { "view.toggleFlow", "view.toggleLegend" })
			if (QAction* action = m_hub->action(QString::fromLatin1(id)))
				(new RibbonButton(action, overlays))->setObjectName(QStringLiteral("ribbon.simulation.") + QString::fromLatin1(id));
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

	bool MainWindow::openProject(const QString& path)
	{
		const CommandResult result = m_session->run(QStringLiteral("file.open"), { { "path", path } });
		if (!result.ok)
		{
			showFailure(tr("Could not open %1").arg(QDir::toNativeSeparators(path)), result);
			return false;
		}
		m_view->setSession(m_session);	// fits the new sheet, also when the view has no size yet
		statusBar()->showMessage(tr("Opened %1. Press Space or Start to simulate.").arg(QFileInfo(path).fileName()), kMessageTimeout);
		return true;
	}

	void MainWindow::openWithDialog()
	{
		const QString path = QFileDialog::getOpenFileName(this, tr("Open Project"), QFileInfo(m_session->context().path).absolutePath(),
														  tr("Circuit projects (*.csim);;All files (*)"));
		if (!path.isEmpty())
			openProject(path);
	}

	void MainWindow::save()
	{
		// A project that was never saved, or one opened from the resources (an example), asks for a file first.
		QVariantMap arguments;
		const QString current = m_session->context().path;
		if (current.isEmpty() || current.startsWith(QLatin1Char(':')))
		{
			const QString path = QFileDialog::getSaveFileName(this, tr("Save Project"), QString(), tr("Circuit projects (*.csim)"));
			if (path.isEmpty())
				return;
			arguments.insert(QStringLiteral("path"), path);
		}
		if (m_hub->run(QStringLiteral("file.save"), arguments).ok)
			statusBar()->showMessage(tr("Saved %1.").arg(QDir::toNativeSeparators(m_session->context().path)), kMessageTimeout);
	}

	void MainWindow::check()
	{
		// Until the Messages panel shows them (T-047): the count and the first lines in the status bar.
		const CommandResult result = m_hub->run(QStringLiteral("erc.run"));
		if (!result.ok)
			return;
		const QStringList lines = result.data.toStringList();
		if (lines.isEmpty())
			statusBar()->showMessage(tr("Check: no problems found."), kMessageTimeout);
		else
			statusBar()->showMessage(tr("Check: %n problem(s): %1", nullptr, int(lines.size())).arg(lines.mid(0, kShownFindings).join(QStringLiteral("; "))),
									 kMessageTimeout);
	}

	void MainWindow::updateMode()
	{
		const CommandContext& context = m_session->context();
		const bool simulating = context.simulating();
		const bool paused = simulating && context.runner->threaded() && !context.runner->running();

		if (simulating)
			m_view->setTool(m_operateTool.get());
		else if (&m_view->tool() == m_operateTool.get())
			m_view->setTool(m_selectTool.get());
		const bool canOpen = m_session->isEnabled(QStringLiteral("file.open"));
		m_latch->setEnabled(canOpen);
		m_starDelta->setEnabled(canOpen);
		m_ribbon->setTabVisible(m_homeTab, !simulating);
		m_ribbon->setTabVisible(m_insertTab, !simulating);
		if (simulating)
			m_ribbon->setCurrentTab(m_simulationTab);
		m_modeLabel->setText(!simulating ? tr("Edit") : paused ? tr("Simulation (paused)") : tr("Simulation"));
	}

	void MainWindow::updateTitle()
	{
		const CommandContext& context = m_session->context();
		const Definition* root = context.project.definition(context.project.root);
		QString name = root ? localized(root->name, QLocale().name().section(QLatin1Char('_'), 0, 0)) : QString();
		if (name.isEmpty() && !context.path.isEmpty())
			name = QFileInfo(context.path).completeBaseName();
		// "[*]" shows the modified mark (setWindowModified).
		setWindowTitle(name.isEmpty() ? tr("Circuit Simulator") : tr("%1[*] - Circuit Simulator").arg(name));
	}

	void MainWindow::showFailure(const QString& what, const CommandResult& result)
	{
		QStringList lines;
		for (const Diagnostic& diagnostic : result.diagnostics)
			lines.append(diagnosticLine(diagnostic));
		statusBar()->showMessage(lines.isEmpty() ? what : what + QStringLiteral(": ") + lines.join(QStringLiteral("; ")), kMessageTimeout);
	}
}
