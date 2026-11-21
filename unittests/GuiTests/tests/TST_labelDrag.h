// @file TST_labelDrag.h
// @brief Movable part texts in the sheet view (T-134, T-133): dragging K1's tag moves only the tag in one undo step, a
// click on it selects K1, moving K1 keeps the tag's offset, the context menu resets it, and a selected relay links its
// contact mirror (labelLinks(), what the renderer draws). MainWindow with the latch example, unthreaded; synthetic input
// inside ForeignInputGuard, no sleeps; menus are built and deleted, never shown.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "TST_selectTool.h"
#include <QAction>
#include <QMenu>
#include <memory>

namespace LabelDragTestHelpers
{
	using namespace CircuitSimulator;

	// The text `key` of `instance` as drawn on the shown sheet.
	inline std::optional<InstanceLabel> labelOf(MainWindow& window, Id instance, const QString& key)
	{
		const SheetView& view = window.sheetView();
		const Definition* block = view.project() ? view.project()->definition(view.block()) : nullptr;
		if (!block)
			return std::nullopt;
		for (const InstanceLabel& label : instanceLabels(*view.project(), *block, view.sheet(), QStringLiteral("IEC"), instance))
			if (label.key == key)
				return label;
		return std::nullopt;
	}

	inline QPointF offsetOf(MainWindow& window, Id instance, const QString& key)
	{
		const Definition* block = SelectToolTestHelpers::root(window);
		const Instance* placed = block ? block->instance(instance) : nullptr;
		const auto found = placed ? placed->texts.find(key) : std::map<QString, InstanceText>::const_iterator();
		return placed && found != placed->texts.end() ? found->second.offset : QPointF();
	}
}

class TST_labelDrag : public UnitTest::Test
{
	TEST_CLASS(TST_labelDrag)
public:
	TST_labelDrag()
		: Test("TST_labelDrag")
	{
		ADD_TEST(TST_labelDrag::dragTagOneUndoStep);
		ADD_TEST(TST_labelDrag::clickSelectsPartAndMoveKeepsOffset);
		ADD_TEST(TST_labelDrag::resetFromContextMenu);
		ADD_TEST(TST_labelDrag::selectedRelayLinksItsMirror);
		ADD_TEST(TST_labelDrag::dragMirrorAndReset);
	}

private:
	// A drag on K1's tag: a preview while dragging, then one edit.setInstanceText; K1 stays where it is.
	TEST_FUNCTION(dragTagOneUndoStep)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace LabelDragTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		TEST_ASSERT(k1 != 0);
		const std::optional<InstanceLabel> tag = labelOf(window, k1, QStringLiteral("tag"));
		TEST_ASSERT(tag && tag->kind == InstanceLabel::Kind::Tag && tag->offset.isNull());
		if (!tag)
			return;
		const QPoint position = instancePosition(window, k1);
		const QPointF from = view.toViewport(tag->box.center());
		const QPointF to = from + QPointF(1.5, -1) * view.pixelsPerGrid();

		bool previewed = false;
		dragWith(view, from, to, Qt::NoModifier, [&]() {
			SelectTool* tool = selectTool(window);
			previewed = tool && tool->draggingLabel() && tool->labelOffset() == QPointF(1.5, -1) && view.tool().previewBlock() != nullptr
						&& window.session().undoStack().count() == 0;
		});
		TEST_ASSERT(previewed);
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_COMPARE(window.session().undoStack().text(0), QString("edit.setInstanceText"));
		TEST_ASSERT(offsetOf(window, k1, QStringLiteral("tag")) == QPointF(1.5, -1));
		TEST_COMPARE(instancePosition(window, k1), position);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
		TEST_ASSERT(!selectTool(window)->draggingLabel());

		// Undo puts it back.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("edit.undo"))));
		TEST_ASSERT(offsetOf(window, k1, QStringLiteral("tag")).isNull());

