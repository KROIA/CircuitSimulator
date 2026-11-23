// @file TST_projectNavigator.h
// @brief The Project panel (T-074) on the fixture unittests/fixtures/nestedSlice.csim (A1 and A2 of "Light", each
// with A3 of "Stage"): the dock is tabbed with the Library; a new sheet through the context menu; the where-used rows
// of "Stage" jump to the right tab and instance path; a definition opens through the instance chooser; a copy of the
// fixture with unknown definition and sheet kinds lists them greyed under "Unsupported", refuses to open them, and the
// Properties panel names their instances; the tree follows block.new and renames in place (expansion kept); Make
// Local Copy is disabled while definition.makeLocal is missing; on a where-used row of a library block it makes the
// block editable, the view following the copy (T-097). Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "TST_navigation.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <memory>

namespace ProjectNavigatorTestHelpers
{
	using namespace CircuitSimulator;
	using Section = ProjectNavigator::Section;

	const QString kPlc = QStringLiteral("5b0c2f4e-7d1a-4c39-9a51-70a0b1c2d3f0");
	const QString kNameless = QStringLiteral("5b0c2f4e-7d1a-4c39-9a51-70a0b1c2d3f1");
	constexpr Id kPlcInstance = 40;	// above the fixture root's ids (its wire segments go up to 29, T-129)
	constexpr Id kNamelessInstance = 41;

	// The window's navigator, its dock shown and raised (the tree updated).
	inline ProjectNavigator* showNavigator(MainWindow& window)
	{
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.project"));
		ProjectNavigator* navigator = dock ? qobject_cast<ProjectNavigator*>(dock->widget()) : nullptr;
		if (!navigator)
			return nullptr;
		dock->show();
		dock->raise();
		QApplication::processEvents();
		navigator->refresh();
		return navigator;
	}

	// Lets the deferred update run.
	inline void settle(ProjectNavigator& navigator)
	{
		QApplication::processEvents();
		navigator.refresh();
	}

	// The shown name of the definition with English name `english` (the tests run in the UI language).
	inline QString shown(const Project& project, const QString& english)
	{
		for (const auto& [id, definition] : project.definitions())
			if (localized(definition.name, QStringLiteral("en")) == english)
				return ProjectNavigator::definitionName(definition, uiLanguage());
		return english;
	}

	inline QTreeWidgetItem* child(QTreeWidgetItem* parent, const QString& text)
	{
		if (parent)
			for (int k = 0; k < parent->childCount(); ++k)
				if (parent->child(k)->text(0) == text)
					return parent->child(k);
		return nullptr;
	}

	inline QStringList texts(QTreeWidgetItem* parent)
	{
		QStringList all;
		if (parent)
			for (int k = 0; k < parent->childCount(); ++k)
				all.append(parent->child(k)->text(0));
		return all;
	}

	inline QAction* menuAction(QMenu& menu, const QString& name)
	{
		for (QAction* action : menu.actions())
			if (action->objectName() == QStringLiteral("project.menu.") + name)
				return action;
		return nullptr;
	}

	inline bool doubleClickItem(QTreeWidget& tree, QTreeWidgetItem* item)
	{
		if (!item)
			return false;
		tree.scrollToItem(item);
		const QRect rect = tree.visualItemRect(item);
		return !rect.isEmpty() && UnitTest::Gui::doubleClickAt(tree.viewport(), rect.center());
	}

