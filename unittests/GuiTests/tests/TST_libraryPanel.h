// @file TST_libraryPanel.h
// @brief The Library panel (T-044): the search narrows the list (name, tag letter, category) and so does the tree;
// a click on a part then a click on the sheet places it; a dropped part is placed with one undo step; the Insert
// tab's recently used parts follow placing; thumbnails are drawn again on a theme switch. Synthetic input, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QDropEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <memory>
#include <set>

namespace LibraryPanelTestHelpers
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

	// The definition ids of the shown list entries.
	inline std::multiset<QString> shownParts(QListWidget& list)
	{
		std::multiset<QString> shown;
		for (int k = 0; k < list.count(); ++k)
			if (!list.item(k)->isHidden())
				shown.insert(list.item(k)->data(LibraryPanel::kDefinitionRole).toString());
		return shown;
	}

	// The shown entry of a part (null when there is none).
	inline QListWidgetItem* shownItem(QListWidget& list, const QString& definition)
	{
		for (int k = 0; k < list.count(); ++k)
			if (!list.item(k)->isHidden() && list.item(k)->data(LibraryPanel::kDefinitionRole).toString() == definition)
				return list.item(k);
		return nullptr;
	}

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

	// Shows the panel and opens the latch example (unthreaded); the view shows (-2, -2) at its top left.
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
}

