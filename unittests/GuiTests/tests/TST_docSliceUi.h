// @file TST_docSliceUi.h
// @brief The M4 documentation vertical slice (T-115) in the main window: the fixture unittests/fixtures/docSlice.csim
// opens with its two A3-landscape sheets Power and Control; each sheet's tab draws the frame (its left line at x = 8
// in the theme's ink, paper inside); the File tab's SVG export (file.exportSvg through ExportTools, prompt injected)
// writes the shown sheet with the contact mirror. No dialogs, no sleeps, no synthetic input.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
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
			TEST_ASSERT(pixelAt(*view, QPointF(8, 12.3)) == theme.ink);		// the frame's left line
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
};

TEST_INSTANTIATE(TST_docSliceUi);
