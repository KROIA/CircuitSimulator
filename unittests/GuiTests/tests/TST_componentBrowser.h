// @file TST_componentBrowser.h
// @brief The component browser (T-127; replaces the Library panel tests of T-044; one level of categories, T-161): the
// filter narrows all groups (name, tag letter, category) and restores them; groups and categories collapse and the
// collapsed ones are kept with the layout; a click on a tile then a click on the sheet places the part; a dropped part
// is placed with one undo step; the grid has 3 or 4 columns; the Insert tab's recently used parts follow placing;
// thumbnails are drawn again on a theme switch; placing a part keeps the scroll position and the tiles (I-051).
// Synthetic input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "ForeignInputGuard.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QDropEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabWidget>
#include <QToolButton>
#include <memory>
#include <set>

namespace ComponentBrowserTestHelpers
{
	using namespace CircuitSimulator;

	const QString kSupply = QStringLiteral("4b09b051-b238-513a-9539-39ffd9d43662");
	const QString kCoil = QStringLiteral("1410d0ad-08bc-54da-8118-09f866f5b249");
	const QString kTimerOn = QStringLiteral("f415e688-4179-578d-88d0-9e22a1376eae");
	const QString kTimerOff = QStringLiteral("7e1600ed-9992-55f5-90c0-1c4b8afb030c");
	const QString kContactNo = QStringLiteral("0851a98f-c79d-5ff2-881b-035d11a1f750");
	const QString kLamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");
	const QString kMotor = QStringLiteral("bec06456-8384-5d27-a455-ed51c254350a");
	const QString kEarth = QStringLiteral("1be89187-d939-5169-a9ab-1d018ad736dc");
	const QString kPushbuttonNo = QStringLiteral("bcdeff93-a58a-5773-b4ca-d4e99aea198d");

	inline void setSearch(QLineEdit& search, const QString& text)
	{
		search.clear();
		UnitTest::Gui::type(&search, text);
	}

	inline void mouse(QWidget& view, QEvent::Type type, const QPointF& position, Qt::MouseButton button, Qt::MouseButtons buttons)
	{
		QMouseEvent event(type, position, view.mapToGlobal(position), button, buttons, Qt::NoModifier);
		QApplication::sendEvent(&view, &event);
	}

	inline void clickGrid(SheetView& view, const QPointF& grid)
	{
		const QPointF at = view.toViewport(grid);
		mouse(view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
	}

	// The instance of the root block at a grid point (0 = none).
	inline Id instanceAt(MainWindow& window, const QPoint& position)
	{
		const CommandContext& context = window.session().context();
		const Definition* block = context.project.definition(context.project.root);
		if (block)
			for (const Sheet& sheet : block->sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.position == position)
						return instance.id();
		return 0;
	}

	inline QUuid definitionAt(MainWindow& window, const QPoint& position)
	{
		const CommandContext& context = window.session().context();
		const Definition* block = context.project.definition(context.project.root);
		const Instance* instance = block ? block->instance(instanceAt(window, position)) : nullptr;
		return instance ? instance->definition : QUuid();
	}

	// Shows the browser and opens the latch example (unthreaded); the view shows (-2, -2) at its top left.
	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		if (!window.openProject(QStringLiteral(":/examples/latch.csim")))
			return false;
		window.actionHub().run(QStringLiteral("view.panel.library"), { { "visible", true } });
		window.sheetView().setZoom(1, QPointF());
		window.sheetView().setOrigin(QPointF(-2, -2));
		QApplication::processEvents();
		return true;
	}

