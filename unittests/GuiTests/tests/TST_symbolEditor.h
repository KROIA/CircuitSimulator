// @file TST_symbolEditor.h
// @brief The symbol editor (T-118): a circle, a text and a pin pair drawn on the canvas of a new part, one undo step
// each; the Library offers Edit Copy for a library part and opens the copy; the Symbol ribbon tab shows only while the
// editor has the focus; the select tool's band is a window dragged to the right, a crossing dragged to the left (T-170);
// a driver part's contact mirror placeholder is dragged, deleted (off by default, greyed) and shown again (T-220).
// MainWindow with a new project, unthreaded; synthetic input in a ForeignInputGuard, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QLineF>
#include <QPushButton>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QToolButton>
#include <algorithm>
#include <memory>

namespace SymbolEditorTestHelpers
{
	using namespace CircuitSimulator;

	const QString kLamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");
	const QString kCoil = QStringLiteral("1410d0ad-08bc-54da-8118-09f866f5b249");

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

	inline void dragGrid(SheetView& view, const QPointF& from, const QPointF& to)
	{
		const QPointF a = view.toViewport(from);
		const QPointF b = view.toViewport(to);
		mouse(view, QEvent::MouseMove, a, Qt::NoButton, Qt::NoButton);
		mouse(view, QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
		for (int step = 1; step <= 4; ++step)
			mouse(view, QEvent::MouseMove, a + (b - a) * step / 4, Qt::NoButton, Qt::LeftButton);
		mouse(view, QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton);
		QApplication::processEvents();
	}

	inline bool newProject(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.actionHub().run(QStringLiteral("file.new")).ok;
	}

	// A new contact part of the project; null when refused.
	inline QUuid newContact(MainWindow& window, const QString& name)
	{
		const CommandResult made = window.actionHub().run(QStringLiteral("part.new"), { { "name", name }, { "behaviour", QStringLiteral("Contact") } });
		return made.ok ? QUuid::fromString(made.data.toString()) : QUuid();
	}

	inline bool symbolTabShown(MainWindow& window)
	{
		RibbonWidget::RibbonTab* tab = window.symbolEditors().ribbonTab();
		return tab && window.ribbon().isTabVisible(tab);
	}

	// Moves the focus to `widget`. The test window need not be the active one, and then QApplication reports no focus
	// change; the window's handler gets it as from QApplication::focusChanged.
	inline void focus(MainWindow& window, QWidget& widget)
	{
		widget.setFocus(Qt::OtherFocusReason);
		window.symbolEditors().focusChanged(&widget);
		QApplication::processEvents();
	}

	// The component browser's context menu of the tile of `definition` (T-127); null without a tile.
	inline QMenu* tileMenu(MainWindow& window, const QString& definition)
	{
		QToolButton* tile = window.componentBrowser().tile(definition);
		return tile ? window.componentBrowser().contextMenu(tile->property("source").toInt(), definition) : nullptr;
	}
}

class TST_symbolEditor : public UnitTest::Test
{
	TEST_CLASS(TST_symbolEditor)
public:
	TST_symbolEditor()
		: Test("TST_symbolEditor")
	{
		ADD_TEST(TST_symbolEditor::circleTextPinsThenUndo);
		ADD_TEST(TST_symbolEditor::libraryEditCopy);
		ADD_TEST(TST_symbolEditor::ribbonTabFollowsFocus);
		ADD_TEST(TST_symbolEditor::bandWindowAndCrossing);
		ADD_TEST(TST_symbolEditor::mirrorPlaceholder);
	}

private:
	// view.symbolEditor opens the tab of a new contact; the circle tool's drag, the text tool's click and typing, and two
	// clicks of the pin tool (a contact's pair) are one undo step each; undoing them step by step restores the symbol.
	TEST_FUNCTION(circleTextPinsThenUndo)
	{
		TEST_START;
		using namespace SymbolEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(newProject(window));
		const QUuid part = newContact(window, QStringLiteral("Test contact"));
		TEST_ASSERT(!part.isNull());
		const CommandResult opened = window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", part.toString(QUuid::WithoutBraces) } });
		TEST_ASSERT(opened.ok);
		SymbolEditor* editor = window.symbolEditors().editor(part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		TEST_ASSERT(editor->editable());
		TEST_COMPARE(editor->objectName(), QStringLiteral("symbolTab.") + part.toString(QUuid::WithoutBraces));
		TEST_ASSERT(symbolTabShown(window));
		for (const QString& id : SymbolEditors::kToolCommands)
		{
			TEST_ASSERT_M(UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.") + id) != nullptr, "ribbon button " + id.toStdString());
			TEST_ASSERT_M(window.actionHub().action(id)->isEnabled(), id.toStdString() + " enabled");
		}
		const SymbolDraft before = editor->draft();
		const int steps = window.session().undoStack().count();
		SheetView& canvas = editor->canvas();

		// A circle: dragged from the centre, snapped to the quarter grid.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("symbol.circle"))));
		TEST_ASSERT(window.actionHub().action(QStringLiteral("symbol.circle"))->isChecked());
		dragGrid(canvas, QPointF(6, 6), QPointF(7.05, 6.02));
		TEST_COMPARE(editor->draft().symbol.shapes.size(), before.symbol.shapes.size() + 1);
		if (editor->draft().symbol.shapes.size() != before.symbol.shapes.size() + 1)
			return;
		const SymbolShape circle = editor->draft().symbol.shapes.back();
		TEST_ASSERT(circle.type == SymbolShape::Type::Circle);
		TEST_ASSERT(circle.position == QPointF(6, 6));
		TEST_ASSERT(qAbs(circle.radius - 1) < 1e-9);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		const Definition* stored = window.session().context().project.definition(part);
		TEST_ASSERT(stored && stored->symbols.at(QStringLiteral("IEC")).shapes.size() == before.symbol.shapes.size() + 1);

		// A text: the text tool's click opens the in-place editor.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("symbol.text")).ok);
		clickGrid(canvas, QPointF(8, 4));
		TEST_ASSERT(canvas.textEdit() != nullptr);
		if (!canvas.textEdit())
			return;
		TEST_ASSERT(UnitTest::Gui::clearAndType(canvas.textEdit(), QStringLiteral("K")));
		TEST_ASSERT(UnitTest::Gui::keyClick(canvas.textEdit(), Qt::Key_Return));
		TEST_COMPARE(editor->draft().symbol.shapes.size(), before.symbol.shapes.size() + 2);
		TEST_ASSERT(editor->draft().symbol.shapes.back().type == SymbolShape::Type::Text);
		TEST_COMPARE(editor->draft().symbol.shapes.back().text, QString("K"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 2);

		// Two pins: a contact's pins come in pairs, so the second click adds both with one part.setPins.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("symbol.pin")).ok);
		TEST_COMPARE(editor->pinsPerGesture(), 2);
		clickGrid(canvas, QPointF(10.2, 2));
		TEST_COMPARE(editor->pinTool().pending().size(), std::size_t(1));
		TEST_COMPARE(window.session().undoStack().count(), steps + 2);
		clickGrid(canvas, QPointF(10, 8));
		TEST_COMPARE(editor->draft().pins.size(), before.pins.size() + 2);
		TEST_COMPARE(window.session().undoStack().count(), steps + 3);
		stored = window.session().context().project.definition(part);
		TEST_ASSERT(stored && stored->pins().size() == before.pins.size() + 2);
		if (editor->draft().pins.size() == before.pins.size() + 2)
		{
			TEST_ASSERT(editor->draft().pins[before.pins.size()].position == QPoint(10, 2));
			TEST_ASSERT(editor->draft().pins[before.pins.size() + 1].position == QPoint(10, 8));
		}

		// Undo step by step.
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(editor->draft().pins.size(), before.pins.size());
		TEST_COMPARE(editor->draft().symbol.shapes.size(), before.symbol.shapes.size() + 2);
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(editor->draft().symbol.shapes.size(), before.symbol.shapes.size() + 1);
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(editor->draft().symbol == before.symbol);
		TEST_COMPARE(window.session().undoStack().index(), steps);	// three steps back
		TEST_ASSERT(window.symbolEditors().editor(part) == editor);	// the part is still there

		// Undoing part.new removes the part: its editor closes.
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		QApplication::processEvents();
		TEST_ASSERT(window.symbolEditors().editor(part) == nullptr);
		TEST_ASSERT(!symbolTabShown(window));
	}

	// The Library list's menu of a library part: Edit Symbol is off (not in the project), Edit Copy copies the part into
	// the project and opens the copy, whose own menu offers Edit Symbol.
	TEST_FUNCTION(libraryEditCopy)
	{
		TEST_START;
		using namespace SymbolEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(newProject(window));
		std::unique_ptr<QMenu> menu(tileMenu(window, kLamp));
		TEST_ASSERT(menu != nullptr);
		if (!menu)
			return;
		QAction* editSymbol = menu->findChild<QAction*>(QStringLiteral("library.menu.editSymbol"));
		QAction* editCopy = menu->findChild<QAction*>(QStringLiteral("library.menu.editCopy"));
		TEST_ASSERT(editSymbol && editCopy);
		if (!editSymbol || !editCopy)
			return;
		TEST_ASSERT(!editSymbol->isEnabled());
		TEST_ASSERT(editCopy->isEnabled());

		const std::size_t definitions = window.session().context().project.definitions().size();
		const int steps = window.session().undoStack().count();
		editCopy->trigger();
		QApplication::processEvents();
		const Project& project = window.session().context().project;
		TEST_COMPARE(project.definitions().size(), definitions + 1);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		const std::vector<SymbolEditor*> editors = window.symbolEditors().editors();
		TEST_COMPARE(editors.size(), std::size_t(1));
		if (editors.size() != 1)
			return;
		const Definition* copy = editors.front()->part();
		TEST_ASSERT(copy != nullptr && copy->id() != QUuid::fromString(kLamp));
		if (!copy)
			return;
		TEST_ASSERT(localized(copy->name, QStringLiteral("en")).endsWith(QStringLiteral(" (copy)")));
		TEST_ASSERT(editors.front()->editable());
		TEST_ASSERT(symbolTabShown(window));

		// The copy is listed under "This project", where Edit Symbol opens it.
		const QString copyId = copy->id().toString(QUuid::WithoutBraces);
		QToolButton* listed = window.componentBrowser().tile(copyId, ComponentBrowser::kProjectSource);
		TEST_ASSERT(listed != nullptr);
		if (!listed)
			return;
		menu.reset(tileMenu(window, copyId));
		editSymbol = menu->findChild<QAction*>(QStringLiteral("library.menu.editSymbol"));
		TEST_ASSERT(editSymbol && editSymbol->isEnabled());
		// A double click on the copy's tile opens its editor too (one editor per part: the open one stays).
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.searchParts")).ok);	// the browser in front
		listed = window.componentBrowser().tile(copyId, ComponentBrowser::kProjectSource);
		TEST_ASSERT(listed && listed->isVisible());
		if (!listed)
			return;
		TEST_ASSERT(UnitTest::Gui::doubleClick(listed));
		TEST_COMPARE(window.symbolEditors().editors().size(), std::size_t(1));
	}

	// The Symbol tab shows while the editor's canvas has the focus, stays while the focus is in the ribbon and hides once
	// a sheet view has it; focusing the editor again shows it again. A command opening the editor shows it too.
	TEST_FUNCTION(ribbonTabFollowsFocus)
	{
		TEST_START;
		using namespace SymbolEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(!symbolTabShown(window));
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("symbol.select"))->isEnabled());
		const QUuid part = newContact(window, QStringLiteral("Focus contact"));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", part.toString() } }).ok);
		SymbolEditor* editor = window.symbolEditors().editor(part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		TEST_ASSERT(symbolTabShown(window));
		TEST_ASSERT(window.symbolEditors().active() == editor);
		TEST_ASSERT(window.actionHub().action(QStringLiteral("symbol.select"))->isEnabled());

		QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.symbol.select"));
		TEST_ASSERT(button != nullptr);
		if (button)
			focus(window, *button);
		TEST_ASSERT(symbolTabShown(window));

		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.open"), { { "definition", window.session().context().project.root.toString() } }).ok);
		focus(window, window.sheetView());
		TEST_ASSERT(!symbolTabShown(window));
		TEST_ASSERT(window.symbolEditors().active() == nullptr);
		TEST_ASSERT(!window.actionHub().action(QStringLiteral("symbol.select"))->isEnabled());

		focus(window, editor->canvas());
		TEST_ASSERT(symbolTabShown(window));
		TEST_ASSERT(window.symbolEditors().active() == editor);
	}

	// T-170: on the canvas a band dragged from left to right selects a circle only when it lies wholly inside, one
	// dragged from right to left also when it only touches it (as on the sheet).
	TEST_FUNCTION(bandWindowAndCrossing)
	{
		TEST_START;
		using namespace SymbolEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(newProject(window));
		const QUuid part = newContact(window, QStringLiteral("Band contact"));
		TEST_ASSERT(!part.isNull());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", part.toString(QUuid::WithoutBraces) } }).ok);
		SymbolEditor* editor = window.symbolEditors().editor(part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		SheetView& canvas = editor->canvas();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("symbol.circle")).ok);
		dragGrid(canvas, QPointF(14, 14), QPointF(15, 14));
		TEST_ASSERT(!editor->draft().symbol.shapes.empty() && editor->draft().symbol.shapes.back().type == SymbolShape::Type::Circle);
		if (editor->draft().symbol.shapes.empty())
			return;
		const SymbolItem circle{ SymbolItem::Kind::Shape, editor->draft().symbol.shapes.size() - 1 };
		TEST_ASSERT(window.actionHub().run(QStringLiteral("symbol.select")).ok);
		const auto selected = [&]() {
			const std::vector<SymbolItem>& items = editor->selection();
			return std::find(items.begin(), items.end(), circle) != items.end();
		};

		// The left half of the circle: a window misses it, a crossing takes it (from bottom right to top left).
		dragGrid(canvas, QPointF(12.5, 12.5), QPointF(14, 15.5));
		TEST_ASSERT(!selected());
		dragGrid(canvas, QPointF(14, 15.5), QPointF(12.5, 12.5));
		TEST_ASSERT(selected());
		// Wholly inside: a window takes it (from bottom left to top right).
		clickGrid(canvas, QPointF(20, 20));
		TEST_ASSERT(!selected());
		dragGrid(canvas, QPointF(12.5, 15.5), QPointF(15.5, 12.5));
		TEST_ASSERT(selected());
		// A crossing inside the circle that touches no line takes nothing (an unfilled circle is its outline).
		clickGrid(canvas, QPointF(20, 20));
		dragGrid(canvas, QPointF(14.4, 14.4), QPointF(13.6, 13.6));
		TEST_ASSERT(!selected());
	}

	// T-220: a copy of the coil (a driver) shows the contact mirror placeholder below its drawing; a click selects it, a
	// drag moves it (mirror.at, one step), Delete turns its default off (greyed, one step) and "Show contact mirror by
	// default" turns it on again; Default Position drops `at`. Undo walks back. A contact part has no placeholder.
	TEST_FUNCTION(mirrorPlaceholder)
	{
		TEST_START;
		using namespace SymbolEditorTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));