		// Esc during the drag cancels it: no step.
		dragWith(view, from, to, Qt::NoModifier, [&]() { UnitTest::Gui::keyClick(&view, Qt::Key_Escape); });
		TEST_COMPARE(window.session().undoStack().index(), 0);
		TEST_COMPARE(window.session().undoStack().count(), 1);	// the undone step, not replaced by a new one
		TEST_ASSERT(offsetOf(window, k1, QStringLiteral("tag")).isNull());
	}

	// A click on the tag selects K1 and changes nothing; a drag of K1 itself moves the tag along, its offset stays.
	TEST_FUNCTION(clickSelectsPartAndMoveKeepsOffset)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace LabelDragTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		const std::optional<InstanceLabel> tag = labelOf(window, k1, QStringLiteral("tag"));
		TEST_ASSERT(k1 != 0 && tag);
		if (!tag)
			return;
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.toViewport(tag->box.center()).toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
		TEST_COMPARE(window.session().undoStack().count(), 0);

		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(k1) }, { "key", "tag" }, { "x", 1 }, { "y", -1 } }).ok);
		const std::optional<InstanceLabel> moved = labelOf(window, k1, QStringLiteral("tag"));
		TEST_ASSERT(moved.has_value());
		const QPointF from = positionOf(window, QStringLiteral("K1"));
		dragWith(view, from, from + QPointF(3, 2) * view.pixelsPerGrid(), Qt::NoModifier);
		TEST_COMPARE(window.session().undoStack().text(window.session().undoStack().count() - 1), QString("edit.move"));
		TEST_ASSERT(offsetOf(window, k1, QStringLiteral("tag")) == QPointF(1, -1));
		const std::optional<InstanceLabel> after = labelOf(window, k1, QStringLiteral("tag"));
		TEST_ASSERT(after && moved && after->box.center() == moved->box.center() + QPointF(3, 2));
	}

	// Right-click on a moved tag: the part's menu with Reset Label Position first, which puts the tag back.
	TEST_FUNCTION(resetFromContextMenu)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace LabelDragTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		SelectTool* tool = selectTool(window);
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		TEST_ASSERT(tool && k1 != 0);
		if (!tool)
			return;
		const std::optional<InstanceLabel> tag = labelOf(window, k1, QStringLiteral("tag"));
		TEST_ASSERT(tag.has_value());
		if (!tag)
			return;

		// Unmoved: the entry is there, disabled.
		{
			std::unique_ptr<QMenu> menu(tool->contextMenu(view, view.toViewport(tag->box.center())));
			TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
			TEST_ASSERT(!menu->actions().isEmpty() && menu->actions().front()->objectName() == QStringLiteral("sheet.menu.resetLabel"));
			TEST_ASSERT(!menu->actions().front()->isEnabled());
			TEST_ASSERT(menuItems(*menu).contains(QStringLiteral("edit.rotate")));
		}

		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(k1) }, { "key", "tag" }, { "x", 2 } }).ok);
		const std::optional<InstanceLabel> moved = labelOf(window, k1, QStringLiteral("tag"));
		TEST_ASSERT(moved.has_value());
		if (!moved)
			return;
		{
			std::unique_ptr<QMenu> menu(tool->contextMenu(view, view.toViewport(moved->box.center())));
			QAction* reset = menu->actions().isEmpty() ? nullptr : menu->actions().front();
			TEST_ASSERT(reset && reset->objectName() == QStringLiteral("sheet.menu.resetLabel") && reset->isEnabled());
			if (reset)
				reset->trigger();
		}
		TEST_ASSERT(offsetOf(window, k1, QStringLiteral("tag")).isNull());
		TEST_COMPARE(window.session().undoStack().count(), 2);
	}

	// K1 selected: the renderer's links (labelLinks()) hold its contact mirror; with K1 and a contact selected, none.
	TEST_FUNCTION(selectedRelayLinksItsMirror)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace LabelDragTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		TEST_ASSERT(k1 != 0);
		const std::optional<InstanceLabel> mirror = labelOf(window, k1, QStringLiteral("xref"));
		TEST_ASSERT(mirror && mirror->kind == InstanceLabel::Kind::ContactMirror);
		if (!mirror)
			return;

		// A click on the mirror selects the coil (T-133).
		TEST_ASSERT(UnitTest::Gui::clickAt(&view, view.toViewport(mirror->box.center()).toPoint()));
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
		const Definition* block = root(window);
		TEST_ASSERT(block != nullptr);
		if (!block)
			return;
		const std::vector<LabelLink> links = labelLinks(*view.project(), *block, view.sheet(), view.selection());
		TEST_COMPARE(links.size(), std::size_t(1));
		TEST_ASSERT(!links.empty() && links.front().key == QStringLiteral("xref") && links.front().box == mirror->box);
	}

	// T-152: K1's contact mirror dragged 3 grid down (below the bottom rail): one edit.setInstanceText on "xref", K1
	// stays and is selected, the link follows the moved mirror; Reset Label Position on it puts it back.
	TEST_FUNCTION(dragMirrorAndReset)
	{
		TEST_START;
		using namespace SelectToolTestHelpers;
		using namespace LabelDragTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		SheetView& view = window.sheetView();
		SelectTool* tool = selectTool(window);
		const Id k1 = elementOf(window, QStringLiteral("K1"));
		TEST_ASSERT(tool && k1 != 0);
		const std::optional<InstanceLabel> mirror = labelOf(window, k1, QStringLiteral("xref"));
		TEST_ASSERT(mirror && mirror->kind == InstanceLabel::Kind::ContactMirror);
		if (!tool || !mirror)
			return;
		const QPoint position = instancePosition(window, k1);
		const QPointF from = view.toViewport(mirror->box.center());
		dragWith(view, from, from + QPointF(0, 3) * view.pixelsPerGrid(), Qt::NoModifier);
		TEST_COMPARE(window.session().undoStack().count(), 1);
		TEST_COMPARE(window.session().undoStack().text(0), QString("edit.setInstanceText"));
		TEST_ASSERT(offsetOf(window, k1, QStringLiteral("xref")) == QPointF(0, 3));
		TEST_COMPARE(instancePosition(window, k1), position);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ k1 });
		const std::optional<InstanceLabel> moved = labelOf(window, k1, QStringLiteral("xref"));
		TEST_ASSERT(moved && moved->box == mirror->box.translated(0, 3));
		const Definition* block = root(window);
		TEST_ASSERT(block != nullptr);
		if (!moved || !block)
			return;
		const std::vector<LabelLink> links = labelLinks(*view.project(), *block, view.sheet(), view.selection());
		TEST_ASSERT(links.size() == 1 && links.front().key == QStringLiteral("xref") && links.front().box == moved->box);

		{
			std::unique_ptr<QMenu> menu(tool->contextMenu(view, view.toViewport(moved->box.center())));
			QAction* reset = menu->actions().isEmpty() ? nullptr : menu->actions().front();
			TEST_ASSERT(reset && reset->objectName() == QStringLiteral("sheet.menu.resetLabel") && reset->isEnabled());
			if (reset)
				reset->trigger();
		}
		TEST_ASSERT(offsetOf(window, k1, QStringLiteral("xref")).isNull());
		TEST_COMPARE(window.session().undoStack().count(), 2);
	}
};

TEST_INSTANTIATE(TST_labelDrag);