	// A copy of the fixture with two definitions of unknown kinds (one named, one not), an instance of each on the
	// root's sheet and a sheet of an unknown kind in "Light"; written to `folder`. Empty when the fixture is unreadable.
	inline QString unknownKindFixture(const QTemporaryDir& folder)
	{
		QFile in(NestedSliceUiTestHelpers::fixturePath());
		if (!in.open(QIODevice::ReadOnly))
			return QString();
		QJsonObject file = QJsonDocument::fromJson(in.readAll()).object();
		QJsonArray definitions = file.value(QStringLiteral("definitions")).toArray();
		const QString root = file.value(QStringLiteral("root")).toString();
		const QString light = QStringLiteral("5b0c2f4e-7d1a-4c39-9a51-70a0b1c2d301");
		for (int k = 0; k < definitions.size(); ++k)
		{
			QJsonObject definition = definitions.at(k).toObject();
			const QString id = definition.value(QStringLiteral("id")).toString();
			if (id != root && id != light)
				continue;
			QJsonArray sheets = definition.value(QStringLiteral("sheets")).toArray();
			const int next = definition.value(QStringLiteral("nextId")).toInt();
			if (id == root)
			{
				QJsonObject sheet = sheets.at(0).toObject();
				QJsonArray instances = sheet.value(QStringLiteral("instances")).toArray();
				const std::pair<QString, Id> placed[] = { { kPlc, kPlcInstance }, { kNameless, kNamelessInstance } };
				for (const auto& [definitionId, instanceId] : placed)
					instances.append(QJsonObject{ { "actions", QJsonObject() }, { "definition", definitionId }, { "device", 0 }, { "id", int(instanceId) },
												  { "mirrored", false }, { "parameters", QJsonObject() }, { "rotation", 0 },
												  { "terminals", QJsonObject() }, { "x", 30 + 6 * int(instanceId - kPlcInstance) }, { "y", 32 } });
				sheet.insert(QStringLiteral("instances"), instances);
				sheets.replace(0, sheet);
				definition.insert(QStringLiteral("nextId"), std::max(next, int(kNamelessInstance) + 1));
			}
			else
			{
				sheets.append(QJsonObject{ { "id", next }, { "kind", "operatorPanel" }, { "name", "Panel" }, { "widgets", QJsonArray{ 1, 2 } } });
				definition.insert(QStringLiteral("nextId"), next + 1);
			}
			definition.insert(QStringLiteral("sheets"), sheets);
			definitions.replace(k, definition);
		}
		definitions.append(QJsonObject{ { "id", kPlc }, { "kind", "plcProgram" }, { "name", QJsonObject{ { "en", "Conveyor PLC" }, { "de", "Förderband-SPS" } } } });
		definitions.append(QJsonObject{ { "id", kNameless }, { "kind", "futureThing" } });
		file.insert(QStringLiteral("definitions"), definitions);
		const QString path = folder.filePath(QStringLiteral("unknownKinds.csim"));
		QFile out(path);
		if (!out.open(QIODevice::WriteOnly))
			return QString();
		out.write(QJsonDocument(file).toJson());
		return path;
	}

	const QString kLight = QStringLiteral("5b0c2f4e-7d1a-4c39-9a51-70a0b1c2d301");
	const QString kStage = QStringLiteral("5b0c2f4e-7d1a-4c39-9a51-70a0b1c2d302");

	// A copy of the fixture whose "Light" and "Stage" come from the library "Lights" (an origin, so read-only); written
	// to `folder`. Empty when the fixture is unreadable.
	inline QString libraryOriginFixture(const QTemporaryDir& folder)
	{
		QFile in(NestedSliceUiTestHelpers::fixturePath());
		if (!in.open(QIODevice::ReadOnly))
			return QString();
		QJsonObject file = QJsonDocument::fromJson(in.readAll()).object();
		QJsonArray definitions = file.value(QStringLiteral("definitions")).toArray();
		for (int k = 0; k < definitions.size(); ++k)
		{
			QJsonObject definition = definitions.at(k).toObject();
			const QString id = definition.value(QStringLiteral("id")).toString();
			if (id != kLight && id != kStage)
				continue;
			definition.insert(QStringLiteral("origin"), QJsonObject{ { "name", "Lights" }, { "revision", 1 } });
			definitions.replace(k, definition);
		}
		file.insert(QStringLiteral("definitions"), definitions);
		const QString path = folder.filePath(QStringLiteral("libraryOrigin.csim"));
		QFile out(path);
		if (!out.open(QIODevice::WriteOnly))
			return QString();
		out.write(QJsonDocument(file).toJson());
		return path;
	}
}

