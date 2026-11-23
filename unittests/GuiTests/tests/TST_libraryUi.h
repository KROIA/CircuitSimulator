// @file TST_libraryUi.h
// @brief Libraries in the UI (T-083) on the fixture unittests/fixtures/nestedSlice.csim: a library file in a library
// folder (the block "Light" exported with library.export) shows in the component browser as a group with its blocks;
// placing its block from the browser embeds it with its dependencies and the library as origin (one undo step); inside it the
// breadcrumb shows "read-only" and edits are refused; the Tools tab opens a library through the (injected) launcher,
// exports the shown block through the (injected) file prompt and has Update from library enabled (T-084). Unthreaded,
// no sleeps, no second process. A library file that fails to load gives library.unreadable in Messages (T-097).
#pragma once

#include "CircuitSimulator.h"
#include "ForeignInputGuard.h"
#include "TST_componentBrowser.h"
#include "TST_navigation.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTableWidget>
#include <QToolButton>

namespace LibraryUiTestHelpers
{
	using namespace CircuitSimulator;

	inline QString idText(const QUuid& id)
	{
		return id.toString(QUuid::WithoutBraces);
	}

	// Sets the library folders for one test and clears them at the end.
	struct LibraryFolders
	{
		explicit LibraryFolders(const QStringList& folders) { AppSettingsStore::instance().setLibraryFolders(folders); }
		~LibraryFolders() { AppSettingsStore::instance().setLibraryFolders({}); }
	};

	// The shown component browser tile of `definition` from a user library source (null when there is none).
	inline QToolButton* libraryItem(MainWindow& window, const QUuid& definition)
	{
		ComponentBrowser& browser = window.componentBrowser();
		const std::vector<Project>& libraries = window.session().context().libraries;
		for (int source = 0; source < int(libraries.size()); ++source)
			if (!browser.libraryFile(source).isEmpty())
				if (QToolButton* tile = browser.tile(idText(definition), source))
					return tile;
		return nullptr;
	}

	// Opens the fixture, exports "Light" (with "Stage") into `folder`/Lights.csim, starts a new project and makes
	// `folder` the library folder. The view shows (-2, -2) at its top left.
	inline bool prepare(MainWindow& window, NavigationTestHelpers::Fixture& ids, const QString& folder, QString& file)
	{
		if (!NavigationTestHelpers::openFixture(window, ids))
			return false;
		file = QDir(folder).filePath(QStringLiteral("Lights.csim"));
		if (!window.session().run(QStringLiteral("library.export"), { { "definition", idText(ids.light) }, { "file", file } }).ok)
			return false;
		if (!window.session().run(QStringLiteral("file.new")).ok)
			return false;
		AppSettingsStore::instance().setLibraryFolders({ folder });
		window.actionHub().run(QStringLiteral("view.panel.library"), { { "visible", true } });
		window.sheetView().setZoom(1, QPointF());
		window.sheetView().setOrigin(QPointF(-2, -2));
		QApplication::processEvents();
		return true;
	}

	// The root's instance of `definition` (0 = none).
	inline Id rootInstanceOf(MainWindow& window, const QUuid& definition)
	{
		const Project& project = window.session().context().project;
		const Definition* root = project.definition(project.root);
		if (root)
			for (const Sheet& sheet : root->sheets())
				for (const Instance& instance : sheet.instances())
					if (instance.definition == definition)
						return instance.id();
		return 0;
	}
}

class TST_libraryUi : public UnitTest::Test
{
	TEST_CLASS(TST_libraryUi)
public:
	TST_libraryUi()
		: Test("TST_libraryUi")
	{
		ADD_TEST(TST_libraryUi::folderLibraryShowsAndPlacingEmbeds);
		ADD_TEST(TST_libraryUi::readOnlyBreadcrumbAndRefusedEdit);
		ADD_TEST(TST_libraryUi::toolsTab);
		ADD_TEST(TST_libraryUi::unreadableLibraryWarns);
	}

private:
	// The library file shows as a group with its blocks; a click on its block and one on the sheet embed it with
	// its dependencies, each with the library as origin, in one undo step.
	TEST_FUNCTION(folderLibraryShowsAndPlacingEmbeds)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		LibraryFolders folders(QStringList{});
		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		QString file;
		TEST_ASSERT(prepare(window, ids, folder.path(), file));
		Project library;
		Diagnostic problem;
		TEST_ASSERT(loadLibrary(file, library, problem));

