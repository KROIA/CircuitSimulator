// @file TST_dockDefaults.h
// @brief Dock defaults (T-140): without a saved layout the component browser shows, wide enough for 3 readable tile
// columns; the Properties panel shows the form of a contactor coil and of a DC supply without horizontal scrolling,
// every field inside the viewport; in English and German. A saved layout is restored unchanged. The test keeps the
// layout saved in the settings and puts it back at the end. Unthreaded; no sleeps.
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
#include <QScrollArea>
#include <QScrollBar>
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
	}

private:
	// Without a saved layout the component browser shows in front of the Project panel, its viewport 3 readable
	// tiles wide; in German too (longer names).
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
			QDockWidget* pages = UnitTest::Gui::find<QDockWidget>("dock.pages");	// T-157: below the browser, no tab
			TEST_ASSERT(pages && pages->isVisible() && window.tabifiedDockWidgets(pages).isEmpty());
			TEST_ASSERT(pages && library && pages->geometry().top() > library->geometry().bottom());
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
};

TEST_INSTANTIATE(TST_dockDefaults);