	// Sends a drag enter and, when accepted, a drop of `data` at a grid point; true when the drop was accepted.
	inline bool drop(SheetView& view, const QPointF& grid, const QMimeData& data, bool* entered = nullptr)
	{
		const QPoint at = view.toViewport(grid).toPoint();
		QDragEnterEvent enter(at, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
		enter.ignore();
		QApplication::sendEvent(&view, &enter);
		if (entered)
			*entered = enter.isAccepted();
		if (!enter.isAccepted())
			return false;
		QDropEvent dropped(QPointF(at), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
		dropped.ignore();
		QApplication::sendEvent(&view, &dropped);
		QApplication::processEvents();
		return dropped.isAccepted();
	}

	// True when the section widget `name` and all its ancestors up to the browser are shown, and its body too.
	inline bool sectionOpen(ComponentBrowser& browser, const QString& key)
	{
		QWidget* section = browser.section(key);
		QToolButton* header = section ? section->findChild<QToolButton*>(section->objectName() + QStringLiteral(".header")) : nullptr;
		return header && header->isChecked() && !section->isHidden();
	}

	inline bool sectionShown(ComponentBrowser& browser, const QString& key)
	{
		QWidget* section = browser.section(key);
		return section && !section->isHidden();
	}

	// Shows the browser's dock and waits for its layout.
	inline void showBrowser(MainWindow& window)
	{
		window.actionHub().run(QStringLiteral("view.panel.library"), { { "visible", true } });
		QApplication::processEvents();
	}
}

class TST_componentBrowser : public UnitTest::Test
{
	TEST_CLASS(TST_componentBrowser)
public:
	TST_componentBrowser()
		: Test("TST_componentBrowser")
	{
		ADD_TEST(TST_componentBrowser::groupsAndTiles);
		ADD_TEST(TST_componentBrowser::filterNarrowsAndRestores);
		ADD_TEST(TST_componentBrowser::groupsCollapse);
		ADD_TEST(TST_componentBrowser::columnsFollowWidth);
		ADD_TEST(TST_componentBrowser::clickThenClickOnSheetPlaces);
		ADD_TEST(TST_componentBrowser::dropPlacesPart);
		ADD_TEST(TST_componentBrowser::recentlyUsedUpdates);
		ADD_TEST(TST_componentBrowser::thumbnailsFollowTheme);
		ADD_TEST(TST_componentBrowser::ribbonHasNoParts);
		ADD_TEST(TST_componentBrowser::ampersandShownLiterally);
		ADD_TEST(TST_componentBrowser::placingKeepsScrollAndTiles);
	}

private:
	// The browser replaces the Library panel in "dock.library": the standard library's parts as tiles in the group
	// Electrical, sorted by category (one level, T-161), each with a thumbnail and a tooltip with name, shortcut and
	// description; the contact variants of T-162 have no tile.
	TEST_FUNCTION(groupsAndTiles)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		showBrowser(window);
		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>("dock.library");
		TEST_ASSERT(dock != nullptr && dock->widget() == &window.componentBrowser());
		TEST_ASSERT(UnitTest::Gui::find<QLineEdit>("componentBrowser.filter") != nullptr);
		ComponentBrowser& browser = window.componentBrowser();
		TEST_COMPARE(browser.shownParts().size(), std::size_t(104));	// Motor 1~: T-189; signal source: T-219; the 53 parts of the logic library (T-198, the bridges of T-200, the IEC blocks of T-199; T-234 removed the 8 gate variants)

		// Group, category and tile names; no second level.
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("componentBrowser.group.electrical") != nullptr);
		for (const char* category : { "sources", "manualControls", "contactorsTimers", "loads", "transformers", "terminals", "protection" })
			TEST_ASSERT_M(UnitTest::Gui::find<QWidget>(QStringLiteral("componentBrowser.group.electrical.") + QLatin1String(category)) != nullptr, category);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("componentBrowser.group.electrical.contactorsTimers.timers") == nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("componentBrowser.group.electrical.loads.motors") == nullptr);
		TEST_ASSERT(UnitTest::Gui::find<QWidget>("componentBrowser.group.project") == nullptr);	// nothing open
		QWidget* contactors = browser.section(QStringLiteral("domain:electrical/contactorsTimers"));
		TEST_ASSERT(contactors != nullptr);
		QToolButton* timerOn = browser.tile(kTimerOn);
		TEST_ASSERT(timerOn != nullptr && contactors && contactors->isAncestorOf(timerOn));
		TEST_ASSERT(browser.tile(kCoil) && contactors && contactors->isAncestorOf(browser.tile(kCoil)));
		// The headers show the names of T-161 (D-058), in the UI language.
		QToolButton* manualHeader = UnitTest::Gui::find<QToolButton>("componentBrowser.group.electrical.manualControls.header");
		TEST_ASSERT(manualHeader != nullptr);
		if (manualHeader)
			TEST_COMPARE(plainText(manualHeader->text()), uiLanguage() == QLatin1String("de") ? QStringLiteral("Schalter und Taster") : QStringLiteral("Switches and pushbuttons"));
		QToolButton* pushbutton = browser.tile(kPushbuttonNo);
		TEST_ASSERT(pushbutton != nullptr);
		for (const char* variant : { "9068cb49-d67f-5b07-b031-9973f8917c4c", "af5b390b-7b26-5717-b95c-91feb2438f46" })	// pb_no_2, sw_nc_4
			TEST_ASSERT_M(browser.tile(QString::fromLatin1(variant)) == nullptr, variant);
		QToolButton* lamp = UnitTest::Gui::find<QToolButton>(QStringLiteral("componentBrowser.part.") + kLamp);
		TEST_ASSERT(lamp != nullptr && lamp == browser.tile(kLamp));
		if (!lamp)
			return;
		TEST_COMPARE(lamp->property("definition").toString(), kLamp);
		TEST_COMPARE(lamp->property("source").toInt(), 0);
		TEST_ASSERT(!lamp->icon().isNull());
		TEST_ASSERT(lamp->toolButtonStyle() == Qt::ToolButtonTextUnderIcon);
		TEST_ASSERT(lamp->toolTip().contains(QStringLiteral("(L)")));
		TEST_ASSERT(lamp->toolTip().contains(localized(window.session().context().libraries.front().definition(QUuid::fromString(kLamp))->description, uiLanguage())));
		// An edited part shortcut (T-052 settings) shows in the tooltip at once.
		AppSettingsStore& settings = AppSettingsStore::instance();
		TEST_ASSERT(settings.setPartShortcut(QUuid::fromString(kLamp), QKeySequence(Qt::SHIFT | Qt::Key_L)));
		TEST_ASSERT(lamp->toolTip().contains(QKeySequence(Qt::SHIFT | Qt::Key_L).toString(QKeySequence::NativeText)));
		TEST_ASSERT(settings.setPartShortcut(QUuid::fromString(kLamp), QKeySequence(Qt::Key_L)));
		TEST_ASSERT(lamp->toolTip().contains(QStringLiteral("(L)")));
	}

	// The filter narrows every group (name, tag letter, category; case-insensitive); sections without a
	// match hide; clearing it brings everything back, collapsed sections collapsed again.
	TEST_FUNCTION(filterNarrowsAndRestores)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ComponentBrowser& browser = window.componentBrowser();
		QLineEdit* filter = UnitTest::Gui::find<QLineEdit>("componentBrowser.filter");
		QLabel* empty = UnitTest::Gui::find<QLabel>("componentBrowser.empty");
		TEST_ASSERT(filter && empty);
		if (!filter || !empty)
			return;

		// The key / (view.searchParts) shows the browser and focuses the filter.
		QAction* searchParts = window.actionHub().action(QStringLiteral("view.searchParts"));
		TEST_ASSERT(searchParts != nullptr);
		if (!searchParts)
			return;
		TEST_COMPARE(searchParts->shortcut(), QKeySequence(Qt::Key_Slash));
		TEST_ASSERT(UnitTest::Gui::triggerAction(searchParts));
		TEST_ASSERT(!UnitTest::Gui::find<QDockWidget>("dock.library")->isHidden());
		TEST_ASSERT(window.focusWidget() == filter);

		// A collapsed category: open while the filter finds something in it, collapsed again after.
		const QString sources = QStringLiteral("domain:electrical/sources");
		browser.setSectionOpen(sources, false);
		TEST_ASSERT(!sectionOpen(browser, sources));

		// By name (English or the UI language, any case).
		setSearch(*filter, QStringLiteral("LAMP"));
		TEST_ASSERT(browser.shownParts() == std::multiset<QString>{ kLamp });
		TEST_ASSERT(browser.tile(kLamp) != nullptr && !browser.tile(kLamp)->isHidden());
		TEST_ASSERT(browser.tile(kCoil) == nullptr);
		TEST_ASSERT(!sectionShown(browser, sources));		// no match: hidden
		TEST_ASSERT(sectionShown(browser, QStringLiteral("domain:electrical/loads")));
		TEST_ASSERT(!sectionShown(browser, QStringLiteral("domain:electrical/contactorsTimers")));
		TEST_ASSERT(empty->isHidden());
		// By tag letter: K is the timers, not the lamp (P); Q is the coil (IEC 81346-2, T-102).
		setSearch(*filter, QStringLiteral("k"));
		const std::multiset<QString> byTag = browser.shownParts();
		for (const QString& part : { kTimerOn, kTimerOff })
			TEST_ASSERT_M(byTag.count(part) == 1, "tag letter K: " + part.toStdString());
		TEST_ASSERT(byTag.count(kLamp) == 0);
		setSearch(*filter, QStringLiteral("q"));
		TEST_ASSERT(browser.shownParts().count(kCoil) == 1);
		// By category (English names).
		setSearch(*filter, QStringLiteral("loads"));
		const std::multiset<QString> byCategory = browser.shownParts();
		TEST_ASSERT(byCategory.count(kLamp) == 1 && byCategory.count(kMotor) == 1);
		TEST_ASSERT(byCategory.count(kSupply) == 0 && byCategory.count(kCoil) == 0);
		setSearch(*filter, QStringLiteral("contactors and relays"));
		const std::multiset<QString> contactors = browser.shownParts();
		TEST_COMPARE(contactors.size(), std::size_t(6));
		TEST_ASSERT(contactors.count(kCoil) == 1 && contactors.count(kTimerOn) == 1 && contactors.count(kContactNo) == 1);
		setSearch(*filter, QStringLiteral("pushbuttons"));
		TEST_COMPARE(browser.shownParts().size(), std::size_t(8));	// the category (with the position and selector switches of T-164): no contact variants
		// In the collapsed category: shown open.
		setSearch(*filter, QStringLiteral("earth"));
		TEST_ASSERT(browser.shownParts().count(kEarth) == 1);
		TEST_ASSERT(sectionOpen(browser, sources));
		// Nothing: the hint, every group hidden.
		setSearch(*filter, QStringLiteral("no such part"));
		TEST_ASSERT(browser.shownParts().empty());
		TEST_ASSERT(!empty->isHidden());
		TEST_ASSERT(!sectionShown(browser, QStringLiteral("domain:electrical")));

		filter->clear();
		TEST_COMPARE(browser.shownParts().size(), std::size_t(104));	// Motor 1~: T-189; signal source: T-219; the 53 parts of the logic library (T-198, the bridges of T-200, the IEC blocks of T-199; T-234 removed the 8 gate variants)
		TEST_ASSERT(empty->isHidden());
		TEST_ASSERT(sectionShown(browser, sources) && !sectionOpen(browser, sources));
		TEST_ASSERT(browser.collapsedSections() == QStringList{ sources });
		browser.setSectionOpen(sources, true);
		TEST_ASSERT(browser.collapsedSections().isEmpty());

		// With a project open its parts from the library are listed once, under the library's group.
		TEST_ASSERT(openLatch(window));
		TEST_COMPARE(browser.shownParts().size(), std::size_t(104));	// Motor 1~: T-189; signal source: T-219; the 53 parts of the logic library (T-198, the bridges of T-200, the IEC blocks of T-199; T-234 removed the 8 gate variants)
	}

	// A click on a header collapses its section (group or category) and opens it again; the collapsed
	// sections are saved with the window layout and restored by restoreLayout().
	TEST_FUNCTION(groupsCollapse)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		const QString group = QStringLiteral("domain:electrical");
		const QString loads = QStringLiteral("domain:electrical/loads");
		{
			MainWindow window;
			window.restoreLayout();	// saves the layout on close
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			showBrowser(window);
			ComponentBrowser& browser = window.componentBrowser();
			QToolButton* header = UnitTest::Gui::find<QToolButton>("componentBrowser.group.electrical.header");
			QToolButton* loadsHeader = UnitTest::Gui::find<QToolButton>("componentBrowser.group.electrical.loads.header");
			TEST_ASSERT(header && loadsHeader);
			if (!header || !loadsHeader)
				return;
			QToolButton* lamp = browser.tile(kLamp);
			TEST_ASSERT(lamp != nullptr && lamp->isVisible());
			TEST_ASSERT(header->isChecked());

			TEST_ASSERT(UnitTest::Gui::click(header));
			TEST_ASSERT(!header->isChecked());
			TEST_ASSERT(lamp && !lamp->isVisible());
			TEST_ASSERT(browser.collapsedSections() == QStringList{ group });
			TEST_ASSERT(UnitTest::Gui::click(header));
			TEST_ASSERT(header->isChecked() && lamp && lamp->isVisible());
			TEST_ASSERT(browser.collapsedSections().isEmpty());

			// A category collapses on its own; the others stay open.
			TEST_ASSERT(UnitTest::Gui::click(loadsHeader));
			TEST_ASSERT(lamp && !lamp->isVisible());
			TEST_ASSERT(browser.tile(kCoil) && browser.tile(kCoil)->isVisible());
			TEST_ASSERT(browser.collapsedSections() == QStringList{ loads });
			TEST_ASSERT(window.close());
		}
		TEST_ASSERT(AppSettingsStore::instance().componentBrowserCollapsed() == QStringList{ loads });
		{
			MainWindow window;
			window.restoreLayout();
			TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
			showBrowser(window);
			TEST_ASSERT(window.componentBrowser().collapsedSections() == QStringList{ loads });
			TEST_ASSERT(!sectionOpen(window.componentBrowser(), loads));
			TEST_ASSERT(sectionOpen(window.componentBrowser(), group));
			window.componentBrowser().setCollapsedSections({});
			TEST_ASSERT(window.close());
		}
		TEST_ASSERT(AppSettingsStore::instance().componentBrowserCollapsed().isEmpty());
	}

	// The tile grids have 3 columns, 4 once the viewport holds 4 readable tiles (T-140); the tiles share the width.
	TEST_FUNCTION(columnsFollowWidth)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;

		MainWindow window;
		window.resize(1400, 900);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		showBrowser(window);
		QDockWidget* dock = UnitTest::Gui::find<QDockWidget>("dock.library");
		ComponentBrowser& browser = window.componentBrowser();
		TEST_ASSERT(dock != nullptr);
		if (!dock)
			return;
		window.resizeDocks({ dock }, { 260 }, Qt::Horizontal);
		QApplication::processEvents();
		TEST_COMPARE(browser.columns(), 3);
		// The dock's chrome around the viewport, plus the width of a fourth tile and some room.
		window.resizeDocks({ dock }, { dock->sizeHint().width() + browser.viewportWidthFor(4) - browser.viewportWidthFor(3) + 20 }, Qt::Horizontal);
		QApplication::processEvents();
		TEST_COMPARE(browser.columns(), 4);
		// Four tiles of a category side by side in one row: contactors and relays has 6. Check the coil and a timer.
		QToolButton* coil = browser.tile(kCoil);
		QToolButton* timerOn = browser.tile(kTimerOn);
		TEST_ASSERT(coil && timerOn);
		if (coil && timerOn)
			TEST_ASSERT(coil->width() == timerOn->width() && coil->width() >= 48);
		window.resizeDocks({ dock }, { 260 }, Qt::Horizontal);
		QApplication::processEvents();
		TEST_COMPARE(browser.columns(), 3);
	}

	// A click on a tile arms the place tool with the part; a click on the sheet places it (one undo step).
	TEST_FUNCTION(clickThenClickOnSheetPlaces)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		QLineEdit* filter = UnitTest::Gui::find<QLineEdit>("componentBrowser.filter");
		TEST_ASSERT(filter != nullptr);
		if (!filter)
			return;
		setSearch(*filter, QStringLiteral("lamp"));
		QToolButton* lamp = window.componentBrowser().tile(kLamp);
		TEST_ASSERT(lamp != nullptr);
		if (!lamp)
			return;
		TEST_ASSERT(UnitTest::Gui::click(lamp));
		PlaceTool* place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == QUuid::fromString(kLamp));

		const int steps = window.session().undoStack().count();
		clickGrid(window.sheetView(), QPointF(40, 30));
		TEST_COMPARE(definitionAt(window, QPoint(40, 30)), QUuid::fromString(kLamp));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);

		// Enter in the filter arms the first shown part.
		TEST_ASSERT(UnitTest::Gui::keyClick(&window.sheetView(), Qt::Key_Escape));
		setSearch(*filter, QStringLiteral("earth"));
		TEST_ASSERT(UnitTest::Gui::keyClick(filter, Qt::Key_Return));
		place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == QUuid::fromString(kEarth));

		// insert.part arms the tool as tool.place does.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("insert.part"), { { "definition", kCoil } }).ok);
		place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == QUuid::fromString(kCoil));
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("insert.part"), { { "definition", "no such part" } }).ok);
	}

	// A part dragged from a tile and dropped on the sheet is placed at the drop point: one edit.place, one undo step,
	// selected. In simulation mode the view refuses the drag.
	TEST_FUNCTION(dropPlacesPart)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		TEST_ASSERT(window.componentBrowser().tile(kCoil) != nullptr);
		// The tile's drag data (what a real drag carries).
		std::unique_ptr<QMimeData> data(ComponentBrowser::dragData(kCoil));
		TEST_ASSERT(data && data->hasFormat(QLatin1String(SheetView::kDefinitionMimeType)));
		if (!data)
			return;

		SheetView& view = window.sheetView();
		const int steps = window.session().undoStack().count();
		TEST_ASSERT(drop(view, QPointF(40.2, 29.7), *data));	// snapped to (40, 30)
		const Id placed = instanceAt(window, QPoint(40, 30));
		TEST_ASSERT(placed != 0);
		TEST_COMPARE(definitionAt(window, QPoint(40, 30)), QUuid::fromString(kCoil));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ placed });
		TEST_ASSERT(dynamic_cast<SelectTool*>(&view.tool()) != nullptr);	// the tool is not changed
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(instanceAt(window, QPoint(40, 30)), Id(0));

		// Other data is refused.
		QMimeData text;
		text.setText(kCoil);
		bool entered = true;
		TEST_ASSERT(!drop(view, QPointF(40, 30), text, &entered));
		TEST_ASSERT(!entered);

		// Simulation mode refuses drops.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(!drop(view, QPointF(40, 30), *data, &entered));
		TEST_ASSERT(!entered);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
		TEST_COMPARE(instanceAt(window, QPoint(40, 30)), Id(0));
	}

	// The Insert tab's group "Recently used": the last 6 placed parts, newest first, each once; a button arms the
	// place tool.
	TEST_FUNCTION(recentlyUsedUpdates)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		QToolButton* buttons[ComponentBrowser::kMaxRecent] = {};
		for (int n = 0; n < ComponentBrowser::kMaxRecent; ++n)
		{
			buttons[n] = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.insert.recent.%1").arg(n + 1));
			TEST_ASSERT_M(buttons[n] != nullptr, "recent button " + std::to_string(n + 1));
			if (!buttons[n])
				return;
			TEST_ASSERT(buttons[n]->isHidden());	// nothing placed yet
		}

		const QString parts[] = { kSupply, kPushbuttonNo, kCoil, kContactNo, kTimerOn, kLamp, kMotor };
		int x = 40;
		for (const QString& part : parts)
		{
			TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.place"), { { "definition", part }, { "x", x }, { "y", 30 } }).ok);
			x += 6;
		}
		const QList<QUuid> expected = { QUuid::fromString(kMotor), QUuid::fromString(kLamp), QUuid::fromString(kTimerOn),
										QUuid::fromString(kContactNo), QUuid::fromString(kCoil), QUuid::fromString(kPushbuttonNo) };
		TEST_ASSERT(window.componentBrowser().recentParts() == expected);
		for (int n = 0; n < ComponentBrowser::kMaxRecent; ++n)
		{
			TEST_ASSERT(!buttons[n]->isHidden());
			TEST_COMPARE(QUuid::fromString(buttons[n]->defaultAction()->data().toString()), expected[n]);
			TEST_ASSERT(!buttons[n]->defaultAction()->icon().isNull());
		}

		// Placing a recent part again moves it to the front; by English name too.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.place"), { { "definition", "Contactor / relay coil" }, { "x", 40 }, { "y", 40 } }).ok);
		TEST_COMPARE(window.componentBrowser().recentParts().size(), qsizetype(ComponentBrowser::kMaxRecent));
		TEST_COMPARE(window.componentBrowser().recentParts().front(), QUuid::fromString(kCoil));
		TEST_COMPARE(window.componentBrowser().recentParts().at(1), QUuid::fromString(kMotor));
		TEST_COMPARE(QUuid::fromString(buttons[0]->defaultAction()->data().toString()), QUuid::fromString(kCoil));

		// The place tool places through edit.place too.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.place"), { { "definition", kEarth } }).ok);
		clickGrid(window.sheetView(), QPointF(40, 50));
		TEST_COMPARE(window.componentBrowser().recentParts().front(), QUuid::fromString(kEarth));

		// A recent button arms the place tool with its part.
		TEST_ASSERT(UnitTest::Gui::triggerAction(buttons[1]->defaultAction()));
		PlaceTool* place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == QUuid::fromString(kCoil));
	}

	// A theme switch draws the thumbnails again.
	TEST_FUNCTION(thumbnailsFollowTheme)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		ComponentBrowser& browser = window.componentBrowser();
		TEST_ASSERT(browser.tile(kLamp) != nullptr);
		if (!browser.tile(kLamp))
			return;
		TEST_COMPARE(browser.theme(), window.appTheme().kind());
		const Theme::Kind other = browser.theme() == Theme::Kind::Dark ? Theme::Kind::Light : Theme::Kind::Dark;
		const QImage before = browser.tile(kLamp)->icon().pixmap(QSize(40, 40)).toImage();
		browser.setTheme(other);
		const QImage after = browser.tile(kLamp)->icon().pixmap(QSize(40, 40)).toImage();
		TEST_ASSERT(before != after);
		browser.setTheme(window.appTheme().kind());
		TEST_ASSERT(browser.tile(kLamp)->icon().pixmap(QSize(40, 40)).toImage() == before);
	}

	// The parts left the ribbon (D-051): no part button but the three Port parts of the group Block; the part actions
	// with their shortcuts stay.
	TEST_FUNCTION(ribbonHasNoParts)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		std::set<QString> named;	// by name: the ribbon may hold a button more than once (its group's popup)
		for (QToolButton* button : window.findChildren<QToolButton*>())
			if (button->objectName().startsWith(QStringLiteral("ribbon.tool.place.")))
				named.insert(button->objectName());
		const int partButtons = int(named.size());
		int ports = 0;
		for (const auto& [id, definition] : window.session().context().libraries.front().definitions())
			if (definition.behaviour == Keys::kPort)
				++ports;
		TEST_ASSERT(ports >= 3);	// at least in, out, bidirectional
		TEST_ASSERT_M(partButtons == ports, "part buttons: " + std::to_string(partButtons) + " of " + std::to_string(ports) + " ports");
		TEST_ASSERT(UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.tool.place.") + kLamp) == nullptr);
		QAction* lamp = window.findChild<QAction*>(QStringLiteral("tool.place.") + kLamp);
		TEST_ASSERT(lamp != nullptr && lamp->shortcut() == QKeySequence(Qt::Key_L));
	}

	// I-026: a '&' in a library or user text shows as it is, not as a mnemonic: the header of a project part's category
	// "Pumps & valves" (escaped "&&", no mnemonic key), and a sheet named "Power & Control" in its tab title.
	TEST_FUNCTION(ampersandShownLiterally)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		showBrowser(window);
		window.session().setThreaded(false);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("file.new")).ok);
		const QString part = window.session().run(QStringLiteral("part.new"), { { "name", "Pump" }, { "behaviour", "Load" }, { "category", "pumps" } }).data.toString();
		TEST_ASSERT(!part.isEmpty());
		TEST_ASSERT(window.session().run(QStringLiteral("definition.setInfo"),
										 { { "definition", part }, { "categoryName", QVariantMap{ { "en", "Pumps & valves" }, { "de", "Pumpen & Ventile" } } } }).ok);
		QApplication::processEvents();
		const QString category = uiLanguage() == QLatin1String("de") ? QStringLiteral("Pumpen & Ventile") : QStringLiteral("Pumps & valves");
		QToolButton* header = UnitTest::Gui::find<QToolButton>("componentBrowser.group.project.pumps.header");
		TEST_ASSERT(header != nullptr);
		if (!header)
			return;
		TEST_COMPARE(header->text(), mnemonicSafe(category));
		TEST_COMPARE(plainText(header->text()), category);
		TEST_ASSERT(QKeySequence::mnemonic(header->text()).isEmpty());	// no Alt+T: the '&' is shown

		// A tab title: the sheet's name with its '&'.
		QApplication::processEvents();
		const Project& project = window.session().context().project;
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root != nullptr && !root->sheets().empty());
		if (!root || root->sheets().empty())
			return;
		const QString name = QStringLiteral("Power & Control");
		TEST_ASSERT(window.session().run(QStringLiteral("sheet.rename"), { { "sheet", qulonglong(root->sheets().front().id()) }, { "name", name } }).ok);
		QApplication::processEvents();
		QTabWidget* tabs = window.centreArea().groupOf(&window.sheetView());
		TEST_ASSERT(tabs != nullptr);
		if (!tabs)
			return;
		const int index = tabs->indexOf(&window.sheetView());
		TEST_COMPARE(tabs->tabText(index), mnemonicSafe(name));
		TEST_ASSERT(QKeySequence::mnemonic(tabs->tabText(index)).isEmpty());
		TEST_COMPARE(tabs->tabToolTip(index), name);
	}

	// I-051: placing a library part (embedded into the project with its id) changes nothing the browser shows, so it
	// keeps its widgets: the scroll position, the open and collapsed sections, the tiles (the one clicked stays the same
	// widget). A rebuild (refresh) keeps the scroll position and the focused tile.
	TEST_FUNCTION(placingKeepsScrollAndTiles)
	{
		TEST_START;
		using namespace ComponentBrowserTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		ComponentBrowser& browser = window.componentBrowser();
		QScrollArea* scroll = UnitTest::Gui::find<QScrollArea>("componentBrowser.scroll");
		TEST_ASSERT(scroll != nullptr);
		if (!scroll)
			return;
		QScrollBar* bar = scroll->verticalScrollBar();
		// All sections open and the window not too tall: the tiles need the scroll bar.
		browser.setCollapsedSections({});
		window.resize(1100, 600);
		UnitTest::Gui::waitFor([bar]() { return bar->maximum() > 100; }, 3000);
		TEST_ASSERT_M(bar->maximum() > 100, QStringLiteral("scroll range %1, viewport %2, content %3")
												.arg(bar->maximum())
												.arg(scroll->viewport()->height())
												.arg(scroll->widget() ? scroll->widget()->height() : -1)
												.toStdString());
		// A library part the latch does not have yet (placing embeds it).
		QString part;
		for (const QString& candidate : { kMotor, kTimerOff, kTimerOn, kPushbuttonNo, kEarth, kLamp })
			if (part.isEmpty() && window.session().context().project.definitions().count(QUuid::fromString(candidate)) == 0 && browser.tile(candidate))
				part = candidate;
		TEST_ASSERT(!part.isEmpty());
		const QUuid motorId = QUuid::fromString(part);
		QToolButton* motor = browser.tile(part);
		TEST_ASSERT(motor != nullptr);
		if (!motor)
			return;
		// Scrolled down so far that the motor's tile is in view.
		scroll->ensureWidgetVisible(motor);
		QApplication::processEvents();
		const int scrolled = bar->value();
		TEST_ASSERT_M(scrolled > 0, QStringLiteral("scrolled %1").arg(scrolled).toStdString());
		const QStringList collapsed = browser.collapsedSections();
		const std::multiset<QString> shown = browser.shownParts();

		TEST_ASSERT(UnitTest::Gui::click(motor));
		PlaceTool* place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == motorId);
		const int steps = window.session().undoStack().count();
		clickGrid(window.sheetView(), QPointF(40, 30));
		QApplication::processEvents();
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_ASSERT(window.session().context().project.definitions().count(motorId) == 1);	// embedded
		TEST_COMPARE(bar->value(), scrolled);
		TEST_ASSERT(browser.tile(part) == motor);	// the same widget: no rebuild
		TEST_ASSERT(browser.collapsedSections() == collapsed);
		TEST_ASSERT(browser.shownParts() == shown);
		TEST_ASSERT(browser.section(QStringLiteral("project")) == nullptr || !sectionShown(browser, QStringLiteral("project")));
		// Undo takes the part out again: still nothing changes.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		QApplication::processEvents();
		TEST_COMPARE(bar->value(), scrolled);
		TEST_ASSERT(browser.tile(part) == motor);

		// A rebuild keeps the position and the focused tile (a new widget for the same part).
		motor->setFocus(Qt::OtherFocusReason);
		TEST_ASSERT(window.focusWidget() == motor);
		browser.refresh();
		UnitTest::Gui::waitFor([bar, scrolled]() { return bar->value() == scrolled; }, 3000);	// the new content is laid out over a few passes
		TEST_COMPARE(bar->value(), scrolled);
		QToolButton* rebuilt = browser.tile(part);
		TEST_ASSERT(rebuilt != nullptr && window.focusWidget() == rebuilt);
		TEST_ASSERT(browser.collapsedSections() == collapsed);
	}
};

TEST_INSTANTIATE(TST_componentBrowser);