class TST_libraryPanel : public UnitTest::Test
{
	TEST_CLASS(TST_libraryPanel)
public:
	TST_libraryPanel()
		: Test("TST_libraryPanel")
	{
		ADD_TEST(TST_libraryPanel::searchFiltersList);
		ADD_TEST(TST_libraryPanel::clickThenClickOnSheetPlaces);
		ADD_TEST(TST_libraryPanel::dropPlacesPart);
		ADD_TEST(TST_libraryPanel::recentlyUsedUpdates);
		ADD_TEST(TST_libraryPanel::thumbnailsFollowTheme);
	}

private:
	TEST_FUNCTION(searchFiltersList)
	{
		TEST_START;
		using namespace LibraryPanelTestHelpers;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(UnitTest::Gui::find<QDockWidget>("dock.library") != nullptr);
		QLineEdit* search = UnitTest::Gui::find<QLineEdit>("library.search");
		QTreeWidget* tree = UnitTest::Gui::find<QTreeWidget>("library.tree");
		QListWidget* list = UnitTest::Gui::find<QListWidget>("library.list");
		TEST_ASSERT(search && tree && list);
		if (!search || !tree || !list)
			return;

		// Nothing open: the standard library's 24 parts, each with a thumbnail; the shortcut in the tooltip.
		TEST_COMPARE(shownParts(*list).size(), std::size_t(24));
		TEST_ASSERT(!shownItem(*list, kLamp)->icon().isNull());
		TEST_ASSERT(shownItem(*list, kLamp)->toolTip().contains(QStringLiteral("(L)")));
		// An edited part shortcut (T-052 settings) shows in the tooltip at once.
		AppSettingsStore& settings = AppSettingsStore::instance();
		TEST_ASSERT(settings.setPartShortcut(QUuid::fromString(kLamp), QKeySequence(Qt::SHIFT | Qt::Key_L)));
		TEST_ASSERT(shownItem(*list, kLamp)->toolTip().contains(QKeySequence(Qt::SHIFT | Qt::Key_L).toString(QKeySequence::NativeText)));
		TEST_ASSERT(settings.setPartShortcut(QUuid::fromString(kLamp), QKeySequence(Qt::Key_L)));
		TEST_ASSERT(shownItem(*list, kLamp)->toolTip().contains(QStringLiteral("(L)")));

		// The key / (view.searchParts) shows the panel and focuses the search field.
		QAction* searchParts = window.actionHub().action(QStringLiteral("view.searchParts"));
		TEST_ASSERT(searchParts != nullptr);
		if (!searchParts)
			return;
		TEST_COMPARE(searchParts->shortcut(), QKeySequence(Qt::Key_Slash));
		TEST_ASSERT(UnitTest::Gui::triggerAction(searchParts));
		TEST_ASSERT(!UnitTest::Gui::find<QDockWidget>("dock.library")->isHidden());
		TEST_ASSERT(window.focusWidget() == search);

		// By name (English or the UI language).
		setSearch(*search, QStringLiteral("lamp"));
		TEST_ASSERT(shownParts(*list) == std::multiset<QString>{ kLamp });
		// By tag letter: K is the timers, not the lamp (P); Q is the coil (IEC 81346-2, T-102).
		setSearch(*search, QStringLiteral("k"));
		const std::multiset<QString> byTag = shownParts(*list);
		for (const QString& part : { kTimerOn, kTimerOff })
			TEST_ASSERT_M(byTag.count(part) == 1, "tag letter K: " + part.toStdString());
		TEST_ASSERT(byTag.count(kLamp) == 0);
		setSearch(*search, QStringLiteral("q"));
		TEST_ASSERT(shownParts(*list).count(kCoil) == 1);
		// By category.
		setSearch(*search, QStringLiteral("loads"));
		const std::multiset<QString> byCategory = shownParts(*list);
		TEST_ASSERT(byCategory.count(kLamp) == 1 && byCategory.count(kMotor) == 1);
		TEST_ASSERT(byCategory.count(kSupply) == 0 && byCategory.count(kCoil) == 0);
		setSearch(*search, QStringLiteral("no such part"));
		TEST_ASSERT(shownParts(*list).empty());
		search->clear();
		TEST_COMPARE(shownParts(*list).size(), std::size_t(24));

		// The tree narrows to a category; tree items without a shown part hide, except the selected one.
		QTreeWidgetItem* sources = nullptr;
		QTreeWidgetItem* transformers = nullptr;
		for (QTreeWidgetItemIterator it(tree); *it; ++it)
		{
			if ((*it)->data(0, LibraryPanel::kCategoryRole).toString() == QLatin1String("sources"))
				sources = *it;
			if ((*it)->data(0, LibraryPanel::kCategoryRole).toString() == QLatin1String("transformers"))
				transformers = *it;
		}
		TEST_ASSERT(sources != nullptr && transformers != nullptr);
		if (!sources || !transformers)
			return;
		tree->setCurrentItem(sources);
		const std::multiset<QString> inSources = shownParts(*list);
		TEST_ASSERT(inSources.count(kSupply) == 1 && inSources.count(kEarth) == 1 && inSources.count(kLamp) == 0);
		setSearch(*search, QStringLiteral("lamp"));
		TEST_ASSERT(shownParts(*list).empty());
		TEST_ASSERT(!sources->isHidden() && sources->isSelected());
		TEST_ASSERT(transformers->isHidden());
		tree->clearSelection();
		TEST_ASSERT(shownParts(*list) == std::multiset<QString>{ kLamp });
		search->clear();

		// With a project open, its parts form a source of their own; the list still shows every part once.
		TEST_ASSERT(openLatch(window));
		TEST_COMPARE(shownParts(*list).size(), std::size_t(24));
		bool projectSource = false;
		for (int t = 0; t < tree->topLevelItemCount(); ++t)
			projectSource = projectSource || tree->topLevelItem(t)->data(0, LibraryPanel::kSourceRole).toInt() == LibraryPanel::kProjectSource;
		TEST_ASSERT(projectSource);
	}

	// A click on a list entry arms the place tool with the part; a click on the sheet places it (one undo step).
	TEST_FUNCTION(clickThenClickOnSheetPlaces)
	{
		TEST_START;
		using namespace LibraryPanelTestHelpers;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(openLatch(window));
		QLineEdit* search = UnitTest::Gui::find<QLineEdit>("library.search");
		QListWidget* list = UnitTest::Gui::find<QListWidget>("library.list");
		TEST_ASSERT(search && list);
		if (!search || !list)
			return;
		setSearch(*search, QStringLiteral("lamp"));
		QListWidgetItem* lamp = shownItem(*list, kLamp);
		TEST_ASSERT(lamp != nullptr);
		if (!lamp)
			return;
		list->scrollToItem(lamp);
		TEST_ASSERT(UnitTest::Gui::clickAt(list->viewport(), list->visualItemRect(lamp).center()));
		PlaceTool* place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == QUuid::fromString(kLamp));

