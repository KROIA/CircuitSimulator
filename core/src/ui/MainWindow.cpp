// @file MainWindow.cpp
// @brief MainWindow: ribbon, sheet view, session wiring, mode status and title.
#include "ui/MainWindow.h"
#include "ui/SheetView.h"
#include "RibbonWidget.h"
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLocale>
#include <QStatusBar>
#include <QStyle>
#include <QToolBar>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kMessageTimeout = 15000;	// ms a failure stays in the status bar

		// The command's icon file once it exists (T-040), until then a standard icon of the style.
		QIcon commandIcon(const ProjectSession& session, const QString& id, const QStyle& style, QStyle::StandardPixmap fallback)
		{
			const CommandInfo* info = session.registry().info(id);
			if (info && !info->icon.isEmpty() && QFile::exists(info->icon))
				return QIcon(info->icon);
			return style.standardIcon(fallback);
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

		createRibbon();

		m_modeLabel = new QLabel(this);
		m_modeLabel->setObjectName("statusBar.mode");
		statusBar()->addPermanentWidget(m_modeLabel);

		connect(m_session, &ProjectSession::modeChanged, this, [this]() { updateMode(); });
		connect(m_session, &ProjectSession::documentChanged, this, [this]() { updateTitle(); });
		connect(m_session, &ProjectSession::cleanChanged, this, [this](bool clean) { setWindowModified(!clean); });
		updateMode();
		updateTitle();
		statusBar()->showMessage(tr("Open a project, or an example from the File tab."));
	}

	MainWindow::~MainWindow()
	{
		m_view->setTool(nullptr);	// the operate tool goes before the view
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
		// (white) titles vanish. Until the library takes the colours from the palette: the window colour, and
		// the palette's highlight when hovered.
		const QPalette colours = QApplication::palette();
		m_ribbon->getTabWidget()->setStyleSheet(m_ribbon->getTabWidget()->styleSheet()
			+ QStringLiteral("QTabBar::tab:!selected { background-color: %1; } QTabBar::tab:!selected:hover { background-color: %2; }")
				  .arg(colours.color(QPalette::Window).name(), colours.color(QPalette::Highlight).name()));

		auto makeAction = [this](const QString& name, const QString& text, const QIcon& icon) {
			QAction* action = new QAction(icon, text, this);
			action->setObjectName(name);
			return action;
		};
		auto makeButton = [](QAction* action, RibbonButtonGroup* group) {
			RibbonButton* button = new RibbonButton(action, group);
			button->setObjectName(QStringLiteral("ribbon.") + action->objectName());
			return button;
		};
		const QStyle& look = *style();

		m_fileTab = new RibbonTab(tr("File"), QString(), m_ribbon);
		m_fileTab->setObjectName("ribbon.tab.file");
		RibbonButtonGroup* project = new RibbonButtonGroup(tr("Project"), m_fileTab);
		m_open = makeAction("file.open", tr("Open"), commandIcon(*m_session, "file.open", look, QStyle::SP_DialogOpenButton));
		m_open->setShortcut(QKeySequence::Open);
		m_open->setToolTip(tr("Open a project file"));
		connect(m_open, &QAction::triggered, this, &MainWindow::openWithDialog);
		makeButton(m_open, project);

		RibbonButtonGroup* examples = new RibbonButtonGroup(tr("Examples"), m_fileTab);
		m_latch = makeAction("file.example.latch", tr("Latch"), look.standardIcon(QStyle::SP_FileIcon));
		m_latch->setToolTip(tr("Open the example: self-holding circuit with a delayed lamp"));
		connect(m_latch, &QAction::triggered, this, [this]() { openProject(QStringLiteral(":/examples/latch.csim")); });
		makeButton(m_latch, examples);
		m_starDelta = makeAction("file.example.stardelta", tr("Star-delta"), look.standardIcon(QStyle::SP_FileIcon));
		m_starDelta->setToolTip(tr("Open the example: star-delta starter"));
		connect(m_starDelta, &QAction::triggered, this, [this]() { openProject(QStringLiteral(":/examples/stardelta.csim")); });
		makeButton(m_starDelta, examples);

		m_simulationTab = new RibbonTab(tr("Simulation"), QString(), m_ribbon);
		m_simulationTab->setObjectName("ribbon.tab.simulation");
		RibbonButtonGroup* run = new RibbonButtonGroup(tr("Run"), m_simulationTab);
		m_startStop = makeAction("sim.start", tr("Start"), commandIcon(*m_session, "sim.start", look, QStyle::SP_MediaPlay));
		m_startStop->setShortcut(Qt::Key_Space);
		connect(m_startStop, &QAction::triggered, this, &MainWindow::startStop);
		makeButton(m_startStop, run);
		m_pause = makeAction("sim.pause", tr("Pause"), commandIcon(*m_session, "sim.pause", look, QStyle::SP_MediaPause));
		m_pause->setCheckable(true);
		m_pause->setToolTip(tr("Pause or resume the simulation"));
		connect(m_pause, &QAction::triggered, this, &MainWindow::setPaused);
		makeButton(m_pause, run);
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

	void MainWindow::startStop()
	{
		const bool simulating = m_session->context().simulating();
		const CommandResult result = m_session->run(simulating ? QStringLiteral("sim.stop") : QStringLiteral("sim.start"));
		if (!result.ok)
			showFailure(simulating ? tr("Could not stop the simulation") : tr("Could not start the simulation"), result);
	}

	void MainWindow::setPaused(bool paused)
	{
		const CommandResult result = m_session->run(QStringLiteral("sim.pause"), { { "paused", paused } });
		if (!result.ok)
			showFailure(paused ? tr("Could not pause the simulation") : tr("Could not resume the simulation"), result);
		updateMode();
	}

	void MainWindow::updateMode()
	{
		const CommandContext& context = m_session->context();
		const bool simulating = context.simulating();
		const bool paused = simulating && context.runner->threaded() && !context.runner->running();

		m_view->setTool(simulating ? m_operateTool.get() : nullptr);
		m_open->setEnabled(m_session->isEnabled(QStringLiteral("file.open")));
		m_latch->setEnabled(m_open->isEnabled());
		m_starDelta->setEnabled(m_open->isEnabled());
		m_startStop->setEnabled(simulating || !context.project.root.isNull());
		m_startStop->setText(simulating ? tr("Stop") : tr("Start"));
		m_startStop->setToolTip(simulating ? tr("Stop the simulation and return to editing") : tr("Compile the project and start the simulation"));
		m_startStop->setIcon(simulating ? commandIcon(*m_session, "sim.stop", *style(), QStyle::SP_MediaStop)
										: commandIcon(*m_session, "sim.start", *style(), QStyle::SP_MediaPlay));
		m_pause->setEnabled(simulating && context.runner->threaded());
		m_pause->setChecked(paused);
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
		updateMode();	// file.open enables Start
	}

	void MainWindow::showFailure(const QString& what, const CommandResult& result)
	{
		QStringList lines;
		for (const Diagnostic& diagnostic : result.diagnostics)
			lines.append(diagnosticLine(diagnostic));
		statusBar()->showMessage(lines.isEmpty() ? what : what + QStringLiteral(": ") + lines.join(QStringLiteral("; ")), kMessageTimeout);
	}
}