class TST_projectNavigator : public UnitTest::Test
{
	TEST_CLASS(TST_projectNavigator)
public:
	TST_projectNavigator()
		: Test("TST_projectNavigator")
	{
		ADD_TEST(TST_projectNavigator::dockAndSections);
		ADD_TEST(TST_projectNavigator::newSheetFromContextMenu);
		ADD_TEST(TST_projectNavigator::whereUsedJumps);
		ADD_TEST(TST_projectNavigator::unknownKindsUnsupported);
		ADD_TEST(TST_projectNavigator::followsBlockNewAndRename);
		ADD_TEST(TST_projectNavigator::makeLocalMakesEditable);
	}

private:
	// "dock.project" is tabbed with "dock.library"; the tree lists the root's sheet, the blocks (root first, with
	// instance counts), the parts in use and the root's devices; no "Unsupported" section without such items.
	TEST_FUNCTION(dockAndSections)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectNavigatorTestHelpers;

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.project"));
		QDockWidget* library = window.findChild<QDockWidget*>(QStringLiteral("dock.library"));
		TEST_ASSERT(dock && library);
		if (!dock || !library)
			return;
		library->show();
		ProjectNavigator* navigator = showNavigator(window);
		TEST_ASSERT(window.tabifiedDockWidgets(library).contains(dock));	// both shown: one tab group
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		TEST_ASSERT(UnitTest::Gui::find<QTreeWidget>(QStringLiteral("project.tree")) == &navigator->tree());

		TEST_COMPARE(texts(navigator->section(Section::Sheets)), QStringList{ QStringLiteral("Main") });
		TEST_ASSERT(navigator->section(Section::Sheets)->child(0)->font(0).bold());	// the current sheet
		QTreeWidgetItem* blocks = navigator->section(Section::Blocks);
		TEST_COMPARE(texts(blocks), (QStringList{ shown(window.session().context().project, QStringLiteral("Nested slice")), shown(window.session().context().project, QStringLiteral("Light")), shown(window.session().context().project, QStringLiteral("Stage")) }));
		TEST_COMPARE(child(blocks, shown(window.session().context().project, QStringLiteral("Light")))->text(1), QStringLiteral("2"));
		TEST_COMPARE(child(blocks, shown(window.session().context().project, QStringLiteral("Stage")))->text(1), QStringLiteral("2"));
		TEST_COMPARE(texts(child(blocks, shown(window.session().context().project, QStringLiteral("Light")))), (QStringList{ QStringLiteral("A1"), QStringLiteral("A2") }));
		TEST_COMPARE(child(navigator->section(Section::Parts), shown(window.session().context().project, QStringLiteral("Switch NO")))->text(1), QStringLiteral("2"));
		TEST_COMPARE(texts(navigator->section(Section::Devices)),
					 (QStringList{ QStringLiteral("A1"), QStringLiteral("A2"), QStringLiteral("G1"), QStringLiteral("S1"), QStringLiteral("S2") }));
		TEST_ASSERT(navigator->section(Section::Unsupported) == nullptr);