		const int steps = window.session().undoStack().count();
		clickGrid(window.sheetView(), QPointF(40, 30));
		TEST_COMPARE(definitionAt(window, QPoint(40, 30)), QUuid::fromString(kLamp));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);

		// insert.part arms the tool as tool.place does.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("insert.part"), { { "definition", kCoil } }).ok);
		place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == QUuid::fromString(kCoil));
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("insert.part"), { { "definition", "no such part" } }).ok);
	}

	// A part dragged from the list and dropped on the sheet is placed at the drop point: one edit.place, one undo step,
	// selected. In simulation mode the view refuses the drag.
	TEST_FUNCTION(dropPlacesPart)
	{
		TEST_START;
		using namespace LibraryPanelTestHelpers;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(openLatch(window));
		QListWidget* list = UnitTest::Gui::find<QListWidget>("library.list");
		TEST_ASSERT(list != nullptr);
		if (!list)
			return;
		QListWidgetItem* coil = shownItem(*list, kCoil);
		TEST_ASSERT(coil != nullptr);
		if (!coil)
			return;
		// The list's drag data (what a real drag carries).
		std::unique_ptr<QMimeData> data(list->model()->mimeData({ list->indexFromItem(coil) }));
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
		using namespace LibraryPanelTestHelpers;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(openLatch(window));
		QToolButton* buttons[LibraryPanel::kMaxRecent] = {};
		for (int n = 0; n < LibraryPanel::kMaxRecent; ++n)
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
		TEST_ASSERT(window.libraryPanel().recentParts() == expected);
		for (int n = 0; n < LibraryPanel::kMaxRecent; ++n)
		{
			TEST_ASSERT(!buttons[n]->isHidden());
			TEST_COMPARE(QUuid::fromString(buttons[n]->defaultAction()->data().toString()), expected[n]);
			TEST_ASSERT(!buttons[n]->defaultAction()->icon().isNull());
		}

		// Placing a recent part again moves it to the front; by English name too.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.place"), { { "definition", "Contactor / relay coil" }, { "x", 40 }, { "y", 40 } }).ok);
		TEST_COMPARE(window.libraryPanel().recentParts().size(), qsizetype(LibraryPanel::kMaxRecent));
		TEST_COMPARE(window.libraryPanel().recentParts().front(), QUuid::fromString(kCoil));
		TEST_COMPARE(window.libraryPanel().recentParts().at(1), QUuid::fromString(kMotor));
		TEST_COMPARE(QUuid::fromString(buttons[0]->defaultAction()->data().toString()), QUuid::fromString(kCoil));

		// The place tool places through edit.place too.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("tool.place"), { { "definition", kEarth } }).ok);
		clickGrid(window.sheetView(), QPointF(40, 50));
		TEST_COMPARE(window.libraryPanel().recentParts().front(), QUuid::fromString(kEarth));

		// A recent button arms the place tool with its part.
		TEST_ASSERT(UnitTest::Gui::triggerAction(buttons[1]->defaultAction()));
		PlaceTool* place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == QUuid::fromString(kCoil));
	}

	// A theme switch draws the thumbnails again (list, part actions of the Insert tab).
	TEST_FUNCTION(thumbnailsFollowTheme)
	{
		TEST_START;
		using namespace LibraryPanelTestHelpers;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		QListWidget* list = UnitTest::Gui::find<QListWidget>("library.list");
		TEST_ASSERT(list != nullptr);
		if (!list)
			return;
		LibraryPanel& panel = window.libraryPanel();
		TEST_COMPARE(panel.theme(), window.appTheme().kind());
		const Theme::Kind other = panel.theme() == Theme::Kind::Dark ? Theme::Kind::Light : Theme::Kind::Dark;
		const QImage before = shownItem(*list, kLamp)->icon().pixmap(QSize(40, 40)).toImage();
		panel.setTheme(other);
		const QImage after = shownItem(*list, kLamp)->icon().pixmap(QSize(40, 40)).toImage();
		TEST_ASSERT(before != after);
		panel.setTheme(window.appTheme().kind());
		TEST_ASSERT(shownItem(*list, kLamp)->icon().pixmap(QSize(40, 40)).toImage() == before);
	}
};

TEST_INSTANTIATE(TST_libraryPanel);
