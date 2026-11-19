// @file TST_blockRibbon.h
// @brief The Block ribbon tab, the appearance editor and the block naming dialog (T-077) on the fixture
// unittests/fixtures/nestedSlice.csim ("Light" with the input ports P and N): the Block tab shows only inside a block;
// a pin dragged to the top side is one undo step; a resize too; an imported image shows in the preview and goes again;
// view.panel.project toggles the Project panel and F6 reaches it; Create Block from Selection and New Block ask for
// the name (Esc changes nothing). Unthreaded, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "TST_commandFrontEnd.h"
#include "TST_navigation.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QDockWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QToolBar>

namespace BlockRibbonTestHelpers
{
	using namespace CircuitSimulator;

	constexpr Id kPortP = 2;	// the input port P of "Light"

	inline QString idText(const QUuid& id)
	{
		return id.toString(QUuid::WithoutBraces);
	}

	// Opens the appearance editor of `block` through its command and lets the tab lay out.
	inline AppearanceEditor* openEditor(MainWindow& window, const QUuid& block)
	{
		if (!window.actionHub().run(QStringLiteral("dialog.blockAppearance"), { { "definition", idText(block) } }).ok)
			return nullptr;
		QApplication::processEvents();
		return window.appearanceEditor(block);
	}

	inline PinPlacement placementOf(MainWindow& window, const QUuid& block, Id port)
	{
		const Project& project = window.session().context().project;
		const Definition* definition = project.definition(block);
		return definition ? pinPlacements(project, *definition).at(port) : PinPlacement();
	}

	// Pixels of `image` that are clearly red (the imported test image).
	inline int redPixels(const QImage& image)
	{
		int count = 0;
		for (int y = 0; y < image.height(); ++y)
			for (int x = 0; x < image.width(); ++x)
			{
				const QColor colour = image.pixelColor(x, y);
				if (colour.alpha() > 200 && colour.red() > 200 && colour.green() < 60 && colour.blue() < 60)
					++count;
			}
		return count;
	}

	// The first instance of a contact on the root's sheets; 0 when none.
	inline Id rootContact(const Project& project)
	{
		const Definition* root = project.definition(project.root);
		if (root)
			for (const Sheet& sheet : root->sheets())
				for (const Instance& instance : sheet.instances())
					if (const Definition* placed = project.definition(instance.definition); placed && placed->behaviour == Keys::kContact)
						return instance.id();
		return 0;
	}

	inline const Definition* definitionNamed(const Project& project, const QString& english)
	{
		for (const auto& entry : project.definitions())
			if (localized(entry.second.name, QStringLiteral("en")) == english)
				return &entry.second;
		return nullptr;
	}

	// Answers the next naming dialog: types `name` and clicks OK, or with an empty name presses Esc.
	inline void answerName(const QString& name, bool& shown)
	{
		shown = false;
		UnitTest::Gui::onNextWindow("dialog.blockName", [name, &shown](QWidget* dialog) {
			QLineEdit* field = dialog->findChild<QLineEdit*>(QStringLiteral("dialog.blockName.name"));
			shown = field != nullptr;
			if (field && !name.isEmpty())
			{
				UnitTest::Gui::clearAndType(field, name);
				UnitTest::Gui::click(dialog->findChild<QPushButton*>(QStringLiteral("dialog.blockName.ok")));
			}
			else if (field)
				UnitTest::Gui::keyClick(field, Qt::Key_Escape);
			if (dialog->isVisible())	// never leave the modal dialog open
				qobject_cast<QDialog*>(dialog)->reject();
		});
	}
}

class TST_blockRibbon : public UnitTest::Test
{
	TEST_CLASS(TST_blockRibbon)
public:
	TST_blockRibbon()
		: Test("TST_blockRibbon")
	{
		ADD_TEST(TST_blockRibbon::blockTabOnlyInsideBlock);
		ADD_TEST(TST_blockRibbon::dragPinToTopThenUndo);
		ADD_TEST(TST_blockRibbon::resizeIsOneStep);
		ADD_TEST(TST_blockRibbon::importedImageShowsInPreview);
		ADD_TEST(TST_blockRibbon::projectPanelCommandAndF6);
		ADD_TEST(TST_blockRibbon::namingDialog);
	}

private:
	// Hidden at the root, shown in A1 ("Light"), hidden again after popping out and while simulating.
	TEST_FUNCTION(blockTabOnlyInsideBlock)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandFrontEndTestHelpers;

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		TEST_ASSERT(UnitTest::Gui::find<QWidget>(QStringLiteral("ribbon.tab.block")) != nullptr);
		TEST_ASSERT(!tabVisible("ribbon.tab.block"));
		QAction* appearance = window.actionHub().action(QStringLiteral("dialog.blockAppearance"));
		TEST_ASSERT(appearance && !appearance->isEnabled());

