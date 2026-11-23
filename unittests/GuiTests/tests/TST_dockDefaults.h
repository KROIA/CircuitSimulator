// @file TST_dockDefaults.h
// @brief Dock defaults (T-140): without a saved layout the component browser shows, wide enough for 3 readable tile
// columns; the Properties panel shows the form of a contactor coil and of a DC supply without horizontal scrolling,
// every field inside the viewport; in English and German. The Pages panel is a tab behind the browser, the dock tabs
// above the docks (T-159). A saved layout is restored unchanged; one of the version before T-159 gives way to the
// default once. Tabbed docks have no title bar, docks alone or floating have theirs, and a tab drag undocks (T-167).
// The test keeps the layout saved in the settings and puts it back at the end. Unthreaded; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "ForeignInputGuard.h"
#include "TST_propertiesPanel.h"
#include "TST_translations.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QMouseEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabBar>
#include <QToolButton>

namespace DockDefaultsTestHelpers
{
	using namespace CircuitSimulator;

	// Clears the saved window layout (a fresh start) and puts the one saved before back when the test ends.
	struct FreshLayout
	{
		FreshLayout()
			: geometry(AppSettingsStore::instance().windowGeometry())
			, state(AppSettingsStore::instance().windowState())
		{
			AppSettingsStore::instance().setWindowLayout({}, {});
		}
		~FreshLayout() { AppSettingsStore::instance().setWindowLayout(geometry, state); }

		QByteArray geometry;
		QByteArray state;
	};

	// The horizontal extent of `widget` lies inside `viewport`.
	inline bool insideHorizontally(const QWidget* widget, const QWidget* viewport)
	{
		const int left = widget->mapTo(viewport, QPoint(0, 0)).x();
		return left >= 0 && left + widget->width() <= viewport->width();
	}

	// Shown tiles of the browser: all within the viewport, each at least readableTileWidth() wide, and some row has
	// three of them (a category with three or more parts).
	inline bool threeReadableColumns(ComponentBrowser& browser)
	{
		QScrollArea* scroll = UnitTest::Gui::find<QScrollArea>("componentBrowser.scroll", &browser);
		if (!scroll || browser.columns() < 3 || scroll->viewport()->width() < browser.viewportWidthFor(3))
			return false;
		std::map<std::pair<QWidget*, int>, int> perRow;	// tiles per (grid widget, row top)
		for (QToolButton* tile : browser.findChildren<QToolButton*>())
		{
			if (!tile->objectName().startsWith(QLatin1String("componentBrowser.part.")) || !tile->isVisible())
				continue;
			if (!insideHorizontally(tile, scroll->viewport()) || tile->width() < browser.readableTileWidth())
				return false;
			++perRow[{ tile->parentWidget(), tile->y() }];
		}
		return std::any_of(perRow.begin(), perRow.end(), [](const auto& row) { return row.second >= 3; });
	}

	// Selects the instance of device `tag` (its driver or not), waits for its form and checks it: no horizontal
	// scroll bar, every shown field inside the viewport.
	inline bool formFits(MainWindow& window, const QString& tag, bool driver)
	{
		const Instance* instance = PropertiesPanelTestHelpers::instanceOf(window, tag, driver);
		if (!instance)
			return false;
		window.session().setSelection({ instance->id() });
		const bool shown = UnitTest::Gui::waitFor([&tag]() {
			QApplication::processEvents();
			QLineEdit* field = UnitTest::Gui::find<QLineEdit>("properties.tag");
			return field && field->isVisible() && field->text() == tag;
		});
		if (!shown)
			return false;
		QWidget* panel = UnitTest::Gui::find<QWidget>("properties");
		QScrollArea* scroll = panel ? panel->findChild<QScrollArea*>() : nullptr;
		if (!scroll || !scroll->widget())
			return false;
		QApplication::processEvents();
		if (scroll->horizontalScrollBar()->isVisible() || scroll->horizontalScrollBar()->maximum() > 0)
			return false;
		int fields = 0;
		for (QWidget* field : scroll->widget()->findChildren<QWidget*>())
		{
			const bool editor = qobject_cast<QLineEdit*>(field) || qobject_cast<QComboBox*>(field) || qobject_cast<QAbstractSpinBox*>(field)
				|| qobject_cast<QAbstractButton*>(field) || qobject_cast<QKeySequenceEdit*>(field);
			if (!editor || !field->isVisible())
				continue;
			++fields;
			if (!insideHorizontally(field, scroll->viewport()))
				return false;
		}
		return fields > 0;
	}
}