		// A group titled with the library's title (the file's base name), the file as tooltip; both blocks listed under
		// Blocks.
		QWidget* group = window.componentBrowser().section(QStringLiteral("library:") + QFileInfo(file).canonicalFilePath());
		TEST_ASSERT(group != nullptr && group->objectName() == QLatin1String("componentBrowser.group.library.1") && !group->isHidden());
		QToolButton* header = UnitTest::Gui::find<QToolButton>("componentBrowser.group.library.1.header");
		TEST_ASSERT(header != nullptr);
		if (!header)
			return;
		TEST_COMPARE(header->text(), QStringLiteral("Lights"));
		TEST_COMPARE(header->toolTip(), QDir::toNativeSeparators(QFileInfo(file).canonicalFilePath()));
		TEST_ASSERT(libraryItem(window, ids.stage) != nullptr);
		QToolButton* light = libraryItem(window, ids.light);
		TEST_ASSERT(light != nullptr);
		if (!light)
			return;
		QWidget* blocks = UnitTest::Gui::find<QWidget>("componentBrowser.group.library.1.blocks");	// one level (T-161)
		TEST_ASSERT(blocks != nullptr && blocks->isAncestorOf(light));
		// I-029: one Blocks category header in the group; the library's Port parts sit under it too.
		{
			QToolButton* blocksHeader = UnitTest::Gui::find<QToolButton>("componentBrowser.group.library.1.blocks.header");
			TEST_ASSERT(blocksHeader != nullptr);
			static const QRegularExpression categoryHeader(QStringLiteral("^componentBrowser\\.group\\.library\\.1\\.[^.]+\\.header$"));
			int sameName = 0;
			for (QToolButton* button : window.componentBrowser().findChildren<QToolButton*>())
				if (blocksHeader && categoryHeader.match(button->objectName()).hasMatch() && button->text() == blocksHeader->text())
					++sameName;
			TEST_COMPARE(sameName, 1);
			bool offersPort = false;
			for (const auto& [id, definition] : library.definitions())
				offersPort = offersPort || (definition.behaviour == Keys::kPort && !definition.readOnly());
			TEST_ASSERT(offersPort);	// the exported block's Port parts: without them the test shows no merge
			TEST_ASSERT(UnitTest::Gui::find<QWidget>("componentBrowser.group.library.1.blocks.ports") == nullptr);	// no second level (T-161)
		}
		TEST_ASSERT(UnitTest::Gui::click(light));
		PlaceTool* place = dynamic_cast<PlaceTool*>(&window.sheetView().tool());
		TEST_ASSERT(place != nullptr && place->definition() == ids.light);
		const int steps = window.session().undoStack().count();
		ComponentBrowserTestHelpers::clickGrid(window.sheetView(), QPointF(20, 10));
		TEST_ASSERT(rootInstanceOf(window, ids.light) != 0);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);

		const Project& project = window.session().context().project;
		for (const QUuid& id : { ids.light, ids.stage })
		{
			const Definition* embedded = project.definition(id);
			TEST_ASSERT(embedded != nullptr);
			if (!embedded)
				continue;
			TEST_ASSERT(embedded->readOnly());
			TEST_COMPARE(embedded->origin.library, library.id);
			TEST_COMPARE(embedded->origin.name, QStringLiteral("Lights"));
		}
		// Undo takes the instance and the embedded definitions away again.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(window.session().context().project.definition(ids.light) == nullptr);
	}

	// Inside the embedded block the breadcrumb shows "read-only"; an edit there is refused (edit.readOnlyDefinition).
	// An own block shows no marker.
	TEST_FUNCTION(readOnlyBreadcrumbAndRefusedEdit)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryUiTestHelpers;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		LibraryFolders folders(QStringList{});
		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		QString file;
		TEST_ASSERT(prepare(window, ids, folder.path(), file));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.place"), { { "definition", idText(ids.light) }, { "x", 20 }, { "y", 10 } }).ok);
		const Id placed = rootInstanceOf(window, ids.light);
		TEST_ASSERT(placed != 0);

		SheetView& view = window.sheetView();
		const QString marker = view.objectName() + QStringLiteral(".breadcrumb.readOnly");
		TEST_ASSERT(view.openInstance(placed));
		QApplication::processEvents();
		QLabel* readOnly = UnitTest::Gui::find<QLabel>(marker);
		TEST_ASSERT(readOnly != nullptr);
		if (!readOnly)
			return;
		TEST_ASSERT(!readOnly->isHidden());
		TEST_ASSERT(readOnly->text() == SheetView::tr("read-only"));
		TEST_ASSERT(readOnly->toolTip().contains(QStringLiteral("Lights")));

		const int steps = window.session().undoStack().count();
		const CommandResult refused = window.actionHub().run(QStringLiteral("edit.place"), { { "definition", ComponentBrowserTestHelpers::kLamp }, { "x", 30 }, { "y", 10 } });
		TEST_ASSERT(!refused.ok);
		TEST_ASSERT(!refused.diagnostics.empty() && refused.diagnostics.front().code == QStringLiteral("edit.readOnlyDefinition"));
		TEST_COMPARE(window.session().undoStack().count(), steps);

		// The fixture's own block (no origin): no marker.
		TEST_ASSERT(view.openParent());
		NavigationTestHelpers::Fixture own;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, own));
		TEST_ASSERT(window.sheetView().openInstance(own.a1));
		QApplication::processEvents();
		readOnly = UnitTest::Gui::find<QLabel>(window.sheetView().objectName() + QStringLiteral(".breadcrumb.readOnly"));
		TEST_ASSERT(readOnly != nullptr && readOnly->isHidden());
	}

	// Tools tab: Open library starts the launcher with this program and the file (a broken file or a failed start is
	// refused); Export to library is enabled while a block is shown and writes the prompted file; Update from library
	// is enabled while a project is open (T-084, TST_libraryUpdateUi).
	TEST_FUNCTION(toolsTab)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryUiTestHelpers;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		LibraryFolders folders(QStringList{});
		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		TEST_ASSERT(UnitTest::Gui::find<QWidget>(QStringLiteral("ribbon.tab.tools")) != nullptr);
		for (const char* id : { "library.open", "library.export", "library.update" })
			TEST_ASSERT_M(UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + id) != nullptr, std::string("button ") + id);
		QToolButton* update = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.library.update"));
		TEST_ASSERT(update && update->isEnabled());

		LibraryTools* tools = window.findChild<LibraryTools*>(QStringLiteral("libraryTools"));
		TEST_ASSERT(tools != nullptr);
		if (!tools)
			return;
		QStringList launched;
		bool starts = true;
		tools->setLauncher([&launched, &starts](const QString& program, const QStringList& arguments) {
			launched = QStringList{ program } + arguments;
			return starts;
		});
		QString prompted;
		std::vector<bool> asked;
		tools->setFilePrompt([&prompted, &asked](bool save) {
			asked.push_back(save);
			return prompted;
		});

		// Export: the root shown, nothing selected: disabled. Inside A1: Light, to the prompted file.
		QAction* exportAction = window.actionHub().action(QStringLiteral("library.export"));
		TEST_ASSERT(exportAction != nullptr);
		if (!exportAction)
			return;
		window.session().setSelection({});
		window.actionHub().refresh();
		TEST_ASSERT(!exportAction->isEnabled());
		TEST_ASSERT(window.sheetView().openInstance(ids.a1));
		window.session().setSelection({});
		window.actionHub().refresh();
		TEST_ASSERT(exportAction->isEnabled());
		TEST_COMPARE(tools->exportDefinition(), ids.light);
		const QString file = QDir(folder.path()).filePath(QStringLiteral("Exported.csim"));
		prompted = file;
		TEST_ASSERT(UnitTest::Gui::triggerAction(exportAction));
		TEST_ASSERT(asked == std::vector<bool>{ true });
		Project library;
		Diagnostic problem;
		TEST_ASSERT(loadLibrary(file, library, problem));
		TEST_ASSERT(library.definition(ids.light) != nullptr && library.definition(ids.stage) != nullptr);

		// Open: the prompted file goes to a second CircuitSim (this program) as its argument.
		QAction* open = window.actionHub().action(QStringLiteral("library.open"));
		TEST_ASSERT(open != nullptr && open->isEnabled());
		if (!open)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(open));
		TEST_COMPARE(launched, (QStringList{ QCoreApplication::applicationFilePath(), file }));
		TEST_COMPARE(asked.size(), std::size_t(2));
		TEST_ASSERT(!asked.back());
		// Cancelled prompt: nothing starts.
		launched.clear();
		prompted.clear();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("library.open")).ok);
		TEST_ASSERT(launched.isEmpty());
		// A missing file is refused before starting; so is a start that fails.
		const CommandResult missing = window.actionHub().run(QStringLiteral("library.open"), { { "file", QDir(folder.path()).filePath(QStringLiteral("none.csim")) } });
		TEST_ASSERT(!missing.ok && launched.isEmpty());
		starts = false;
		const CommandResult failed = window.actionHub().run(QStringLiteral("library.open"), { { "file", file } });
		TEST_ASSERT(!failed.ok && !failed.diagnostics.empty() && failed.diagnostics.front().code == QStringLiteral("library.launchFailed"));
	}

	// A library file that fails to load (T-097): a library.unreadable warning in the Messages panel naming the file and
	// the reason, once per file (loading the folders again adds none); another broken file adds its own; Tools > Open
	// library refuses such a file with the same warning.
	TEST_FUNCTION(unreadableLibraryWarns)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace LibraryUiTestHelpers;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		const auto write = [&folder](const QString& name, const QByteArray& content) {
			QFile file(QDir(folder.path()).filePath(name));
			return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
		};
		TEST_ASSERT(write(QStringLiteral("Broken.csim"), "{ not json"));
		LibraryFolders folders(QStringList{ folder.path() });
		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		QTableWidget* table = UnitTest::Gui::find<QTableWidget>("messages.table");
		TEST_ASSERT(table != nullptr);
		if (!table)
			return;
		const auto rows = [table]() {
			QStringList texts;
			for (int row = 0; row < table->rowCount(); ++row)
				if (table->item(row, 0)->data(Qt::UserRole).toString() == QStringLiteral("library.unreadable"))
					texts.append(table->item(row, 1)->text());
			return texts;
		};
		QStringList shown = rows();
		TEST_COMPARE(shown.size(), 1);
		if (shown.size() == 1)
			TEST_ASSERT_M(shown.front().contains(QStringLiteral("Broken.csim")) && shown.front().size() > QStringLiteral("Broken.csim").size() + 20,
						  shown.front().toStdString());
		TEST_ASSERT(window.messages().count(Diagnostic::Severity::Warning) >= 1);
		TEST_ASSERT(window.componentBrowser().unreadable().size() == 1);

		window.componentBrowser().reloadLibraries();
		TEST_COMPARE(rows().size(), 1);
		TEST_ASSERT(write(QStringLiteral("Second.csim"), "[]"));
		window.componentBrowser().reloadLibraries();
		shown = rows();
		TEST_COMPARE(shown.size(), 2);
		if (shown.size() == 2)
			TEST_ASSERT(shown.back().contains(QStringLiteral("Second.csim")));

		const QString broken = QDir(folder.path()).filePath(QStringLiteral("Broken.csim"));
		const CommandResult open = window.actionHub().run(QStringLiteral("library.open"), { { "file", broken } });
		TEST_ASSERT(!open.ok && !open.diagnostics.empty());
		if (!open.diagnostics.empty())
		{
			TEST_COMPARE(open.diagnostics.front().code, QStringLiteral("library.unreadable"));
			TEST_ASSERT(open.diagnostics.front().severity == Diagnostic::Severity::Warning);
			TEST_COMPARE(open.diagnostics.front().arguments.value(0), QDir::toNativeSeparators(broken));
			TEST_ASSERT(!open.diagnostics.front().arguments.value(1).isEmpty());
		}
	}
};

TEST_INSTANTIATE(TST_libraryUi);