		SheetView& view = window.sheetView();
		TEST_ASSERT(view.openInstance(ids.a1));
		TEST_ASSERT(tabVisible("ribbon.tab.block"));
		TEST_ASSERT(appearance->isEnabled());
		TEST_ASSERT(buttonEnabled("dialog.blockParameters"));	// T-078
		TEST_ASSERT(buttonEnabled("block.lock"));	// T-085

		// The button opens the editor of the shown block as a centre tab.
		TEST_ASSERT(UnitTest::Gui::triggerAction(appearance));
		QApplication::processEvents();
		AppearanceEditor* editor = window.appearanceEditor(ids.light);
		TEST_ASSERT(editor != nullptr);
		if (editor)
			TEST_COMPARE(editor->objectName(), QStringLiteral("appearanceEditor.") + BlockRibbonTestHelpers::idText(ids.light));
		TEST_ASSERT(editor && window.centreArea().groupOf(editor) != nullptr);	// T-126: a tab in the view's group
		TEST_ASSERT(editor && window.centreArea().groupOf(editor) == window.centreArea().groupOf(&view));

		TEST_ASSERT(view.openParent());
		TEST_ASSERT(!tabVisible("ribbon.tab.block"));
		TEST_ASSERT(view.openInstance(ids.a1));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(!tabVisible("ribbon.tab.block"));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(tabVisible("ribbon.tab.block"));

