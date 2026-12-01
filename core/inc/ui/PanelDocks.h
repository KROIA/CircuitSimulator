// @file PanelDocks.h
// @brief The panels of the main window (06-ui-layout section 3, T-226): the dock widgets and their view.panel.*
// commands, the Properties stack, the saved and the default layout, the dock title bars.
#pragma once

#include "CircuitSimulator_base.h"
#include <QObject>
#include <QString>
#include <map>

class QDockWidget;
class QMainWindow;
class QStackedWidget;

namespace CircuitSimulator
{
	class ActionHub;
	class ComponentBrowser;
	class MessagesPanel;
	class PagesPanel;
	class PhasorPanel;
	class ProjectNavigator;
	class ProjectSession;
	class PropertiesPanel;
	class ScopePanel;
	class ScriptsPanel;
	class TestsPanel;

	// The docks are QMainWindow docks of the window and its direct children, named "dock.<name>" and hidden at start:
	// library (the ComponentBrowser), properties (the stack "properties.stack": the PropertiesPanel or a symbol
	// editor's pages), messages, pages (tabbed with the browser), scope, scripts and tests (tabbed with Messages),
	// phasor (tabbed with Properties on its first show, unless a saved layout placed it) and project (adopted from
	// ProjectNavigator::addDock, tabbed with the browser). view.panel.<name> {visible?} shows, hides or toggles a dock.
	// The construction has two steps: the constructor makes the library, properties and messages docks with the
	// Properties and Messages panels; addHubPanels the panels that need the action hub.
	// Component browser (T-127, replaces the Library panel of T-044): "dock.library" (title "Component Browser") holds
	// the ComponentBrowser; view.searchParts (key /, WindowCommands) focuses its filter field. restoreLayout() also
	// restores the browser's collapsed sections, which are saved with the layout
	// (AppSettingsStore::componentBrowserCollapsed); a theme switch draws its part thumbnails again. The Project panel
	// "dock.project" (T-074) is tabbed with the browser; view.panel.project {visible?} shows, hides or toggles it (View
	// tab, Panels). The Pages panel (T-157) is docked on the left, a tab behind the browser (T-159), and shows in the
	// default layout and in a layout saved before it existed.
	class CIRCUIT_SIMULATOR_API PanelDocks : public QObject
	{
		Q_OBJECT

	public:
		static constexpr int kLayoutVersion = 1;	// QMainWindow::saveState version; 0 before T-159

		PanelDocks(QMainWindow& window, ProjectSession& session);
		~PanelDocks() override;

		// The ComponentBrowser, then the Pages, Scope, Scripts, Tests and Phasors panels with their commands.
		void addHubPanels(ActionHub& hub);
		// Takes the last dock `name` (the project dock); from then on the dock title bars follow tabbing, floating, moves
		// and shows of all docks.
		void adopt(const QString& name, QDockWidget& dock);
		// view.panel.<name> {visible?} for the dock `name`; English texts marked with QT_TRANSLATE_NOOP("Commands").
		void addPanelCommand(const char* name, const char* title, const char* description);
		// The checked state and the button handler of every view.panel.* action.
		void installActions(ActionHub& hub);
		// Keyboard-only operation: Tab leaves the panels' item views.
		void leaveItemViewsOnTab();
		// The window is being destroyed: no title bar updates any more; the docks' signals are disconnected.
		void shutDown();
		// The browser reads the hub, so it goes before the hub.
		void deleteComponentBrowser();

		QDockWidget* dock(const QString& name) const { return m_panels.at(name); }
		const std::map<QString, QDockWidget*>& docks() const { return m_panels; }
		PropertiesPanel& propertiesPanel() const { return *m_properties; }
		MessagesPanel& messages() const { return *m_messages; }
		// Null before addHubPanels (and the browser after deleteComponentBrowser, the navigator before adopt).
		ComponentBrowser* componentBrowser() const { return m_library; }
		PagesPanel* pagesPanel() const { return m_pages; }
		ScopePanel* scopePanel() const { return m_scope; }
		ScriptsPanel* scriptsPanel() const { return m_scripts; }
		TestsPanel* testsPanel() const { return m_tests; }
		PhasorPanel* phasorPanel() const { return m_phasor; }
		ProjectNavigator* projectNavigator() const { return m_navigator; }

		// Shows the dock `name` in front of its tab group.
		void showPanel(const QString& name);
		void showMessages();
		// Shows the Properties panel and focuses its tag field.
		void showProperties();
		// The Properties dock shows `panel` (a symbol editor's pages; the first time while the dock is hidden, the dock
		// shows), or the PropertiesPanel for null.
		void showPropertiesPage(QWidget* panel);
		QWidget* propertiesContent() const;

		// The saved geometry and layout, else the default layout; the browser's collapsed sections. From then on the
		// layout is saved on close (layoutRestored).
		void restoreLayout();
		bool layoutRestored() const { return m_saveLayout; }
		// The window shows: the default dock sizes once it is laid out.
		void windowShown();
		void saveLayout() const;

		// The title bars in the next event loop pass (not while a mouse button is down); updateTitleBars now.
		void scheduleTitleBars();
		void updateTitleBars();
		static bool titleBarHidden(const QDockWidget& dock);

	private:
		void addPanel(const QString& name, const QString& title, Qt::DockWidgetArea area);
		void applyDefaultLayout();
		void applyDefaultSizes();

		QMainWindow& m_window;
		ProjectSession& m_session;
		std::map<QString, QDockWidget*> m_panels;	// by name
		PropertiesPanel* m_properties = nullptr;
		QStackedWidget* m_propertiesStack = nullptr;	// T-143: the PropertiesPanel and the symbol editors' panels
		bool m_symbolPagesShown = false;	// T-143: the dock was shown for a symbol editor once
		MessagesPanel* m_messages = nullptr;
		ComponentBrowser* m_library = nullptr;
		PagesPanel* m_pages = nullptr;
		ScopePanel* m_scope = nullptr;
		ScriptsPanel* m_scripts = nullptr;
		TestsPanel* m_tests = nullptr;
		PhasorPanel* m_phasor = nullptr;
		ProjectNavigator* m_navigator = nullptr;
		bool m_phasorPlaced = false;	// T-177: tabbed with Properties on its first show, or placed by a saved layout
		bool m_titleBarsPending = false;
		bool m_saveLayout = false;
		bool m_defaultSizesPending = false;
		bool m_destroying = false;	// shutDown
	};
}
