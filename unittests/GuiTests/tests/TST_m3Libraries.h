// @file TST_m3Libraries.h
// @brief GUI M3 acceptance (T-090), libraries and lock: "Delayed light" exported from inside A1 with Tools > Export to
// library, the export folder made the user library folder, the block listed in the Library panel under its source and
// placed from there read-only (breadcrumb marker, an edit inside refused), the project saved and reopened after the
// library moved on to revision 2: the update prompt brings it in (T-082 to T-084); Make Local Copy in the Project panel
// makes it editable. Lock (T-085): Block > Lock inside A1, the block left, entering it refused with the reason, the
// lock icon in the Project panel, the saved file holding the body protected, the reopened project simulating as
// before. Known gap (CS_M3_GAPS): no way in the GUI to unlock a locked block once it is left. Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "KeyRouting.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "tests/TST_m3Helpers.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <memory>

namespace M3LibrariesTestHelpers
{
	using namespace CircuitSimulator;

	// File > Save As to `path` (the path prompt answers for the file dialog).
	inline bool saveAs(MainWindow& window, const QString& path)
	{
		window.files().setPathPrompt([path](bool, const QString&) { return path; });
		return M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.saveAs")) && window.session().isClean();
	}

	// File > New, then File > Open `path` (the path prompt answers for the file dialog).
	inline bool reopen(MainWindow& window, const QString& path)
	{
		window.files().setPathPrompt([path](bool, const QString&) { return path; });
		if (!M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.new")))
			return false;
		if (!M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.open")))
			return false;
		QApplication::processEvents();
		const QString opened = window.session().context().path;
		return QFileInfo(opened).canonicalFilePath() == QFileInfo(path).canonicalFilePath();
	}

	// The Project panel's context menu entry `name` ("project.menu.<name>") on the block `definition`; null when absent.
	inline QAction* blockMenuAction(ProjectNavigator& navigator, std::unique_ptr<QMenu>& menu, const QUuid& definition, const QString& name)
	{
		QTreeWidgetItem* item = BlockLockUiTestHelpers::blockItem(navigator, definition);
		if (!item)
			return nullptr;
		menu.reset(navigator.contextMenu(item));
		return ProjectNavigatorTestHelpers::menuAction(*menu, name);
	}
}

class TST_m3Libraries : public UnitTest::Test
{
	TEST_CLASS(TST_m3Libraries)
public:
	TST_m3Libraries()
		: Test("TST_m3Libraries")
	{
		ADD_TEST(TST_m3Libraries::exportPlaceReadOnlyAndUpdate);
		ADD_TEST(TST_m3Libraries::lockRefusesEntryAndSurvivesSave);
		if (M3TestHelpers::gapsEnabled())
		{
			ADD_TEST(TST_m3Libraries::gapUnlockAfterLeaving);
		}
	}

private:
	TEST_FUNCTION(exportPlaceReadOnlyAndUpdate)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace M3LibrariesTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		QFile::remove(QDir(AppSettingsStore::directory()).filePath(QStringLiteral("libraryStay.json")));
		LibraryUiTestHelpers::LibraryFolders folders(QStringList{});
		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;

		// Tools > Export to library from inside A1: "Delayed light" with "Timer stage" into Lights.csim.
		TEST_ASSERT(doubleClickOn(window.sheetView(), QStringLiteral("A1")));
		TEST_ASSERT(NavigationTestHelpers::at(window.sheetView(), ids.light, { ids.a1 }));
		LibraryTools* tools = window.findChild<LibraryTools*>(QStringLiteral("libraryTools"));
		TEST_ASSERT(tools != nullptr);
		if (!tools)
			return;
		const QString file = QDir(folder.path()).filePath(QStringLiteral("Lights.csim"));
		tools->setFilePrompt([file](bool) { return file; });
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.tools"), QStringLiteral("library.export")));
		Project library;
		Diagnostic problem;
		TEST_ASSERT(loadLibrary(file, library, problem));
		TEST_ASSERT(library.definition(ids.light) != nullptr && library.definition(ids.stage) != nullptr);

		// A new project; the folder becomes the user library folder (Settings > Library folders): the Library panel
		// lists the source "Lights" with both blocks.
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.new")));
		TEST_ASSERT(project.definition(ids.light) == nullptr);
		AppSettingsStore::instance().setLibraryFolders({ folder.path() });
		TEST_ASSERT(showPanel(window, QStringLiteral("library")));
		QTreeWidget* tree = UnitTest::Gui::find<QTreeWidget>("library.tree");
		bool listed = false;
		for (int t = 0; tree && t < tree->topLevelItemCount(); ++t)
			listed = listed || tree->topLevelItem(t)->text(0) == QStringLiteral("Lights");
		TEST_ASSERT_M(listed, "the source Lights is listed");
		TEST_ASSERT(LibraryUiTestHelpers::libraryItem(window, ids.stage) != nullptr);
		QListWidgetItem* entry = LibraryUiTestHelpers::libraryItem(window, ids.light);
		QListWidget* list = UnitTest::Gui::find<QListWidget>("library.list");
		TEST_ASSERT(entry != nullptr && list != nullptr);
		if (!entry || !list)
			return;

		// Placed from the panel: embedded read-only, with its origin.
		SheetView& view = window.sheetView();
		view.setZoom(1, QPointF());
		view.setOrigin(QPointF(-2, -2));
		list->scrollToItem(entry);
		TEST_ASSERT(UnitTest::Gui::clickAt(list->viewport(), list->visualItemRect(entry).center()));
		ParityTestHelpers::clickGrid(view, QPointF(20, 10));
		TEST_ASSERT(UnitTest::Gui::keyClick(&view, Qt::Key_Escape));
		const Id placed = LibraryUiTestHelpers::rootInstanceOf(window, ids.light);
		TEST_ASSERT(placed != 0);
		for (const QUuid& id : { ids.light, ids.stage })
			TEST_ASSERT(project.definition(id) && project.definition(id)->readOnly() && project.definition(id)->origin.name == QStringLiteral("Lights"));

		// Inside it: the breadcrumb says read-only; a lamp placed there (key L and a click) is refused, nothing changes.
		const std::optional<QPointF> placedAt = view.viewportPosition(placed);
		TEST_ASSERT(placedAt && UnitTest::Gui::doubleClickAt(&view, placedAt->toPoint()));
		TEST_ASSERT(NavigationTestHelpers::at(view, ids.light, { placed }));
		QLabel* readOnly = UnitTest::Gui::find<QLabel>(view.objectName() + QStringLiteral(".breadcrumb.readOnly"));
		TEST_ASSERT(readOnly && !readOnly->isHidden() && readOnly->toolTip().contains(QStringLiteral("Lights")));
		const int steps = session.undoStack().count();
		const std::size_t parts = project.definition(ids.light)->sheets().front().instances().size();
		ParityTestHelpers::key(window, QKeySequence(Qt::Key_L));
		ParityTestHelpers::clickGrid(view, QPointF(30, 2));
		UnitTest::Gui::keyClick(&view, Qt::Key_Escape);
		TEST_COMPARE(session.undoStack().count(), steps);
		TEST_COMPARE(project.definition(ids.light)->sheets().front().instances().size(), parts);
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::ALT | Qt::Key_Up)));

		// Saved; the library moves on to revision 2; reopened, the update prompt offers it and Update brings it in.
		const QString consumer = QDir(folder.path()).filePath(QStringLiteral("consumer.csim"));
		TEST_ASSERT(saveAs(window, consumer));
		TEST_ASSERT(QFileInfo::exists(consumer));
		TEST_ASSERT(LibraryUpdateUiTestHelpers::bump(file, ids.light, 2));
		TEST_ASSERT(reopen(window, consumer));
		UpdateFromLibraryDialog* dialog = nullptr;
		TEST_ASSERT(UnitTest::Gui::waitFor([&window, &dialog]() { return (dialog = LibraryUpdateUiTestHelpers::shownDialog(window)) != nullptr; }));
		if (!dialog)
			return;
		TEST_COMPARE(dialog->list().topLevelItemCount(), 1);
		TEST_ASSERT(LibraryUpdateUiTestHelpers::click(*dialog, "updateFromLibrary.update"));
		TEST_ASSERT(LibraryUpdateUiTestHelpers::shownDialog(window) == nullptr);
		const Definition* light = project.definition(ids.light);
		TEST_ASSERT(light && light->revision == 2 && light->origin.revision == 2);
		TEST_COMPARE(LibraryUiTestHelpers::rootInstanceOf(window, ids.light), placed);

		// Project panel > Make Local Copy: no origin any more, editable.
		TEST_ASSERT(showPanel(window, QStringLiteral("project")));
		ProjectNavigator& navigator = window.projectNavigator();
		ProjectNavigatorTestHelpers::settle(navigator);
		std::unique_ptr<QMenu> menu;
		QAction* makeLocal = blockMenuAction(navigator, menu, ids.light, QStringLiteral("makeLocal"));
		TEST_ASSERT(makeLocal && makeLocal->isEnabled());
		if (!makeLocal)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(makeLocal));
		// The copy has an id of its own; A1 now places it, and the library definition (no longer placed) is gone.
		TEST_ASSERT(project.definition(ids.light) == nullptr);
		const Instance* instance = project.definition(project.root)->instance(placed);
		const Definition* local = instance ? project.definition(instance->definition) : nullptr;
		TEST_ASSERT(local && !local->readOnly() && local->origin.empty());
	}

	TEST_FUNCTION(lockRefusesEntryAndSurvivesSave)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace M3LibrariesTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		ProjectSession& session = window.session();
		const Project& project = session.context().project;
		SheetView& view = window.sheetView();

		// Block > Lock inside A1: checked, the view stays; Alt+Up leaves.
		TEST_ASSERT(doubleClickOn(view, QStringLiteral("A1")));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.block"), QStringLiteral("block.lock")));
		TEST_ASSERT(project.definition(ids.light)->locked);
		TEST_ASSERT(NavigationTestHelpers::at(view, ids.light, { ids.a1 }));
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::ALT | Qt::Key_Up)));
		TEST_ASSERT(NavigationTestHelpers::at(view, ids.root, {}));

		// Entering it again is refused with the reason in the status bar; the Project panel shows the lock.
		window.statusBar()->clearMessage();
		TEST_ASSERT(doubleClickOn(view, QStringLiteral("A2")));
		TEST_ASSERT(NavigationTestHelpers::at(view, ids.root, {}));
		TEST_ASSERT(!window.statusBar()->currentMessage().isEmpty());
		TEST_ASSERT(showPanel(window, QStringLiteral("project")));
		ProjectNavigatorTestHelpers::settle(window.projectNavigator());
		QTreeWidgetItem* item = BlockLockUiTestHelpers::blockItem(window.projectNavigator(), ids.light);
		TEST_ASSERT(item && !item->icon(0).isNull());

		// Saved: the body is protected, the inner tags are not in the file.
		const QString path = QDir(folder.path()).filePath(QStringLiteral("locked.csim"));
		TEST_ASSERT(saveAs(window, path));
		QFile saved(path);
		TEST_ASSERT(saved.open(QIODevice::ReadOnly));
		const QByteArray text = saved.readAll();
		saved.close();
		TEST_ASSERT(text.contains("\"protected\""));
		TEST_ASSERT(!text.contains("\"H1\""));

		// Reopened: still locked, and it runs as before (A1's lamp 2 s after S1).
		TEST_ASSERT(reopen(window, path));
		Nested again;
		TEST_ASSERT(readNested(window, again));
		TEST_ASSERT(project.definition(again.light) && project.definition(again.light)->locked);
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(session.context().simulating());
		TEST_ASSERT(focusAndFit(window, window.sheetView()));
		const std::optional<QPointF> s1 = window.sheetView().viewportPosition(QStringLiteral("S1"));
		TEST_ASSERT(s1 && UnitTest::Gui::clickAt(&window.sheetView(), s1->toPoint()));
		TEST_ASSERT(ParityTestHelpers::advance(session, 1.9));
		TEST_ASSERT(!ParityTestHelpers::flag(session, QStringLiteral("A1/H1.on")));
		TEST_ASSERT(ParityTestHelpers::advance(session, 0.2));
		TEST_ASSERT(ParityTestHelpers::flag(session, QStringLiteral("A1/H1.on")));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));
	}

	// Known gap (04 section 8, M3-plan Q4: "anyone can unlock until M8"): a locked block that is not shown cannot be
	// unlocked in the GUI. The Lock toggle lives on the Block tab, which shows only inside the block, and entering a
	// locked block is refused; the Project panel's context menu has no Unlock. Only Undo (right after locking) or the
	// command line (block.unlock) do it. Expected: an Unlock entry on the locked block (Project panel), enabled.
	TEST_FUNCTION(gapUnlockAfterLeaving)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace M3TestHelpers;
		using namespace M3LibrariesTestHelpers;
		using NestedSliceUiTestHelpers::doubleClickOn;

		MainWindow window;
		Nested ids;
		TEST_ASSERT(openNested(window, ids));
		const Project& project = window.session().context().project;
		SheetView& view = window.sheetView();
		TEST_ASSERT(doubleClickOn(view, QStringLiteral("A1")));
		TEST_ASSERT(clickRibbon(QStringLiteral("ribbon.tab.block"), QStringLiteral("block.lock")));
		TEST_ASSERT(KeyRoutingTestHelpers::pressKey(window, view, QKeySequence(Qt::ALT | Qt::Key_Up)));
		TEST_ASSERT(project.definition(ids.light)->locked);

		TEST_ASSERT(showPanel(window, QStringLiteral("project")));
		ProjectNavigatorTestHelpers::settle(window.projectNavigator());
		std::unique_ptr<QMenu> menu;
		QAction* unlock = blockMenuAction(window.projectNavigator(), menu, ids.light, QStringLiteral("unlock"));
		TEST_ASSERT_M(unlock != nullptr && unlock->isEnabled(), "an enabled Unlock entry on the locked block");
		if (unlock)
			UnitTest::Gui::triggerAction(unlock);
		TEST_ASSERT(!project.definition(ids.light)->locked);
	}
};

TEST_INSTANTIATE(TST_m3Libraries);