		// The root and a part are refused.
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("dialog.blockAppearance"), { { "definition", BlockRibbonTestHelpers::idText(ids.root) } }).ok);
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("dialog.blockAppearance"), { { "definition", QStringLiteral("Lamp") } }).ok);
	}

	// Pin P of "Light" dragged above the body lands on the top side in one step; undo puts it back on the left.
	TEST_FUNCTION(dragPinToTopThenUndo)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockRibbonTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		AppearanceEditor* editor = openEditor(window, ids.light);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		ProjectSession& session = window.session();
		const BlockAppearance before = session.context().project.definition(ids.light)->appearance;
		TEST_ASSERT(placementOf(window, ids.light, kPortP).side == PinSide::Left);
		const std::optional<QPointF> from = editor->pinPosition(kPortP);
		TEST_ASSERT(from.has_value());
		if (!from)
			return;
		const QSize size = blockSize(session.context().project, *session.context().project.definition(ids.light));
		const QPointF to = editor->canvasPosition(QPointF(size.width() / 2.0, -1.2));
		const int steps = session.undoStack().count();
		TEST_ASSERT(UnitTest::Gui::drag(&editor->canvas(), from->toPoint(), to.toPoint()));

		const PinPlacement moved = placementOf(window, ids.light, kPortP);
		TEST_ASSERT(moved.side == PinSide::Top);
		TEST_ASSERT(moved.offset >= 1 && moved.offset < size.width());
		TEST_COMPARE(session.undoStack().count(), steps + 1);	// one step for the gesture
		const std::optional<QPointF> now = editor->pinPosition(kPortP);
		TEST_ASSERT(now && now->y() < editor->canvasPosition(QPointF(0, 0)).y());	// drawn above the body

		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(placementOf(window, ids.light, kPortP).side == PinSide::Left);
		TEST_ASSERT(session.context().project.definition(ids.light)->appearance == before);

		// A drag that ends where it started runs nothing.
		const std::optional<QPointF> again = editor->pinPosition(kPortP);
		TEST_ASSERT(again.has_value());
		if (again)
			TEST_ASSERT(UnitTest::Gui::drag(&editor->canvas(), again->toPoint(), again->toPoint() + QPoint(1, 1)));
		TEST_COMPARE(session.undoStack().index(), steps);
	}

	// The bottom-right corner dragged two grid out and down: one step; undo restores the size.
	TEST_FUNCTION(resizeIsOneStep)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockRibbonTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		AppearanceEditor* editor = openEditor(window, ids.light);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		ProjectSession& session = window.session();
		const auto sizeNow = [&session, &ids]() { return blockSize(session.context().project, *session.context().project.definition(ids.light)); };
		const QSize size = sizeNow();
		const QPointF corner = editor->canvasPosition(QPointF(size.width(), size.height()));
		const QPointF to = editor->canvasPosition(QPointF(size.width() + 2, size.height() + 2));
		const int steps = session.undoStack().count();
		TEST_ASSERT(UnitTest::Gui::drag(&editor->canvas(), corner.toPoint(), to.toPoint()));
		TEST_COMPARE(sizeNow(), size + QSize(2, 2));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(sizeNow(), size);
	}

	// Import through the button (the prompt answers with a red PNG): the preview shows red; Remove takes it away.
	TEST_FUNCTION(importedImageShowsInPreview)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockRibbonTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir folder;
		TEST_ASSERT(folder.isValid());
		const QString file = folder.filePath(QStringLiteral("red.png"));
		QImage red(48, 32, QImage::Format_ARGB32);
		red.fill(QColor(255, 0, 0));
		TEST_ASSERT(red.save(file));

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		AppearanceEditor* editor = openEditor(window, ids.light);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const QString name = editor->objectName();
		QPushButton* import = UnitTest::Gui::find<QPushButton>(name + QStringLiteral(".importImage"));
		QPushButton* remove = UnitTest::Gui::find<QPushButton>(name + QStringLiteral(".removeImage"));
		TEST_ASSERT(import && remove);
		if (!import || !remove)
			return;
		TEST_ASSERT(!remove->isEnabled());
		const int before = redPixels(editor->previewImage());
		editor->setImagePrompt([file]() { return file; });
		TEST_ASSERT(UnitTest::Gui::click(import));
		QApplication::processEvents();
		const Definition* light = window.session().context().project.definition(ids.light);
		TEST_ASSERT(light && !light->appearance.image.isEmpty());
		TEST_ASSERT_M(redPixels(editor->previewImage()) > before + 100, "the image shows in the preview");
		TEST_ASSERT(remove->isEnabled());

		TEST_ASSERT(UnitTest::Gui::click(remove));
		QApplication::processEvents();
		light = window.session().context().project.definition(ids.light);
		TEST_ASSERT(light && light->appearance.image.isEmpty() && light->resources.empty());
		TEST_COMPARE(redPixels(editor->previewImage()), before);

		// The title field commits on Enter: one block.setAppearance.
		QLineEdit* title = UnitTest::Gui::find<QLineEdit>(name + QStringLiteral(".title"));
		TEST_ASSERT(title != nullptr);
		if (!title)
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(title, QStringLiteral("Lamp unit")));
		TEST_ASSERT(UnitTest::Gui::keyClick(title, Qt::Key_Return));
		light = window.session().context().project.definition(ids.light);
		TEST_ASSERT(light && localized(light->appearance.title, QStringLiteral("en")) == QStringLiteral("Lamp unit"));
	}

	// view.panel.project shows, hides and toggles "dock.project"; F6 from the sheet goes to it (after the Library).
	TEST_FUNCTION(projectPanelCommandAndF6)
	{
		TEST_START;
		using namespace CircuitSimulator;

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		QDockWidget* dock = window.findChild<QDockWidget*>(QStringLiteral("dock.project"));
		TEST_ASSERT(dock && dock->isHidden());
		if (!dock)
			return;
		QAction* toggle = window.actionHub().action(QStringLiteral("view.panel.project"));
		TEST_ASSERT(toggle && toggle->isCheckable() && !toggle->isChecked());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.project")).ok);
		TEST_ASSERT(!dock->isHidden());
		TEST_ASSERT(toggle->isChecked());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.project")).ok);
		TEST_ASSERT(dock->isHidden());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.project"), { { "visible", true } }).ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.project"), { { "visible", true } }).ok);
		TEST_ASSERT(!dock->isHidden());
		QApplication::processEvents();

		// Backwards from the sheet: the Project panel (the Library is hidden).
		window.sheetView().setFocus();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.previousPanel")).ok);
		TEST_ASSERT(window.focusedPane() == dock);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.nextPanel")).ok);
		TEST_ASSERT(window.focusedPane() == &window.sheetView());
	}

	// Create Block from Selection asks for the name: Esc changes nothing, OK names the block. New Block (Insert tab)
	// asks too and opens the new block, where the Block tab shows.
	TEST_FUNCTION(namingDialog)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace BlockRibbonTestHelpers;

		MainWindow window;
		NavigationTestHelpers::Fixture ids;
		TEST_ASSERT(NavigationTestHelpers::openFixture(window, ids));
		ProjectSession& session = window.session();
		const Id contact = rootContact(session.context().project);
		TEST_ASSERT(contact != 0);
		session.setSelection({ contact });
		QAction* create = window.actionHub().action(QStringLiteral("block.fromSelection"));
		TEST_ASSERT(create && create->isEnabled());
		const std::size_t definitions = session.context().project.definitions().size();
		const int steps = session.undoStack().count();

		bool shown = false;
		answerName(QString(), shown);
		TEST_ASSERT(UnitTest::Gui::triggerAction(create));
		TEST_ASSERT(shown);
		TEST_COMPARE(session.context().project.definitions().size(), definitions);
		TEST_COMPARE(session.undoStack().count(), steps);

		answerName(QStringLiteral("Switch unit"), shown);
		TEST_ASSERT(UnitTest::Gui::triggerAction(create));
		TEST_ASSERT(shown);
		const Definition* block = definitionNamed(session.context().project, QStringLiteral("Switch unit"));
		TEST_ASSERT(block && block->kind() == Definition::Kind::Block);
		TEST_COMPARE(session.undoStack().count(), steps + 1);

		answerName(QStringLiteral("Pump"), shown);
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("block.new"))));
		TEST_ASSERT(shown);
		const Definition* pump = definitionNamed(session.context().project, QStringLiteral("Pump"));
		TEST_ASSERT(pump != nullptr);
		if (pump)
			TEST_COMPARE(window.sheetView().block(), pump->id());
		TEST_ASSERT(CommandFrontEndTestHelpers::tabVisible("ribbon.tab.block"));
	}
};

TEST_INSTANTIATE(TST_blockRibbon);