namespace DockDefaultsTestHelpers
{
	// The texts of the window's dock tab bar that has a tab "Component Browser" (in the UI language: the browser dock's
	// title), in tab order, and its current tab; empty when there is none. `north`: the bar is above the docks.
	inline QStringList browserTabs(MainWindow& window, QString* current = nullptr, bool* north = nullptr)
	{
		const QDockWidget* library = UnitTest::Gui::find<QDockWidget>("dock.library");
		for (QTabBar* bar : window.findChildren<QTabBar*>(Qt::FindDirectChildrenOnly))
		{
			QStringList texts;
			for (int i = 0; i < bar->count(); ++i)
				texts.append(bar->tabText(i));
			if (!bar->isVisible() || !library || !texts.contains(library->windowTitle()))
				continue;
			if (current)
				*current = bar->tabText(bar->currentIndex());
			if (north)
				*north = bar->shape() == QTabBar::RoundedNorth && bar->geometry().bottom() <= library->geometry().top() + 1;
			return texts;
		}
		return {};
	}
}

class TST_dockDefaults : public UnitTest::Test
{
	TEST_CLASS(TST_dockDefaults)
public:
	TST_dockDefaults()
		: Test("TST_dockDefaults")
	{
		ADD_TEST(TST_dockDefaults::freshLayoutShowsBrowser);
		ADD_TEST(TST_dockDefaults::freshLayoutPropertiesFit);
		ADD_TEST(TST_dockDefaults::savedLayoutRestored);
		ADD_TEST(TST_dockDefaults::layoutBeforeTabbedPagesReplaced);
		ADD_TEST(TST_dockDefaults::tabbedDocksHaveNoTitleBar);
		ADD_TEST(TST_dockDefaults::tabDragUndocks);
	}

private:
	// Without a saved layout the component browser shows in front of the Pages panel and the Project panel (one tab
	// group, tabs on top: Component Browser, Pages, Project), its viewport 3 readable tiles wide; in German too
	// (longer names).
	TEST_FUNCTION(freshLayoutShowsBrowser)
	{
		TEST_START;
		using namespace DockDefaultsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		const FreshLayout fresh;
		const TranslationsGuiTestHelpers::TranslatorGuard translators;

		for (const QString language : { QStringLiteral("en"), QStringLiteral("de") })
		{
			TEST_ASSERT(installTranslators(language));
			MainWindow window;
			window.restoreLayout();
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			QApplication::processEvents();
			QDockWidget* library = UnitTest::Gui::find<QDockWidget>("dock.library");
			TEST_ASSERT(library && library->isVisible());
			TEST_ASSERT(UnitTest::Gui::find<QDockWidget>("dock.project")->isHidden());
			TEST_ASSERT(UnitTest::Gui::find<QDockWidget>("dock.properties")->isHidden());
			QDockWidget* pages = UnitTest::Gui::find<QDockWidget>("dock.pages");	// T-159: a tab behind the browser
			TEST_ASSERT(pages && !pages->isHidden() && library && window.tabifiedDockWidgets(library).contains(pages));
			TEST_COMPARE(window.tabPosition(Qt::LeftDockWidgetArea), QTabWidget::North);
			TEST_COMPARE(window.tabPosition(Qt::RightDockWidgetArea), QTabWidget::North);
			TEST_COMPARE(window.tabPosition(Qt::BottomDockWidgetArea), QTabWidget::North);
			QString current;
			bool north = false;
			const QStringList tabs = browserTabs(window, &current, &north);
			TEST_ASSERT_M(library && pages && tabs == (QStringList{ library->windowTitle(), pages->windowTitle() }), tabs.join(QLatin1Char('|')).toStdString());
			TEST_ASSERT(library && current == library->windowTitle());
			TEST_ASSERT(north);
			TEST_ASSERT(window.session().run(QStringLiteral("view.panel.project"), { { "visible", true } }).ok);
			QApplication::processEvents();
			QDockWidget* project = UnitTest::Gui::find<QDockWidget>("dock.project");
			const QStringList three = browserTabs(window);
			TEST_ASSERT_M(library && pages && project && three == (QStringList{ library->windowTitle(), pages->windowTitle(), project->windowTitle() }),
						  three.join(QLatin1Char('|')).toStdString());
			TEST_ASSERT(window.session().run(QStringLiteral("view.panel.project"), { { "visible", false } }).ok);
			TEST_ASSERT(window.componentBrowser().columns() >= 3);
			TEST_ASSERT_M(threeReadableColumns(window.componentBrowser()), language.toStdString());
			AppSettingsStore::instance().setWindowLayout({}, {});	// as if the window had not saved one
		}
	}

