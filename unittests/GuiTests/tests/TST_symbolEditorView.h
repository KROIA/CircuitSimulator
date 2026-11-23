// @file TST_symbolEditorView.h
// @brief The start view of the symbol editor (T-142): New Part (the dialog), Edit Symbol (view.symbolEditor on a project
// part), Edit Copy (the Library menu of a library part) and a block's own symbol each open with the symbol's bounds in
// the middle of the canvas, the larger side filling 40-90 % of it (or the zoom at the views' limit); a wheel zoom
// survives switching to the sheet tab and back; F fits again. MainWindow with a new project, unthreaded; synthetic
// input in a ForeignInputGuard, no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "TST_symbolEditor.h"
#include <QAction>
#include <QApplication>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace SymbolEditorViewTestHelpers
{
	using namespace CircuitSimulator;

	constexpr double kCentreTolerance = 3;	// pixels

	inline std::string describe(const SymbolEditor& editor)
	{
		const SheetView& canvas = editor.canvas();
		const QRectF bounds = editor.draft().symbol.bounds.normalized();
		const QPointF centre = canvas.toViewport(bounds.center());
		return "view " + std::to_string(canvas.width()) + "x" + std::to_string(canvas.height()) + ", zoom " + std::to_string(canvas.zoom()) +
			   ", bounds " + std::to_string(bounds.width()) + "x" + std::to_string(bounds.height()) + " centred at " + std::to_string(centre.x()) +
			   "," + std::to_string(centre.y());
	}

	// The symbol's bounds lie in the middle of the canvas, within kCentreTolerance.
	inline bool centred(const SymbolEditor& editor)
	{
		const SheetView& canvas = editor.canvas();
		const QPointF offset = canvas.toViewport(editor.draft().symbol.bounds.normalized().center()) - QPointF(canvas.width(), canvas.height()) / 2;
		return std::abs(offset.x()) <= kCentreTolerance && std::abs(offset.y()) <= kCentreTolerance;
	}

	// The larger side of the bounds (relative to the view) fills 40-90 % of it, or the zoom is at the views' limit.
	inline bool filled(const SymbolEditor& editor)
	{
		const SheetView& canvas = editor.canvas();
		const QRectF bounds = editor.draft().symbol.bounds.normalized();
		const double share = std::max(bounds.width() * canvas.pixelsPerGrid() / canvas.width(), bounds.height() * canvas.pixelsPerGrid() / canvas.height());
		const bool capped = std::abs(canvas.zoom() - SheetView::kMaxZoom) < 1e-9;
		return capped ? share <= 0.9 : share >= 0.4 && share <= 0.9;
	}

	inline void wheel(QWidget& view, const QPointF& position, int notches)
	{
		QWheelEvent event(position, view.mapToGlobal(position), QPoint(), QPoint(0, notches * 120), Qt::NoButton, Qt::NoModifier,
						  Qt::NoScrollPhase, false);
		QApplication::sendEvent(&view, &event);
	}
}

class TST_symbolEditorView : public UnitTest::Test
{
	TEST_CLASS(TST_symbolEditorView)
public:
	TST_symbolEditorView()
		: Test("TST_symbolEditorView")
	{
		ADD_TEST(TST_symbolEditorView::startViewFitsTheSymbol);
	}

private:
	// The start view of `editor`, then: a wheel zoom and a pan (the user's) stay after showing the root sheet's tab and
	// the editor's tab again; F fits the symbol again. Stops at the first failed check.
	void checkView(TestResults& results, CircuitSimulator::MainWindow& window, CircuitSimulator::SymbolEditor* editor, const char* what)
	{
		using namespace SymbolEditorViewTestHelpers;
		TEST_ASSERT_M(editor != nullptr, std::string(what) + ": the editor opened");
		if (!editor)
			return;
		QApplication::processEvents();
		SheetView& canvas = editor->canvas();
		TEST_ASSERT_M(canvas.isVisible() && canvas.width() > 200 && canvas.height() > 200, std::string(what) + ": " + describe(*editor));
		TEST_ASSERT_M(!editor->draft().symbol.bounds.isNull(), std::string(what) + ": the symbol has bounds");
		TEST_ASSERT_M(centred(*editor), std::string(what) + ": the bounds are centred: " + describe(*editor));
		TEST_ASSERT_M(filled(*editor), std::string(what) + ": the bounds fill the view: " + describe(*editor));

		// The user's zoom (wheel, off centre) and pan survive switching tabs.
		wheel(canvas, QPointF(canvas.width() / 3.0, canvas.height() / 3.0), -2);
		canvas.setOrigin(canvas.origin() + QPointF(1.5, -0.75));
		QApplication::processEvents();
		const double zoom = canvas.zoom();
		const QPointF origin = canvas.origin();
		window.centreArea().showPage(&window.sheetView());
		QApplication::processEvents();
		TEST_ASSERT_M(!canvas.isVisible(), std::string(what) + ": the sheet tab is in front");
		window.centreArea().showPage(editor);
		QApplication::processEvents();
		TEST_ASSERT_M(canvas.isVisible(), std::string(what) + ": the editor tab is in front again");
		TEST_ASSERT_M(canvas.zoom() == zoom && canvas.origin() == origin, std::string(what) + ": the user's view stays: " + describe(*editor));

		// F fits the symbol again. The key carries its text as a real one does: the canvas takes printable keys before
		// the window's shortcuts (isSheetCommandKey), so the window's view.fit (the sheet) does not get it.
		canvas.setFocus(Qt::OtherFocusReason);
		for (QEvent::Type type : { QEvent::KeyPress, QEvent::KeyRelease })
		{
			QKeyEvent key(type, Qt::Key_F, Qt::NoModifier, QStringLiteral("f"));
			QApplication::sendEvent(&canvas, &key);
		}
		QApplication::processEvents();
		TEST_ASSERT_M(centred(*editor) && filled(*editor) && canvas.zoom() != zoom, std::string(what) + ": F fits the symbol: " + describe(*editor));
	}