		// A contact drives nothing: no placeholder.
		const QUuid contact = newContact(window, QStringLiteral("Test contact"));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", contact.toString(QUuid::WithoutBraces) } }).ok);
		SymbolEditor* contactEditor = window.symbolEditors().editor(contact);
		TEST_ASSERT(contactEditor && !contactEditor->draft().mirror);
		TEST_ASSERT(contactEditor && contactEditor->scene().graphicsOf({ SymbolItem::Kind::Mirror, 0 }).empty());

		const CommandResult made = window.actionHub().run(QStringLiteral("part.new"), { { "name", QStringLiteral("Test coil") }, { "from", kCoil } });
		TEST_ASSERT(made.ok);
		const QUuid part = QUuid::fromString(made.data.toString());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", part.toString(QUuid::WithoutBraces) } }).ok);
		SymbolEditor* editor = window.symbolEditors().editor(part);
		TEST_ASSERT(editor && editor->editable());
		if (!editor)
			return;
		const SymbolItem placeholder{ SymbolItem::Kind::Mirror, 0 };
		const SymbolDraft before = editor->draft();
		// The library coil places its mirror below left of its terminals (T-224): `at` set, shown.
		TEST_ASSERT(before.mirror && before.symbol.mirror && before.symbol.mirror->at && before.symbol.mirror->shown);
		TEST_COMPARE(editor->scene().graphicsOf(placeholder).size(), std::size_t(2));	// the dashed box and "13-14"
		const QPointF anchor = contactMirrorAnchor(before.symbol);
		const QRectF box = editor->scene().boundsOf({ placeholder });
		TEST_ASSERT(!box.isNull() && std::abs(box.center().x() - anchor.x()) < 1e-6 && box.top() <= anchor.y() + 1e-6);
		const auto stroke = [&]() {
			const std::vector<Id> graphics = editor->scene().graphicsOf(placeholder);
			const Definition* block = editor->scene().project().definition(editor->scene().block());
			const Sheet* sheet = block ? block->sheet(editor->scene().sheet()) : nullptr;
			if (sheet && !graphics.empty())
				for (const Graphic& graphic : sheet->graphics())
					if (graphic.id() == graphics.front())
						return graphic.shape.stroke;
			return QString();
		};
		TEST_COMPARE(stroke(), QString("label"));
		const int steps = window.session().undoStack().count();
		SheetView& canvas = editor->canvas();