	// Without a saved layout the Properties panel, when it shows, holds the form of the contactor coil K1 and of the
	// DC supply G1 of the latch example without horizontal scrolling, every field inside the viewport; in German too.
	TEST_FUNCTION(freshLayoutPropertiesFit)
	{
		TEST_START;
		using namespace DockDefaultsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		const FreshLayout fresh;
		const TranslationsGuiTestHelpers::TranslatorGuard translators;

		for (const QString language : { QStringLiteral("en"), QStringLiteral("de") })
		{
			TEST_ASSERT(installTranslators(language));
			MainWindow window;
			window.restoreLayout();
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			TEST_ASSERT(PropertiesPanelTestHelpers::openLatch(window));
			QApplication::processEvents();
			TEST_ASSERT(UnitTest::Gui::find<QDockWidget>("dock.properties")->isVisible());
			TEST_ASSERT_M(formFits(window, QStringLiteral("K1"), true), (language + QStringLiteral(" K1")).toStdString());
			TEST_ASSERT_M(formFits(window, QStringLiteral("G1"), false), (language + QStringLiteral(" G1")).toStdString());
			window.session().setSelection({});
			AppSettingsStore::instance().setWindowLayout({}, {});
		}
	}

	// A saved layout comes back as saved: the browser hidden, the Properties panel shown at the width it had.
	TEST_FUNCTION(savedLayoutRestored)
	{
		TEST_START;
		using namespace DockDefaultsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		const FreshLayout fresh;

		int width = 0;
		{
			MainWindow window;
			window.restoreLayout();	// saves the layout on close
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			TEST_ASSERT(window.session().run(QStringLiteral("view.panel.library"), { { "visible", false } }).ok);
			TEST_ASSERT(window.session().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
			QDockWidget* properties = UnitTest::Gui::find<QDockWidget>("dock.properties");
			TEST_ASSERT(properties != nullptr);
			if (!properties)
				return;
			QApplication::processEvents();
			window.resizeDocks({ properties }, { 260 }, Qt::Horizontal);
			QApplication::processEvents();
			width = properties->width();
			TEST_ASSERT(window.close());
		}
		TEST_ASSERT(!AppSettingsStore::instance().windowState().isEmpty());
		{
			MainWindow window;
			window.restoreLayout();
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			QApplication::processEvents();
			TEST_ASSERT(UnitTest::Gui::find<QDockWidget>("dock.library")->isHidden());
			QDockWidget* properties = UnitTest::Gui::find<QDockWidget>("dock.properties");
			TEST_ASSERT(properties && properties->isVisible());
			if (properties)
				TEST_COMPARE(properties->width(), width);
		}
	}

	// T-159: a layout saved before the Pages panel became a tab (state version 0, the panel split below the browser)
	// does not restore: the default layout applies, the Pages panel a tab behind the browser; the next save has the
	// new version and restores.
	TEST_FUNCTION(layoutBeforeTabbedPagesReplaced)
	{
		TEST_START;
		using namespace DockDefaultsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		const FreshLayout fresh;

		{
			MainWindow window;
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			QDockWidget* library = UnitTest::Gui::find<QDockWidget>("dock.library");
			QDockWidget* pages = UnitTest::Gui::find<QDockWidget>("dock.pages");
			TEST_ASSERT(library && pages);
			if (!library || !pages)
				return;
			library->show();
			window.removeDockWidget(pages);	// the layout of T-157: the Pages panel below the browser
			window.addDockWidget(Qt::LeftDockWidgetArea, pages, Qt::Vertical);
			pages->show();
			QApplication::processEvents();
			TEST_ASSERT(window.tabifiedDockWidgets(pages).isEmpty());
			AppSettingsStore::instance().setWindowLayout(window.saveGeometry(), window.saveState());	// version 0
		}
		{
			MainWindow window;
			window.restoreLayout();
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			QApplication::processEvents();
			QDockWidget* library = UnitTest::Gui::find<QDockWidget>("dock.library");
			QDockWidget* pages = UnitTest::Gui::find<QDockWidget>("dock.pages");
			TEST_ASSERT(library && pages && library->isVisible() && !pages->isHidden() && window.tabifiedDockWidgets(library).contains(pages));
			TEST_ASSERT(window.close());	// saves version 1
		}
		{
			MainWindow window;
			TEST_ASSERT(window.restoreState(AppSettingsStore::instance().windowState(), MainWindow::kLayoutVersion));
		}
	}

	// T-167: a dock in a tab group with another shown dock has no title bar of its own (the tabs name it), so no second
	// bar shows under the tabs; a dock alone in its place or floating has its normal title bar. Both follow tabify and
	// untabify (a tab mate hidden and shown, a dock moved to another area and tabified back), float and dock, and
	// restoreState().
	TEST_FUNCTION(tabbedDocksHaveNoTitleBar)
	{
		TEST_START;
		using namespace DockDefaultsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(window.dockOptions().testFlag(QMainWindow::GroupedDragging));
		QDockWidget* library = UnitTest::Gui::find<QDockWidget>("dock.library");
		QDockWidget* pages = UnitTest::Gui::find<QDockWidget>("dock.pages");
		QDockWidget* properties = UnitTest::Gui::find<QDockWidget>("dock.properties");
		TEST_ASSERT(library && pages && properties);
		if (!library || !pages || !properties)
			return;
		const auto panel = [&window](const char* name, bool visible)
		{
			const bool ok = window.session().run(QStringLiteral("view.panel.%1").arg(QLatin1String(name)), { { "visible", visible } }).ok;
			QApplication::processEvents();
			QApplication::processEvents();
			return ok;
		};
		// The top of the dock's content in the dock: below the title bar when it shows, at the frame when it does not.
		const auto contentTop = [](const QDockWidget* dock) { return dock->widget()->mapTo(dock, QPoint(0, 0)).y(); };
		const auto settle = []()
		{
			QApplication::processEvents();
			QApplication::processEvents();
		};
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(panel("library", true) && panel("pages", true) && panel("properties", true));

		// Tabbed (Component Browser | Pages): no title bars; the Properties panel alone: its title bar.
		TEST_ASSERT(window.tabifiedDockWidgets(library).contains(pages));
		TEST_ASSERT(MainWindow::dockTitleBarHidden(*library) && MainWindow::dockTitleBarHidden(*pages));
		TEST_ASSERT(!MainWindow::dockTitleBarHidden(*properties) && properties->titleBarWidget() == nullptr);
		TEST_ASSERT(library->titleBarWidget() && pages->titleBarWidget());	// empty widgets; the content top below shows they take no room
		TEST_ASSERT(!browserTabs(window).isEmpty());
		const int tabbedTop = contentTop(library);
		const int aloneTop = contentTop(properties);
		TEST_ASSERT_M(tabbedTop < aloneTop, (std::to_string(tabbedTop) + " / " + std::to_string(aloneTop)));

		// Untabified by hiding the tab mate: the browser is alone, its title bar comes back; and goes with the mate.
		TEST_ASSERT(panel("pages", false));
		TEST_ASSERT(!MainWindow::dockTitleBarHidden(*library) && library->titleBarWidget() == nullptr);
		TEST_COMPARE(contentTop(library), aloneTop);
		TEST_ASSERT(panel("pages", true));
		TEST_ASSERT(MainWindow::dockTitleBarHidden(*library) && MainWindow::dockTitleBarHidden(*pages));

		// Floating: the floating dock and the one left behind both have their title bars; docked again, tabbed again.
		pages->setFloating(true);
		settle();
		TEST_ASSERT(pages->isFloating());
		TEST_ASSERT(!MainWindow::dockTitleBarHidden(*pages) && !MainWindow::dockTitleBarHidden(*library));
		pages->setFloating(false);
		settle();
		TEST_ASSERT(!pages->isFloating() && window.tabifiedDockWidgets(library).contains(pages));
		TEST_ASSERT(MainWindow::dockTitleBarHidden(*library) && MainWindow::dockTitleBarHidden(*pages));

		// Moved to another area (beside the Properties panel, not tabbed): title bars; tabified there: none.
		window.addDockWidget(Qt::RightDockWidgetArea, pages, Qt::Vertical);
		pages->show();
		settle();
		TEST_ASSERT(window.tabifiedDockWidgets(pages).isEmpty());
		TEST_ASSERT(!MainWindow::dockTitleBarHidden(*pages) && !MainWindow::dockTitleBarHidden(*library) && !MainWindow::dockTitleBarHidden(*properties));
		const QByteArray apart = window.saveState(MainWindow::kLayoutVersion);
		window.tabifyDockWidget(properties, pages);
		settle();
		TEST_ASSERT(MainWindow::dockTitleBarHidden(*pages) && MainWindow::dockTitleBarHidden(*properties));
		TEST_ASSERT(!MainWindow::dockTitleBarHidden(*library));

		// restoreState: the saved layout's tab groups decide.
		const QByteArray together = window.saveState(MainWindow::kLayoutVersion);
		TEST_ASSERT(window.restoreState(apart, MainWindow::kLayoutVersion));
		settle();
		TEST_ASSERT(!MainWindow::dockTitleBarHidden(*pages) && !MainWindow::dockTitleBarHidden(*properties));
		TEST_ASSERT(window.restoreState(together, MainWindow::kLayoutVersion));
		settle();
		TEST_ASSERT(MainWindow::dockTitleBarHidden(*pages) && MainWindow::dockTitleBarHidden(*properties));
	}

	// T-167: a tabbed dock (no title bar) leaves its tab group by dragging its tab out of the tab bar
	// (QMainWindow::GroupedDragging): dropped over the sheet view, the Pages panel floats with its title bar, the
	// browser left alone gets its title bar back. Synthetic events to the tab bar, which drives the drag.
	TEST_FUNCTION(tabDragUndocks)
	{
		TEST_START;
		using namespace DockDefaultsTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		QDockWidget* library = UnitTest::Gui::find<QDockWidget>("dock.library");
		QDockWidget* pages = UnitTest::Gui::find<QDockWidget>("dock.pages");
		TEST_ASSERT(library && pages);
		if (!library || !pages)
			return;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.library"), { { "visible", true } }).ok);
		TEST_ASSERT(window.session().run(QStringLiteral("view.panel.pages"), { { "visible", true } }).ok);
		QApplication::processEvents();
		QApplication::processEvents();
		TEST_ASSERT(MainWindow::dockTitleBarHidden(*pages));

		QTabBar* bar = nullptr;
		int tab = -1;
		for (QTabBar* candidate : window.findChildren<QTabBar*>(Qt::FindDirectChildrenOnly))
			for (int i = 0; candidate->isVisible() && i < candidate->count(); ++i)
				if (candidate->tabText(i) == pages->windowTitle())
				{
					bar = candidate;
					tab = i;
				}
		TEST_ASSERT(bar != nullptr);
		if (!bar)
			return;
		const QPoint from = bar->tabRect(tab).center();
		const QPoint target = window.sheetView().mapToGlobal(window.sheetView().rect().center());
		const auto send = [bar](QEvent::Type type, const QPoint& global, Qt::MouseButton button, Qt::MouseButtons buttons)
		{
			QMouseEvent event(type, bar->mapFromGlobal(global), global, button, buttons, Qt::NoModifier);
			QApplication::sendEvent(bar, &event);
			QApplication::processEvents();
		};
		const QPoint start = bar->mapToGlobal(from);
		send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
		constexpr int kSteps = 12;
		for (int step = 1; step <= kSteps; ++step)
			send(QEvent::MouseMove, start + (target - start) * step / kSteps, Qt::NoButton, Qt::LeftButton);
		send(QEvent::MouseButtonRelease, target, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
		QApplication::processEvents();
		TEST_ASSERT(pages->isFloating());
		TEST_ASSERT(!MainWindow::dockTitleBarHidden(*pages) && !MainWindow::dockTitleBarHidden(*library));
		pages->setFloating(false);	// no floating window left on the screen
		QApplication::processEvents();
	}
};

TEST_INSTANTIATE(TST_dockDefaults);
