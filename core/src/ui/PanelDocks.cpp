// @file PanelDocks.cpp
// @brief PanelDocks: the main window's docks, their commands, the Properties stack, the layout and the dock title bars.
#include "ui/PanelDocks.h"
#include "commands/ProjectSession.h"
#include "ui/ActionHub.h"
#include "ui/AppSettingsStore.h"
#include "ui/ComponentBrowser.h"
#include "ui/MessagesPanel.h"
#include "ui/PagesPanel.h"
#include "ui/PhasorPanel.h"
#include "ui/ProjectNavigator.h"
#include "ui/PropertiesPanel.h"
#include "ui/ScopePanel.h"
#include "ui/ScriptsPanel.h"
#include "ui/TestsPanel.h"
#include <QAbstractItemView>
#include <QApplication>
#include <QDockWidget>
#include <QLabel>
#include <QMainWindow>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		constexpr int kDockTitleRetryMs = 100;	// a dock title bar update waits for the mouse buttons' release (T-167)

		QString iconPath(const char* id)
		{
			return QStringLiteral(":/icons/commands/") + QString::fromLatin1(id) + QStringLiteral(".svg");
		}
	}

	PanelDocks::PanelDocks(QMainWindow& window, ProjectSession& session)
		: m_window(window)
		, m_session(session)
	{
		addPanel(QStringLiteral("library"), tr("Component Browser"), Qt::LeftDockWidgetArea);	// T-127: the component browser
		addPanel(QStringLiteral("properties"), tr("Properties"), Qt::RightDockWidgetArea);
		addPanel(QStringLiteral("messages"), tr("Messages"), Qt::BottomDockWidgetArea);
		QDockWidget* properties = m_panels.at(QStringLiteral("properties"));
		delete properties->widget();
		// T-143: a stack, so the dock can show a symbol editor's pages instead (showPropertiesPage).
		m_propertiesStack = new QStackedWidget(properties);
		m_propertiesStack->setObjectName(QStringLiteral("properties.stack"));
		m_properties = new PropertiesPanel(session, m_propertiesStack);
		m_propertiesStack->addWidget(m_properties);
		properties->setWidget(m_propertiesStack);
		QDockWidget* messagesDock = m_panels.at(QStringLiteral("messages"));
		delete messagesDock->widget();
		m_messages = new MessagesPanel(session, messagesDock);
		messagesDock->setWidget(m_messages);
	}

	PanelDocks::~PanelDocks() = default;

	void PanelDocks::addPanel(const QString& name, const QString& title, Qt::DockWidgetArea area)
	{
		// Placeholders until their content comes (Library T-044, Properties T-045, Messages T-047); hidden at start.
		QDockWidget* dock = new QDockWidget(title, &m_window);
		dock->setObjectName(QStringLiteral("dock.") + name);
		QLabel* placeholder = new QLabel(tr("This panel is not available yet."), dock);
		placeholder->setAlignment(Qt::AlignCenter);
		placeholder->setEnabled(false);
		dock->setWidget(placeholder);
		m_window.addDockWidget(area, dock);
		dock->hide();
		m_panels.emplace(name, dock);
	}

	void PanelDocks::addHubPanels(ActionHub& hub)
	{
		QDockWidget* libraryDock = m_panels.at(QStringLiteral("library"));
		delete libraryDock->widget();
		m_library = new ComponentBrowser(hub, libraryDock);
		libraryDock->setWidget(m_library);
		// Pages (T-157): the document's pages, a tab of the component browser's dock area (T-159), before the Project
		// panel joins it: Component Browser, Pages, Project. Every dock area shows its tabs above the docks.
		m_window.setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
		// T-167: tabbed docks have no title bar, so a dock leaves its tab group by dragging its tab out, which takes
		// GroupedDragging (without it a tab drag only reorders).
		m_window.setDockOptions(m_window.dockOptions() | QMainWindow::GroupedDragging);
		QDockWidget* pagesDock = new QDockWidget(tr("Pages"), &m_window);
		pagesDock->setObjectName(QStringLiteral("dock.pages"));
		m_pages = new PagesPanel(hub, pagesDock);
		pagesDock->setWidget(m_pages);
		m_window.addDockWidget(Qt::LeftDockWidgetArea, pagesDock);
		m_window.tabifyDockWidget(libraryDock, pagesDock);
		pagesDock->hide();	// like the other panels at start; the default layout shows it
		m_panels.emplace(QStringLiteral("pages"), pagesDock);
		addPanelCommand("pages", QT_TRANSLATE_NOOP("Commands", "Pages"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Pages panel, the list of the document's pages; without `visible` it toggles."));
		// Scope (T-173): the timing diagram of chosen signals, a tab of the Messages panel's dock area; hidden at start,
		// it shows when a signal is added (scope.add).
		QDockWidget* messagesDock = m_panels.at(QStringLiteral("messages"));
		QDockWidget* scopeDock = new QDockWidget(tr("Scope"), &m_window);
		scopeDock->setObjectName(QStringLiteral("dock.scope"));
		m_scope = new ScopePanel(hub, scopeDock);
		scopeDock->setWidget(m_scope);
		m_window.addDockWidget(Qt::BottomDockWidgetArea, scopeDock);
		m_window.tabifyDockWidget(messagesDock, scopeDock);
		scopeDock->hide();
		m_panels.emplace(QStringLiteral("scope"), scopeDock);
		addPanelCommand("scope", QT_TRANSLATE_NOOP("Commands", "Scope"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Scope panel, the timing diagram of chosen signals; without `visible` it toggles."));
		// Scripts and Tests (T-206, Tools > Automation): the macro editor and the scenario tests, tabs of the Messages
		// panel's dock area; hidden at start. The macro methods are installed on first use (I-058).
		QDockWidget* scriptsDock = new QDockWidget(tr("Scripts"), &m_window);
		scriptsDock->setObjectName(QStringLiteral("dock.scripts"));
		m_scripts = new ScriptsPanel(m_session, scriptsDock);
		scriptsDock->setWidget(m_scripts);
		m_window.addDockWidget(Qt::BottomDockWidgetArea, scriptsDock);
		m_window.tabifyDockWidget(messagesDock, scriptsDock);
		scriptsDock->hide();
		m_panels.emplace(QStringLiteral("scripts"), scriptsDock);
		addPanelCommand("scripts", QT_TRANSLATE_NOOP("Commands", "Scripts"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Scripts panel, the editor of macros that run on the open project; without `visible` it toggles."));
		QDockWidget* testsDock = new QDockWidget(tr("Tests"), &m_window);
		testsDock->setObjectName(QStringLiteral("dock.tests"));
		m_tests = new TestsPanel(m_session, testsDock);
		testsDock->setWidget(m_tests);
		m_window.addDockWidget(Qt::BottomDockWidgetArea, testsDock);
		m_window.tabifyDockWidget(messagesDock, testsDock);
		testsDock->hide();
		m_panels.emplace(QStringLiteral("tests"), testsDock);
		addPanelCommand("tests", QT_TRANSLATE_NOOP("Commands", "Tests"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Tests panel, the project's scenario tests and their results; without `visible` it toggles."));
		// Phasors (T-177): the phasor diagram of the selected part or wire while simulating, a tab of the Properties
		// panel's dock area; hidden at start. It joins the Properties panel on its first show (unless a saved layout
		// placed it): a tab group holding only hidden docks would give the Properties panel a narrower first width.
		QDockWidget* properties = m_panels.at(QStringLiteral("properties"));
		QDockWidget* phasorDock = new QDockWidget(tr("Phasors"), &m_window);
		phasorDock->setObjectName(QStringLiteral("dock.phasor"));
		m_phasor = new PhasorPanel(hub, phasorDock);
		phasorDock->setWidget(m_phasor);
		m_window.addDockWidget(Qt::RightDockWidgetArea, phasorDock);
		phasorDock->hide();
		connect(phasorDock, &QDockWidget::visibilityChanged, this, [this, properties, phasorDock](bool visible) {
			if (!visible || m_phasorPlaced)
				return;
			m_phasorPlaced = true;
			QTimer::singleShot(0, this, [this, properties, phasorDock]() {	// not inside the dock layout's show
				if (phasorDock->isFloating() || properties->isFloating() || m_window.dockWidgetArea(properties) != m_window.dockWidgetArea(phasorDock))
					return;
				const bool shown = !phasorDock->isHidden();
				m_window.tabifyDockWidget(properties, phasorDock);
				if (shown)
				{
					phasorDock->show();
					phasorDock->raise();
				}
			});
		});
		m_panels.emplace(QStringLiteral("phasor"), phasorDock);
		addPanelCommand("phasor", QT_TRANSLATE_NOOP("Commands", "Phasors"), QT_TRANSLATE_NOOP("Commands", "Shows or hides the Phasors panel, the phasor diagram of the selected part or wire; without `visible` it toggles."));
	}

	void PanelDocks::adopt(const QString& name, QDockWidget& dock)
	{
		m_panels.emplace(name, &dock);
		if (ProjectNavigator* navigator = qobject_cast<ProjectNavigator*>(dock.widget()))
			m_navigator = navigator;
		for (const auto& [panelName, panel] : m_panels)	// T-167: the title bars follow tabbing, floating, moves and shows
		{
			connect(panel, &QDockWidget::topLevelChanged, this, &PanelDocks::scheduleTitleBars);
			connect(panel, &QDockWidget::dockLocationChanged, this, &PanelDocks::scheduleTitleBars);
			connect(panel, &QDockWidget::visibilityChanged, this, &PanelDocks::scheduleTitleBars);
		}
	}

	void PanelDocks::addPanelCommand(const char* name, const char* title, const char* description)
	{
		// English source texts, marked for translation by the caller (QT_TRANSLATE_NOOP "Commands").
		QDockWidget* dock = m_panels.at(QString::fromLatin1(name));
		const QString id = QStringLiteral("view.panel.") + QString::fromLatin1(name);
		m_session.registry().add({ id, QString::fromLatin1(description),
								   { { QStringLiteral("visible"), Type::Bool, false, QStringLiteral("default: the opposite of now") } },
								   CommandFlag::EditMode | CommandFlag::SimulationMode, QString::fromLatin1(title), {}, iconPath(qPrintable(id)) },
								 {}, [dock](CommandContext&, const QVariantMap& args) {
									 dock->setVisible(args.value(QStringLiteral("visible"), dock->isHidden()).toBool());
									 if (dock->isVisible())
										 dock->raise();	// a tabbed panel comes to the front
									 return CommandResult();
								 });
	}

	void PanelDocks::installActions(ActionHub& hub)
	{
		ActionHub* actions = &hub;
		for (const auto& [name, dock] : m_panels)
		{
			const QString id = QStringLiteral("view.panel.") + name;
			QDockWidget* panel = dock;
			hub.setCheckedState(id, [panel]() { return !panel->isHidden(); });
			hub.setHandler(id, [actions, id](bool visible) { actions->run(id, { { "visible", visible } }); });
			connect(panel, &QDockWidget::visibilityChanged, actions, qOverload<>(&ActionHub::refresh));
		}
	}

	void PanelDocks::leaveItemViewsOnTab()
	{
		for (const auto& [name, dock] : m_panels)
			for (QAbstractItemView* items : dock->findChildren<QAbstractItemView*>())
				items->setTabKeyNavigation(false);
	}

	void PanelDocks::shutDown()
	{
		m_destroying = true;	// T-167: the destruction may run queued calls
		// The docks emit visibilityChanged while QWidget deletes them, when the window is no MainWindow any more.
		for (const auto& [name, dock] : m_panels)
			disconnect(dock, nullptr, this, nullptr);
	}

	void PanelDocks::deleteComponentBrowser()
	{
		delete m_library;
		m_library = nullptr;
	}

	void PanelDocks::showPanel(const QString& name)
	{
		QDockWidget* panel = m_panels.at(name);
		panel->show();
		panel->raise();
	}

	void PanelDocks::showMessages()
	{
		showPanel(QStringLiteral("messages"));
	}

	void PanelDocks::showProperties()
	{
		showPanel(QStringLiteral("properties"));
		m_properties->focusTag();
	}

	void PanelDocks::showPropertiesPage(QWidget* panel)
	{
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

	QWidget* PanelDocks::propertiesContent() const
	{
		return m_propertiesStack ? m_propertiesStack->currentWidget() : nullptr;
	}

	void PanelDocks::restoreLayout()
	{
		const AppSettingsStore& settings = AppSettingsStore::instance();
		if (!settings.windowGeometry().isEmpty())
			m_window.restoreGeometry(settings.windowGeometry());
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
		if (settings.windowState().isEmpty() || !m_window.restoreState(settings.windowState(), kLayoutVersion))
		{
			m_phasorPlaced = hadPhasor;
			applyDefaultLayout();
		}
		m_library->setCollapsedSections(settings.componentBrowserCollapsed());
		m_saveLayout = true;
		scheduleTitleBars();	// T-167: the restored tab groups
	}

	void PanelDocks::applyDefaultLayout()
	{
		// The component browser shows, in front of the Pages panel (T-157, T-159) and the Project panel tabbed with
		// it, 3 readable tiles wide. The Properties panel stays hidden; its size hint gives its width when it first
		// shows.
		QDockWidget* library = m_panels.at(QStringLiteral("library"));
		m_panels.at(QStringLiteral("pages"))->show();
		library->show();
		library->raise();
		// Sized before the window shows, the dock column collapses; so the sizes follow the show.
		m_defaultSizesPending = !m_window.isVisible();
		if (!m_defaultSizesPending)
			applyDefaultSizes();
	}

	void PanelDocks::applyDefaultSizes()
	{
		QDockWidget* library = m_panels.at(QStringLiteral("library"));
		// In front of the Pages panel. Only now does the dock tab bar exist; and QWidget::raise() of the widget that
		// is the last child already does nothing, so the Pages panel is raised first.
		m_panels.at(QStringLiteral("pages"))->raise();
		library->raise();
		m_window.resizeDocks({ library }, { library->sizeHint().width() }, Qt::Horizontal);
	}

	void PanelDocks::windowShown()
	{
		if (m_defaultSizesPending)
		{
			m_defaultSizesPending = false;
			applyDefaultSizes();
		}
	}

	void PanelDocks::saveLayout() const
	{
		AppSettingsStore::instance().setWindowLayout(m_window.saveGeometry(), m_window.saveState(kLayoutVersion));
		AppSettingsStore::instance().setComponentBrowserCollapsed(m_library->collapsedSections());
	}

	void PanelDocks::scheduleTitleBars()
	{
		if (m_titleBarsPending || m_destroying)
			return;
		m_titleBarsPending = true;
		QTimer::singleShot(0, this, [this]() {
			m_titleBarsPending = false;
			if (m_destroying)
				return;
			if (QApplication::mouseButtons() != Qt::NoButton)
			{
				// A drag may be running (a tab dragged out, a dock moved): a new title bar would end it. Later.
				m_titleBarsPending = true;
				QTimer::singleShot(kDockTitleRetryMs, this, [this]() {
					m_titleBarsPending = false;
					scheduleTitleBars();
				});
				return;
			}
			updateTitleBars();
		});
	}

	bool PanelDocks::titleBarHidden(const QDockWidget& dock)
	{
		const QWidget* bar = dock.titleBarWidget();
		return bar && bar->objectName() == dock.objectName() + QStringLiteral(".noTitle");
	}

	void PanelDocks::updateTitleBars()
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
				if (group && group != &m_window && group->inherits("QDockWidgetGroupWindow"))
				{
					const QList<QDockWidget*> grouped = group->findChildren<QDockWidget*>(Qt::FindDirectChildrenOnly);
					tabbed = std::count_if(grouped.begin(), grouped.end(), [](const QDockWidget* other) { return !other->isHidden(); }) > 1;
				}
				else
				{
					const QList<QDockWidget*> others = m_window.tabifiedDockWidgets(dock);
					tabbed = std::any_of(others.begin(), others.end(), [](const QDockWidget* other) { return !other->isHidden() && !other->isFloating(); });
				}
			}
			if (tabbed == titleBarHidden(*dock))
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
}
