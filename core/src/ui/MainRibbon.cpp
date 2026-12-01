// @file MainRibbon.cpp
// @brief MainRibbon: the main window's ribbon tabs and groups, the Block tab, the mode's tabs and the tab colours.
#include "ui/MainRibbon.h"
#include "commands/ProjectSession.h"
#include "model/Keys.h"
#include "ui/ActionHub.h"
#include "ui/AppTheme.h"
#include "ui/ComponentBrowser.h"
#include "ui/ExportTools.h"
#include "ui/FileWorkflow.h"
#include "ui/InsertTools.h"
#include "ui/LibraryTools.h"
#include "ui/RenumberDialog.h"
#include "ui/SheetFormatBox.h"
#include "ui/SheetToolSet.h"
#include "ui/SheetView.h"
#include "ui/SymbolEditors.h"
#include "RibbonWidget.h"
#include <QAction>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QToolBar>
#include <QToolButton>
#include <algorithm>
#include <utility>
#include <variant>

namespace CircuitSimulator
{
	MainRibbon::MainRibbon(QMainWindow& window, ProjectSession& session, ActionHub& hub, std::function<const SheetView*()> currentView)
		: m_window(window)
		, m_session(session)
		, m_hub(hub)
		, m_currentView(std::move(currentView))
	{
	}

	MainRibbon::~MainRibbon() = default;

