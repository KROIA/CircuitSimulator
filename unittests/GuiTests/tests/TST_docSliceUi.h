// @file TST_docSliceUi.h
// @brief The M4 documentation vertical slice (T-115) in the main window: the fixture unittests/fixtures/docSlice.csim
// opens with its two A3-landscape sheets Power and Control; each sheet's tab draws the frame (its left line at x = 4
// in the theme's ink, paper inside); the File tab's SVG export (file.exportSvg through ExportTools, prompt injected)
// writes the shown sheet with the contact mirror; Ctrl+click on a page reference goes to its partner (T-156), also
// while the simulation runs (T-158). No dialogs, no sleeps; synthetic input only to the test's own window, inside
// ForeignInputGuard.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "TST_selectTool.h"
#include <QApplication>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

namespace DocSliceUiTestHelpers
{
	using namespace CircuitSimulator;

	inline QString fixturePath()
	{
		return QStringLiteral(CS_FIXTURES_DIR "/docSlice.csim");
	}

	// The view's pixel at `grid`; the view takes no focus, so no keyboard cursor is drawn (I-025).
	inline QColor pixelAt(SheetView& view, const QPointF& grid)
	{
		view.setFocusPolicy(Qt::NoFocus);
		view.clearFocus();
		const QImage image = view.grab().toImage();
		const QPointF at = view.toViewport(grid) * image.devicePixelRatio();
		return image.pixelColor(int(at.x()), int(at.y()));
	}
}