	TEST_FUNCTION(startViewFitsTheSymbol)
	{
		TEST_START;
		using namespace SymbolEditorViewTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(SymbolEditorTestHelpers::newProject(window));

		// New Part: the dialog's OK opens the new part's editor.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("dialog.newPart")).ok);
		QPointer<NewPartDialog> dialog = UnitTest::Gui::find<NewPartDialog>(QStringLiteral("dialog.newPart"));
		TEST_ASSERT(dialog && dialog->isVisible());
		if (!dialog)
			return;
		TEST_ASSERT(dialog->setBehaviour(QStringLiteral("Load")));
		TEST_ASSERT(UnitTest::Gui::clearAndType(&dialog->nameField(), QStringLiteral("Buzzer")));
		QDialogButtonBox* buttons = UnitTest::Gui::find<QDialogButtonBox>(QStringLiteral("newPart.buttons"));
		TEST_ASSERT(buttons && UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
		QApplication::processEvents();
		if (dialog && dialog->isVisible())
			dialog->reject();	// never left open
		std::vector<SymbolEditor*> editors = window.symbolEditors().editors();
		TEST_COMPARE(editors.size(), std::size_t(1));
		checkView(results, window, editors.empty() ? nullptr : editors.front(), "New Part");

		// Edit Symbol: a part of the project.
		const QUuid contact = SymbolEditorTestHelpers::newContact(window, QStringLiteral("Relay contact"));
		TEST_ASSERT(!contact.isNull());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", contact.toString(QUuid::WithoutBraces) } }).ok);
		checkView(results, window, window.symbolEditors().editor(contact), "Edit Symbol");

		// Edit Copy: the Library menu of a library part copies it and opens the copy.
		std::unique_ptr<QMenu> menu(SymbolEditorTestHelpers::tileMenu(window, SymbolEditorTestHelpers::kLamp));
		QAction* editCopy = menu ? menu->findChild<QAction*>(QStringLiteral("library.menu.editCopy")) : nullptr;
		TEST_ASSERT(editCopy && editCopy->isEnabled());
		if (!editCopy)
			return;
		const std::size_t before = window.symbolEditors().editors().size();
		editCopy->trigger();
		menu.reset();
		QApplication::processEvents();
		editors = window.symbolEditors().editors();
		TEST_COMPARE(editors.size(), before + 1);
		SymbolEditor* copy = nullptr;
		for (SymbolEditor* editor : editors)
			if (editor->part() && editor->part()->id() != contact && localized(editor->part()->name, QStringLiteral("en")).endsWith(QStringLiteral(" (copy)")))
				copy = editor;
		checkView(results, window, copy, "Edit Copy");

		// A block's own symbol (its generated appearance).
		const CommandResult block = window.actionHub().run(QStringLiteral("block.new"), { { "name", "Pump unit" } });
		TEST_ASSERT(block.ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", block.data.toString() } }).ok);
		checkView(results, window, window.symbolEditors().editor(QUuid::fromString(block.data.toString())), "Block symbol");
	}
};

TEST_INSTANTIATE(TST_symbolEditorView);