	void MainRibbon::build(FileWorkflow& files, ComponentBrowser& browser, const SheetToolSet& tools, SymbolEditors& editors)
	{
		using namespace RibbonWidget;
		QToolBar* bar = new QToolBar(tr("Ribbon"), &m_window);
		bar->setObjectName("ribbon");
		bar->setMovable(false);
		bar->setFloatable(false);
		bar->toggleViewAction()->setVisible(false);	// no "hide the ribbon" in the toolbar context menu
		m_window.addToolBar(Qt::TopToolBarArea, bar);
		m_bar = bar;
		m_ribbon = new Ribbon(bar);	// tab colours: setTheme() (BUG-4)

		// 06 section 2, with the groups that have commands so far.
		RibbonTab* file = addTab(QStringLiteral("file"), tr("File"));
		RibbonButtonGroup* project = new RibbonButtonGroup(tr("Project"), file);
		addButtons(project, { "file.new", "file.open" });
		RibbonButton* recent = new RibbonButton(files.recentAction(), project);
		recent->setObjectName(QStringLiteral("ribbon.") + files.recentAction()->objectName());
		recent->setPopupMode(QToolButton::InstantPopup);
		// Open Example (T-146): the examples of the data folder, else the built-in ones (FileWorkflow).
		RibbonButton* example = new RibbonButton(files.exampleAction(), project);
		example->setObjectName(QStringLiteral("ribbon.") + files.exampleAction()->objectName());
		example->setPopupMode(QToolButton::InstantPopup);
		addButtons(project, { "file.save", "file.saveAs", "file.close" });
		// Output (06 section 2; T-110, T-120): Print, the Export and Export Reports dialogs, and the quick exports with
		// only a save prompt.
		new ExportTools(m_hub, &m_window);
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
		for (QAction* action : browser.recentActions())	// hidden while unused
		{
			RibbonButton* button = new RibbonButton(action, recentParts);
			button->setObjectName(QStringLiteral("ribbon.") + action->objectName());
			button->setVisible(action->isVisible());
			QObject::connect(action, &QAction::changed, button, [button, action]() { button->setVisible(action->isVisible()); });
		}
		// The Port parts go to the group "Block": in, out, bidirectional (T-077).
		std::vector<std::pair<int, QAction*>> ports;
		const Project* library = m_session.context().libraries.empty() ? nullptr : &m_session.context().libraries.front();
		for (const PlaceTool::PartAction& part : tools.partActions())
		{
			const Definition* definition = library ? library->definition(QUuid::fromString(part.action->objectName().mid(int(qstrlen("tool.place."))))) : nullptr;
			if (!definition || definition->behaviour != Keys::kPort)
				continue;
			const ParameterDecl* direction = definition->parameter(Keys::kDirection);
			const QString* value = direction ? std::get_if<QString>(&direction->defaultValue) : nullptr;
			ports.emplace_back(!value ? 3 : *value == Keys::kIn ? 0 : *value == Keys::kOut ? 1 : 2, part.action);
		}
		std::stable_sort(ports.begin(), ports.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
		if (m_hub.action(QStringLiteral("dialog.newPart")))	// T-119's New Part dialog, where the window has it
			addButtons(new RibbonButtonGroup(tr("Part"), m_insertTab), { "dialog.newPart" });
		RibbonButtonGroup* blocks = new RibbonButtonGroup(tr("Block"), m_insertTab);
		addButtons(blocks, { "block.new" });
		for (const auto& port : ports)
			(new RibbonButton(port.second, blocks))->setObjectName(QStringLiteral("ribbon.") + port.second->objectName());
		RibbonButtonGroup* sheetGroup = new RibbonButtonGroup(tr("Sheet"), m_insertTab);
		addButtons(sheetGroup, { "sheet.add" });
		m_sheetFormat = new SheetFormatBox(m_hub, sheetGroup);	// T-128: the current sheet's format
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
		if (QAction* action = m_hub.action(QStringLiteral("view.panel.scope")))
			(new RibbonButton(action, scope))->setObjectName(QStringLiteral("ribbon.simulation.view.panel.scope"));
		addButtons(scope, { "scope.clear", "scope.export" });
		// T-177: the Phasors panel's switch (named apart from View > Panels) and its export.
		RibbonButtonGroup* measuring = new RibbonButtonGroup(tr("Measuring"), m_simulationTab);
		if (QAction* action = m_hub.action(QStringLiteral("view.panel.phasor")))
			(new RibbonButton(action, measuring))->setObjectName(QStringLiteral("ribbon.simulation.view.panel.phasor"));
		addButtons(measuring, { "phasor.export" });
		addButtons(new RibbonButtonGroup(tr("Check"), m_simulationTab), { "erc.run" });
		// The same overlay switches as in the View tab; the object names keep the tab apart.
		RibbonButtonGroup* overlays = new RibbonButtonGroup(tr("Overlays"), m_simulationTab);
		for (const char* id : { "view.toggleFlow", "view.toggleLegend" })
			if (QAction* action = m_hub.action(QString::fromLatin1(id)))
				(new RibbonButton(action, overlays))->setObjectName(QStringLiteral("ribbon.simulation.") + QString::fromLatin1(id));

		// Tools (T-083): Library group: open (a second process), export, update (LibraryTools: the dialog first, T-084).
		RibbonTab* toolsTab = addTab(QStringLiteral("tools"), tr("Tools"));
		RibbonButtonGroup* libraryGroup = new RibbonButtonGroup(tr("Library"), toolsTab);
		new LibraryTools(m_hub, &m_window);
		addButtons(libraryGroup, { "library.open", "library.export", "library.update" });
		RenumberDialog::install(m_hub, &m_window, toolsTab);	// T-117: Devices group, Renumber (dialog.renumber)
		// Automation (T-206): the Scripts and Tests panels and Run All Tests (test.runAll, in the Tests panel).
		RibbonButtonGroup* automation = new RibbonButtonGroup(tr("Automation"), toolsTab);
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
		editors.setRibbonTab(m_ribbon, symbol, m_bar);
	}

	void MainRibbon::addThemeGroup(AppTheme& theme)
	{
		using namespace RibbonWidget;
		if (RibbonTab* view = m_window.findChild<RibbonTab*>(QStringLiteral("ribbon.tab.view")))
		{
			RibbonButtonGroup* group = new RibbonButtonGroup(tr("Theme"), view);
			for (QAction* action : createThemeActions(m_hub, theme, &m_window))
				(new RibbonButton(action, group))->setObjectName(QStringLiteral("ribbon.") + action->objectName());
		}
		m_libraryStyle = m_ribbon->getTabWidget()->styleSheet();
	}

	void MainRibbon::setTheme(Theme::Kind kind)
	{
		// RibbonWidget paints unselected tabs white and hovered ones light blue, so with a dark palette their
		// (white) titles vanish; the selected tab and the borders keep the palette of the ribbon's creation (BUG-4).
		// Until the library takes the colours from the palette: the window colour, the palette's highlight when
		// hovered, its mid colour for the borders; set again on every theme switch.
		const QPalette colours = AppTheme::palette(kind);
		m_ribbon->getTabWidget()->setStyleSheet(m_libraryStyle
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
	}

	void MainRibbon::setSimulating(bool simulating)
	{
		m_ribbon->setTabVisible(m_homeTab, !simulating);
		m_ribbon->setTabVisible(m_insertTab, !simulating);
		if (simulating)
			m_ribbon->setCurrentTab(m_simulationTab);
	}

	void MainRibbon::updateBlockTab()
	{
		const SheetView* view = m_currentView();
		if (!m_blockTab || !view)
			return;
		const Project* project = view->project();
		const Definition* block = project ? project->definition(view->block()) : nullptr;
		const bool visible = !m_session.context().simulating() && block && block->kind() == Definition::Kind::Block && block->id() != project->root;
		if (m_ribbon->isTabVisible(m_blockTab) != visible)
		{
			m_ribbon->setTabVisible(m_blockTab, visible);
			m_hub.refresh();
		}
	}

	bool MainRibbon::blockTabVisible() const
	{
		return m_ribbon && m_blockTab && m_ribbon->isTabVisible(m_blockTab);
	}

	void MainRibbon::deleteSheetFormat()
	{
		delete m_sheetFormat;
		m_sheetFormat = nullptr;
	}

	RibbonWidget::RibbonTab* MainRibbon::addTab(const QString& name, const QString& title)
	{
		RibbonWidget::RibbonTab* tab = new RibbonWidget::RibbonTab(title, QString(), m_ribbon);
		tab->setObjectName(QStringLiteral("ribbon.tab.") + name);
		return tab;
	}

	void MainRibbon::addButtons(RibbonWidget::RibbonButtonGroup* group, const QStringList& ids)
	{
		for (const QString& id : ids)
			if (QAction* action = m_hub.action(id))
				(new RibbonWidget::RibbonButton(action, group))->setObjectName(QStringLiteral("ribbon.") + id);
	}
}