class TST_docSliceUi : public UnitTest::Test
{
	TEST_CLASS(TST_docSliceUi)
public:
	TST_docSliceUi()
		: Test("TST_docSliceUi")
	{
		ADD_TEST(TST_docSliceUi::framesOnBothTabs);
		ADD_TEST(TST_docSliceUi::svgExport);
		ADD_TEST(TST_docSliceUi::ctrlClickPageReference);
		ADD_TEST(TST_docSliceUi::ctrlClickPageReferenceSimulating);
	}

private:
	// Both sheets open in their own tab, and each draws its frame: ink on the frame's left line, paper right of it.
	TEST_FUNCTION(framesOnBothTabs)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocSliceUiTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		window.session().setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", fixturePath() } }).ok);
		const Project& project = window.session().context().project;
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root && root->sheets().size() == 2);
		if (!root || root->sheets().size() != 2)
			return;
		const QUuid block = project.root;
		const std::vector<Id> sheets = { root->sheets()[0].id(), root->sheets()[1].id() };

		const Theme& theme = Theme::get(Theme::Kind::Light);
		std::vector<SheetView*> views;
		for (const Id sheet : sheets)
		{
			SheetView* view = window.showLocation(block, sheet);
			QApplication::processEvents();
			TEST_ASSERT(view && view->sheet() == sheet && &window.sheetView() == view);
			if (!view)
				return;
			views.push_back(view);
			TEST_ASSERT(window.session().isEnabled(QStringLiteral("view.fitPage")));
			view->setTheme(Theme::Kind::Light);
			view->fitRect(QRectF(0, 0, 20, 20));
			TEST_ASSERT(pixelAt(*view, QPointF(4, 12.3)) == theme.ink);		// the frame's left line (x = 8 before T-218)
			TEST_ASSERT(pixelAt(*view, QPointF(12.5, 12.5)) == theme.bg);	// paper inside the frame
			TEST_ASSERT(pixelAt(*view, QPointF(2.5, 2.5)) == theme.bg);		// paper in the corner margin (no zone label)
		}
		TEST_ASSERT(views.size() == 2 && views[0] != views[1]);
		TEST_ASSERT(window.sheetViews().size() >= 2);
	}

	// The shown sheet (Control) as SVG: the file is written, with its title block and the mirror under Q1.
	TEST_FUNCTION(svgExport)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocSliceUiTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		window.session().setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", fixturePath() } }).ok);
		const Project& project = window.session().context().project;
		const Definition* root = project.definition(project.root);
		TEST_ASSERT(root && root->sheets().size() == 2);
		if (!root || root->sheets().size() != 2)
			return;
		TEST_ASSERT(window.showLocation(project.root, root->sheets()[1].id()) != nullptr);
		QApplication::processEvents();
		window.actionHub().refresh();

		ExportTools* tools = window.findChild<ExportTools*>(QStringLiteral("exportTools"));
		TEST_ASSERT(tools != nullptr);
		if (!tools)
			return;
		const QString path = dir.filePath("control.svg");
		QStringList extensions;
		tools->setFilePrompt([&extensions, &path](const QString& extension, const QString&) {
			extensions.append(extension);
			return path;
		});
		TEST_ASSERT(window.actionHub().action(QStringLiteral("file.exportSvg"))->isEnabled());
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("file.exportSvg"))));
		TEST_COMPARE(extensions, QStringList({ "svg" }));
		QFile file(path);
		TEST_ASSERT(file.open(QIODevice::ReadOnly));
		const QString svg = QString::fromUtf8(file.readAll());
		TEST_ASSERT(svg.contains("width=\"420mm\"") && svg.contains("height=\"297mm\""));
		TEST_ASSERT(svg.contains("DOC-115"));		// the title block's drawing number
		TEST_ASSERT(svg.contains("1.3 1-2"));		// the contact mirror under Q1
		TEST_ASSERT(svg.contains("/1.7"));			// page reference partners on Power
		TEST_ASSERT(!QFile::exists(dir.filePath("control-1.svg")));	// the shown sheet only
	}

	// T-156: with Ctrl held over the page reference L+ on Power the cursor is a pointing hand; Ctrl+click shows its
	// partner L+ on Control in the same view, selected (the clicked label is not added); Back returns to Power, and
	// Ctrl+click on the partner goes back to the first L+. Synthetic events on the test's own window.
	TEST_FUNCTION(ctrlClickPageReference)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		window.session().setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", DocSliceUiTestHelpers::fixturePath() } }).ok);
		const Project& project = window.session().context().project;
		const Definition* rootBlock = project.definition(project.root);
		TEST_ASSERT(rootBlock && rootBlock->sheets().size() == 2);
		if (!rootBlock || rootBlock->sheets().size() != 2)
			return;
		const Id power = rootBlock->sheets()[0].id();
		const Id control = rootBlock->sheets()[1].id();
		const auto pageReference = [&](Id sheet) -> const Label* {
			for (const Label& label : rootBlock->sheet(sheet)->labels())
				if (label.kind == Label::Kind::PageReference && label.name == QStringLiteral("L+"))
					return &label;
			return nullptr;
		};
		const Label* from = pageReference(power);
		const Label* to = pageReference(control);
		TEST_ASSERT(from && to);
		if (!from || !to)
			return;
		const Id fromId = from->id();
		const Id toId = to->id();
		const QRectF fromBox = labelBounds(*from);
		const QRectF toBox = labelBounds(*to);

		SheetView* view = window.showLocation(project.root, power);
		QApplication::processEvents();
		TEST_ASSERT(view && view->sheet() == power);
		if (!view)
			return;
		view->fit();
		QApplication::processEvents();
		SelectTool* tool = dynamic_cast<SelectTool*>(&view->tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;
		window.session().setSelection({});

		// Over it without Ctrl: the arrow; with Ctrl: the hand.
		const QPointF at = view->toViewport(fromBox.center());
		mouse(*view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		TEST_COMPARE(tool->hoveredPageReference(), fromId);
		TEST_ASSERT(view->cursor().shape() != Qt::PointingHandCursor);
		mouse(*view, QEvent::MouseMove, at + QPointF(1, 0), Qt::NoButton, Qt::NoButton, Qt::ControlModifier);
		TEST_ASSERT(view->cursor().shape() == Qt::PointingHandCursor);

		// Ctrl+click: Control, the partner selected and in view.
		mouse(*view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
		mouse(*view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
		QApplication::processEvents();
		TEST_ASSERT(&window.sheetView() == view);
		TEST_COMPARE(view->sheet(), control);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ toId });
		const QRectF shown(view->toGrid(QPointF(0, 0)), view->toGrid(QPointF(view->width(), view->height())));
		TEST_ASSERT(shown.contains(toBox));

		// Back returns to Power.
		TEST_ASSERT(view->back());
		QApplication::processEvents();
		TEST_COMPARE(view->sheet(), power);

		// From the partner the jump goes back to the first L+.
		TEST_ASSERT(view->forward());
		QApplication::processEvents();
		TEST_COMPARE(view->sheet(), control);
		const QPointF partner = view->toViewport(toBox.center());
		mouse(*view, QEvent::MouseButtonPress, partner, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
		mouse(*view, QEvent::MouseButtonRelease, partner, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
		QApplication::processEvents();
		TEST_COMPARE(view->sheet(), power);
		TEST_ASSERT(window.session().context().selection == std::vector<Id>{ fromId });
		TEST_COMPARE(window.session().undoStack().count(), 0);
	}

	// T-158: the same during the simulation (operate tool): over L+ on Power the status hint names it; Ctrl+click
	// shows the partner L+ on Control in the same view, in view and pulsing (simulation mode selects parts only, so
	// nothing is selected), operating nothing; Back returns, and Ctrl+click on the partner goes back to the first L+.
	TEST_FUNCTION(ctrlClickPageReferenceSimulating)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace SelectToolTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		window.session().setThreaded(false);
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(window.session().run(QStringLiteral("file.open"), { { "path", DocSliceUiTestHelpers::fixturePath() } }).ok);
		const Project& project = window.session().context().project;
		const Definition* rootBlock = project.definition(project.root);
		TEST_ASSERT(rootBlock && rootBlock->sheets().size() == 2);
		if (!rootBlock || rootBlock->sheets().size() != 2)
			return;
		const Id power = rootBlock->sheets()[0].id();
		const Id control = rootBlock->sheets()[1].id();
		const auto pageReference = [&](Id sheet) -> const Label* {
			for (const Label& label : rootBlock->sheet(sheet)->labels())
				if (label.kind == Label::Kind::PageReference && label.name == QStringLiteral("L+"))
					return &label;
			return nullptr;
		};
		const Label* from = pageReference(power);
		const Label* to = pageReference(control);
		TEST_ASSERT(from && to);
		if (!from || !to)
			return;
		const Id fromId = from->id();
		const Id toId = to->id();
		const QRectF fromBox = labelBounds(*from);
		const QRectF toBox = labelBounds(*to);

		SheetView* view = window.showLocation(project.root, power);
		QApplication::processEvents();
		TEST_ASSERT(view && view->sheet() == power);
		if (!view)
			return;
		view->fit();
		QApplication::processEvents();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		OperateTool* tool = dynamic_cast<OperateTool*>(&view->tool());
		TEST_ASSERT(tool != nullptr);
		if (!tool)
			return;

		// Over it: the hint names it; with Ctrl the pointing hand.
		const QPointF at = view->toViewport(fromBox.center());
		mouse(*view, QEvent::MouseMove, at, Qt::NoButton, Qt::NoButton);
		TEST_COMPARE(tool->hoveredPageReference(), fromId);
		TEST_ASSERT(tool->statusHint().contains(QStringLiteral("L+")));
		mouse(*view, QEvent::MouseMove, at + QPointF(1, 0), Qt::NoButton, Qt::NoButton, Qt::ControlModifier);
		TEST_ASSERT(view->cursor().shape() == Qt::PointingHandCursor);

		// Ctrl+click: Control, the partner in view and pulsing, nothing selected or operated.
		mouse(*view, QEvent::MouseButtonPress, at, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
		mouse(*view, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
		QApplication::processEvents();
		TEST_ASSERT(&window.sheetView() == view);
		TEST_COMPARE(view->sheet(), control);
		TEST_COMPARE(window.session().context().sheet, control);
		TEST_ASSERT(window.session().context().selection.empty());
		TEST_COMPARE(view->attention(), toId);
		const QRectF shown(view->toGrid(QPointF(0, 0)), view->toGrid(QPointF(view->width(), view->height())));
		TEST_ASSERT(shown.contains(toBox));
		TEST_ASSERT(tool->locked().isEmpty());
		TEST_ASSERT(window.session().context().simulating());
		TEST_ASSERT(dynamic_cast<OperateTool*>(&view->tool()) == tool);

		// Back returns to Power; from the partner the jump goes back to the first L+.
		TEST_ASSERT(view->back());
		QApplication::processEvents();
		TEST_COMPARE(view->sheet(), power);
		TEST_ASSERT(view->forward());
		QApplication::processEvents();
		TEST_COMPARE(view->sheet(), control);
		const QPointF partner = view->toViewport(toBox.center());
		mouse(*view, QEvent::MouseButtonPress, partner, Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
		mouse(*view, QEvent::MouseButtonRelease, partner, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
		QApplication::processEvents();
		TEST_COMPARE(view->sheet(), power);
		TEST_COMPARE(view->attention(), fromId);
		TEST_COMPARE(window.session().undoStack().count(), 0);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
	}
};

TEST_INSTANTIATE(TST_docSliceUi);