		// A click selects it; a drag one grid down moves it: mirror.at, one step.
		clickGrid(canvas, box.center());
		TEST_ASSERT(editor->selection() == std::vector<SymbolItem>{ placeholder });
		dragGrid(canvas, box.center(), box.center() + QPointF(0, 1));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_ASSERT(editor->draft().symbol.mirror && editor->draft().symbol.mirror->at && editor->draft().symbol.mirror->shown);
		if (editor->draft().symbol.mirror && editor->draft().symbol.mirror->at)
			TEST_ASSERT(QLineF(*editor->draft().symbol.mirror->at, anchor + QPointF(0, 1)).length() < 1e-6);
		const Definition* stored = window.session().context().project.definition(part);
		TEST_ASSERT(stored && stored->symbols.at(QStringLiteral("IEC")).mirror == editor->draft().symbol.mirror);

		// Delete with the placeholder selected: off by default, greyed; the placeholder stays.
		editor->setSelection({ placeholder });
		TEST_ASSERT(UnitTest::Gui::keyClick(&canvas, Qt::Key_Delete));
		TEST_COMPARE(window.session().undoStack().count(), steps + 2);
		TEST_ASSERT(editor->draft().symbol.mirror && !editor->draft().symbol.mirror->shown && editor->draft().symbol.mirror->at);
		TEST_COMPARE(stroke(), QString("dead"));