		// A device opens its sheet and pulses its instance.
		TEST_ASSERT(navigator->open(child(navigator->section(Section::Devices), QStringLiteral("S1"))));
		TEST_ASSERT(window.sheetView().attention() != 0);
	}

	// The context menu's New Sheet adds a sheet to the current block (one undo step) and lists it; Delete removes it.
	TEST_FUNCTION(newSheetFromContextMenu)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectNavigatorTestHelpers;

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		ProjectNavigator* navigator = showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		ProjectSession& session = window.session();
		std::unique_ptr<QMenu> menu(navigator->contextMenu(navigator->section(Section::Sheets)));
		QAction* newSheet = menuAction(*menu, QStringLiteral("newSheet"));
		TEST_ASSERT(newSheet && newSheet->isEnabled());
		for (const QString name : { "open", "rename", "delete", "newBlock", "whereUsed", "makeLocal" })
			TEST_ASSERT_M(menuAction(*menu, name) != nullptr, name.toStdString());
		TEST_ASSERT(UnitTest::Gui::triggerAction(newSheet));
		const Definition* root = session.context().project.definition(ids.root);
		TEST_COMPARE(root->sheets().size(), std::size_t(2));
		TEST_COMPARE(session.undoStack().count(), 1);
		settle(*navigator);
		QTreeWidgetItem* sheets = navigator->section(Section::Sheets);
		TEST_COMPARE(texts(sheets), (QStringList{ QStringLiteral("Main"), root->sheets().back().name }));
		TEST_ASSERT(navigator->tree().currentItem() == sheets->child(1));	// ready to be renamed

		// Rename in place (the editor opened for the new sheet closes unchanged first), then delete through the menu.
		navigator->tree().setCurrentItem(sheets);
		QApplication::processEvents();
		sheets->child(1)->setText(0, QStringLiteral("Overview"));
		TEST_COMPARE(session.context().project.definition(ids.root)->sheets().back().name, QStringLiteral("Overview"));
		TEST_COMPARE(session.undoStack().count(), 2);
		settle(*navigator);
		menu.reset(navigator->contextMenu(child(navigator->section(Section::Sheets), QStringLiteral("Overview"))));
		QAction* remove = menuAction(*menu, QStringLiteral("delete"));
		TEST_ASSERT(remove && remove->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(remove));
		settle(*navigator);
		TEST_COMPARE(texts(navigator->section(Section::Sheets)), QStringList{ QStringLiteral("Main") });
	}

	// Where Used expands "Stage" and selects its first row; a double click on "A2/A3" makes the tab at that path
	// current; a double click on "Light" opens it without a path (the instance chooser); the root opens at the root.
	TEST_FUNCTION(whereUsedJumps)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectNavigatorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		ProjectNavigator* navigator = showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		QTreeWidget& tree = navigator->tree();
		QTreeWidgetItem* stage = child(navigator->section(Section::Blocks), shown(window.session().context().project, QStringLiteral("Stage")));
		TEST_ASSERT_M(stage != nullptr, texts(navigator->section(Section::Blocks)).join(QLatin1Char('|')).toStdString());
		if (!stage)
			return;
		TEST_COMPARE(texts(stage), (QStringList{ QStringLiteral("A1/A3"), QStringLiteral("A2/A3") }));
		TEST_ASSERT(!stage->isExpanded());
		std::unique_ptr<QMenu> menu(navigator->contextMenu(stage));
		QAction* whereUsed = menuAction(*menu, QStringLiteral("whereUsed"));
		TEST_ASSERT(whereUsed && whereUsed->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(whereUsed));
		TEST_ASSERT(stage->isExpanded());
		TEST_ASSERT(tree.currentItem() == stage->child(0));

		TEST_ASSERT(doubleClickItem(tree, stage->child(1)));
		TEST_ASSERT(NavigationTestHelpers::at(window.sheetView(), ids.stage, (InstancePath{ ids.a2, ids.a3 })));
		TEST_COMPARE(window.sheetViews().size(), std::size_t(2));	// a new tab beside the root's
		SheetView* stageView = &window.sheetView();
		TEST_ASSERT(window.session().context().block == ids.stage && window.session().context().instancePath == (InstancePath{ ids.a2, ids.a3 }));
		// The other row moves to the view of that sheet (A1/A3), no third tab.
		TEST_ASSERT(navigator->open(stage->child(0)));
		TEST_ASSERT(NavigationTestHelpers::at(window.sheetView(), ids.stage, (InstancePath{ ids.a1, ids.a3 })));
		TEST_ASSERT(&window.sheetView() == stageView);

		TEST_ASSERT(doubleClickItem(tree, child(navigator->section(Section::Blocks), shown(window.session().context().project, QStringLiteral("Light")))));
		TEST_COMPARE(window.sheetView().block(), ids.light);
		TEST_ASSERT(window.sheetView().choosesInstance());
		TEST_ASSERT(window.sheetView().instancePath() == InstancePath{ ids.a1 });
		TEST_ASSERT(navigator->open(child(navigator->section(Section::Blocks), shown(window.session().context().project, QStringLiteral("Nested slice")))));
		TEST_COMPARE(window.sheetView().block(), ids.root);
		TEST_ASSERT(window.sheetView().instancePath().empty());
		// The root has no where-used and cannot be deleted.
		menu.reset(navigator->contextMenu(child(navigator->section(Section::Blocks), shown(window.session().context().project, QStringLiteral("Nested slice")))));
		TEST_ASSERT(!menuAction(*menu, QStringLiteral("whereUsed"))->isEnabled());
		TEST_ASSERT(!menuAction(*menu, QStringLiteral("delete"))->isEnabled());
	}

	// Unknown definition and sheet kinds are listed greyed under "Unsupported" with their kind, a named one by its
	// name, else "Unsupported (<kind>)"; they do not open (double click or open()). The Properties panel names their
	// instances the same way.
	TEST_FUNCTION(unknownKindsUnsupported)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectNavigatorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		const QString path = unknownKindFixture(folder);
		TEST_ASSERT(!path.isEmpty());
		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		const CommandResult opened = session.run(QStringLiteral("file.open"), { { "path", path }, { "untitled", true } });
		TEST_ASSERT_M(opened.ok, opened.diagnostics.empty() ? std::string() : (opened.diagnostics.front().code + QLatin1Char(' ') + opened.diagnostics.front().arguments.join(QLatin1Char(','))).toStdString());
		if (!opened.ok)
			return;
		ProjectNavigator* navigator = showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		QTreeWidgetItem* unsupported = navigator->section(Section::Unsupported);
		TEST_ASSERT(unsupported != nullptr);
		if (!unsupported)
			return;
		// Named in the UI language, like the rest of the tree.
		const QString plc = uiLanguage() == QLatin1String("de") ? QStringLiteral("Förderband-SPS") : QStringLiteral("Conveyor PLC");
		const QString nameless = ProjectNavigator::tr("Unsupported (%1)").arg(QStringLiteral("futureThing"));
		TEST_COMPARE(unsupported->text(0), ProjectNavigator::tr("Unsupported"));
		TEST_COMPARE(texts(unsupported), (QStringList{ plc, nameless, shown(session.context().project, QStringLiteral("Light")) + QStringLiteral(" / Panel") }));
		TEST_COMPARE(unsupported->child(0)->text(1), QStringLiteral("plcProgram"));
		TEST_COMPARE(unsupported->child(2)->text(1), QStringLiteral("operatorPanel"));
		const QUuid block = window.sheetView().block();
		const Id sheet = window.sheetView().sheet();
		for (int k = 0; k < unsupported->childCount(); ++k)
		{
			QTreeWidgetItem* item = unsupported->child(k);
			TEST_ASSERT(!(item->flags() & Qt::ItemIsEnabled));	// greyed
			TEST_ASSERT(!(item->flags() & Qt::ItemIsEditable));
			TEST_ASSERT(!navigator->open(item));
			doubleClickItem(navigator->tree(), item);
			TEST_ASSERT(window.sheetView().block() == block && window.sheetView().sheet() == sheet);
			std::unique_ptr<QMenu> menu(navigator->contextMenu(item));
			for (const QString name : { "open", "rename", "delete", "whereUsed", "makeLocal" })
				TEST_ASSERT_M(!menuAction(*menu, name)->isEnabled(), name.toStdString());
		}
		TEST_COMPARE(window.sheetViews().size(), std::size_t(1));
		// Not among the sheets of "Light" or the blocks.
		const QUuid light = QUuid::fromString(QStringLiteral("5b0c2f4e-7d1a-4c39-9a51-70a0b1c2d301"));
		window.sheetView().setLocation(light, session.context().project.definition(light)->sheets().front().id(), true, {});
		settle(*navigator);
		TEST_COMPARE(navigator->section(Section::Sheets)->childCount(), 1);
		TEST_ASSERT(child(navigator->section(Section::Blocks), plc) == nullptr);
		window.sheetView().setLocation(block, sheet, true);

		// Properties names the instances.
		TEST_ASSERT(session.run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok);
		session.setSelection({ kPlcInstance });
		TEST_ASSERT(NavigationTestHelpers::liveShows(QStringLiteral("properties.title"), plc));
		session.setSelection({ kNamelessInstance });
		TEST_ASSERT(NavigationTestHelpers::liveShows(QStringLiteral("properties.title"), nameless));
	}

	// block.new adds "Pump" (no instances); renames show in place: the item stays the same and keeps its expansion.
	// Make Local Copy stays disabled while definition.makeLocal is not registered.
	TEST_FUNCTION(followsBlockNewAndRename)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectNavigatorTestHelpers;

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		ProjectNavigator* navigator = showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		ProjectSession& session = window.session();
		QTreeWidgetItem* light = child(navigator->section(Section::Blocks), shown(window.session().context().project, QStringLiteral("Light")));
		TEST_ASSERT(light != nullptr);
		if (!light)
			return;
		light->setExpanded(true);

		TEST_ASSERT(session.run(QStringLiteral("block.new"), { { "name", "Pump" } }).ok);
		QApplication::processEvents();	// the deferred update
		QTreeWidgetItem* pump = child(navigator->section(Section::Blocks), QStringLiteral("Pump"));
		TEST_ASSERT(pump != nullptr);
		if (pump)
			TEST_COMPARE(pump->text(1), QStringLiteral("0"));
		TEST_ASSERT(child(navigator->section(Section::Blocks), shown(window.session().context().project, QStringLiteral("Light"))) == light);
		TEST_ASSERT(light->isExpanded());

		TEST_ASSERT(session.run(QStringLiteral("block.rename"), { { "definition", "Light" }, { "name", "Lamp" } }).ok);
		QApplication::processEvents();
		TEST_COMPARE(light->text(0), QStringLiteral("Lamp"));
		TEST_ASSERT(light->isExpanded());
		TEST_COMPARE(light->childCount(), 2);

		// In place: the item's text renames the block (one undo step); an empty text is put back.
		light->setText(0, QStringLiteral("Lantern"));
		TEST_COMPARE(localized(session.context().project.definition(ids.light)->name, QStringLiteral("en")), QStringLiteral("Lantern"));
		light->setText(0, QString());
		TEST_COMPARE(light->text(0), QStringLiteral("Lantern"));
		TEST_COMPARE(localized(session.context().project.definition(ids.light)->name, QStringLiteral("en")), QStringLiteral("Lantern"));

		// The context menu's New Block names the block "Block 1".
		std::unique_ptr<QMenu> menu(navigator->contextMenu(navigator->section(Section::Blocks)));
		TEST_ASSERT(UnitTest::Gui::triggerAction(menuAction(*menu, QStringLiteral("newBlock"))));
		settle(*navigator);
		TEST_ASSERT(child(navigator->section(Section::Blocks), QStringLiteral("Block 1")) != nullptr);

		navigator->tree().setCurrentItem(light);	// closes the new block's name editor unchanged
		menu.reset(navigator->contextMenu(light));
		TEST_ASSERT(session.registry().info(QString::fromLatin1(ProjectNavigator::kMakeLocalCommand)) != nullptr
					|| !menuAction(*menu, QStringLiteral("makeLocal"))->isEnabled());
	}

	// Make Local Copy (T-097): "Light" and "Stage" come from a library (origin), so inside A1 an edit is refused. The
	// where-used row A1 of "Light" offers Make Local Copy (the root does not); it runs definition.makeLocal: A1 and A2
	// place an editable copy, the view inside A1 shows the copy at the same path, and New Sheet from the panel's menu
	// adds a sheet to it (one undo step). "Stage" stays a library block, still offered.
	TEST_FUNCTION(makeLocalMakesEditable)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectNavigatorTestHelpers;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		const QString path = libraryOriginFixture(folder);
		TEST_ASSERT(!path.isEmpty());
		MainWindow window;
		ProjectSession& session = window.session();
		session.setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		const CommandResult opened = session.run(QStringLiteral("file.open"), { { "path", path }, { "untitled", true } });
		TEST_ASSERT_M(opened.ok, opened.diagnostics.empty() ? std::string() : opened.diagnostics.front().code.toStdString());
		if (!opened.ok)
			return;
		const Project& project = session.context().project;
		const QUuid light = QUuid::fromString(kLight);
		const QUuid stage = QUuid::fromString(kStage);
		TEST_ASSERT(project.definition(light) && project.definition(light)->readOnly());
		const Id a1 = NestedSliceUiTestHelpers::taggedId(*project.definition(project.root), QStringLiteral("A1"));
		const Id a2 = NestedSliceUiTestHelpers::taggedId(*project.definition(project.root), QStringLiteral("A2"));

		// Inside A1: read-only, a new sheet is refused.
		SheetView& view = window.sheetView();
		TEST_ASSERT(view.openInstance(a1));
		TEST_ASSERT(session.context().block == light);
		const int steps = session.undoStack().count();
		TEST_ASSERT(!session.run(QStringLiteral("sheet.add")).ok);
		TEST_COMPARE(session.undoStack().count(), steps);

		ProjectNavigator* navigator = showNavigator(window);
		TEST_ASSERT(navigator != nullptr);
		if (!navigator)
			return;
		QTreeWidgetItem* lightItem = child(navigator->section(Section::Blocks), shown(project, QStringLiteral("Light")));
		QTreeWidgetItem* rootItem = child(navigator->section(Section::Blocks), shown(project, QStringLiteral("Nested slice")));
		TEST_ASSERT(lightItem && rootItem && child(lightItem, QStringLiteral("A1")));
		if (!lightItem || !rootItem || !child(lightItem, QStringLiteral("A1")))
			return;
		std::unique_ptr<QMenu> menu(navigator->contextMenu(rootItem));
		TEST_ASSERT(!menuAction(*menu, QStringLiteral("makeLocal"))->isEnabled());
		menu.reset(navigator->contextMenu(child(lightItem, QStringLiteral("A1"))));
		QAction* makeLocal = menuAction(*menu, QStringLiteral("makeLocal"));
		TEST_ASSERT(makeLocal && makeLocal->isEnabled());
		if (!makeLocal)
			return;
		TEST_ASSERT(UnitTest::Gui::triggerAction(makeLocal));
		TEST_COMPARE(session.undoStack().count(), steps + 1);

		// A1 and A2 place the copy; it is editable and the view shows it at A1.
		TEST_ASSERT(project.definition(light) == nullptr);
		const Instance* placed = project.definition(project.root)->instance(a1);
		const QUuid copy = placed ? placed->definition : QUuid();
		const Definition* local = project.definition(copy);
		TEST_ASSERT(local && !local->readOnly() && local->origin.empty());
		TEST_ASSERT(project.definition(project.root)->instance(a2) && project.definition(project.root)->instance(a2)->definition == copy);
		QApplication::processEvents();
		TEST_ASSERT(window.sheetView().block() == copy && window.sheetView().instancePath() == InstancePath{ a1 });
		TEST_ASSERT(session.context().block == copy);

		// New Sheet from the panel's menu works inside it now.
		settle(*navigator);
		menu.reset(navigator->contextMenu(navigator->section(Section::Sheets)));
		QAction* newSheet = menuAction(*menu, QStringLiteral("newSheet"));
		TEST_ASSERT(newSheet && newSheet->isEnabled() && UnitTest::Gui::triggerAction(newSheet));
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		TEST_COMPARE(project.definition(copy)->sheets().size(), std::size_t(2));

		// "Stage" is still from the library: its where-used row still offers the copy.
		settle(*navigator);
		QTreeWidgetItem* stageItem = child(navigator->section(Section::Blocks), shown(project, QStringLiteral("Stage")));
		TEST_ASSERT(project.definition(stage) && project.definition(stage)->readOnly());
		TEST_ASSERT(stageItem && stageItem->childCount() > 0);
		if (!stageItem || stageItem->childCount() == 0)
			return;
		menu.reset(navigator->contextMenu(stageItem->child(0)));
		TEST_ASSERT(menuAction(*menu, QStringLiteral("makeLocal"))->isEnabled());
	}
};

TEST_INSTANTIATE(TST_projectNavigator);