		// The Symbol page's checkbox shows it, its state follows the symbol.
		const QString name = editor->objectName();
		QCheckBox* shown = nullptr;
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			shown = UnitTest::Gui::find<QCheckBox>(name + QStringLiteral(".mirror.shown"));
			return shown && shown->isVisible();
		}));
		if (!shown)
			return;
		TEST_ASSERT(!shown->isChecked() && shown->isEnabled());
		TEST_ASSERT(UnitTest::Gui::setChecked(shown, true));
		QApplication::processEvents();
		TEST_COMPARE(window.session().undoStack().count(), steps + 3);
		TEST_ASSERT(editor->draft().symbol.mirror && editor->draft().symbol.mirror->shown);
		TEST_COMPARE(stroke(), QString("label"));
		TEST_ASSERT(UnitTest::Gui::setChecked(shown, false));
		QApplication::processEvents();
		TEST_COMPARE(window.session().undoStack().count(), steps + 4);
		TEST_COMPARE(stroke(), QString("dead"));

		// Default Position drops `at`.
		QPushButton* reset = UnitTest::Gui::find<QPushButton>(name + QStringLiteral(".mirror.reset"));
		TEST_ASSERT(reset && reset->isEnabled());
		if (!reset)
			return;
		reset->click();
		QApplication::processEvents();
		TEST_COMPARE(window.session().undoStack().count(), steps + 5);
		TEST_ASSERT(editor->draft().symbol.mirror && !editor->draft().symbol.mirror->at && !editor->draft().symbol.mirror->shown);

		// Undo walks back to the coil's own key.
		for (int k = 0; k < 5; ++k)
			TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(editor->draft().symbol == before.symbol);
		TEST_ASSERT(editor->draft().symbol.mirror == before.symbol.mirror);
		TEST_COMPARE(stroke(), QString("label"));
		QApplication::processEvents();
		TEST_ASSERT(shown->isChecked());
	}
};

TEST_INSTANTIATE(TST_symbolEditor);
