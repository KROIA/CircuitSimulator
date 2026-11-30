// @file TST_sheetFormatBox.h
// @brief The Insert tab's sheet format dropdown (T-128): "ribbon.sheet.format" in the Sheet group shows the current
// sheet's format; choosing None removes the frame, A3 landscape draws it again, one sheet.setFormat undo step each;
// undo, a sheet switch and the Properties panel's format field keep it in step. Unthreaded; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "ParityHelpers.h"
#include "TST_documentProperties.h"
#include <QComboBox>

class TST_sheetFormatBox : public UnitTest::Test
{
	TEST_CLASS(TST_sheetFormatBox)
public:
	TST_sheetFormatBox()
		: Test("TST_sheetFormatBox")
	{
		ADD_TEST(TST_sheetFormatBox::choiceSetsFormat);
		ADD_TEST(TST_sheetFormatBox::followsSheetAndProperties);
	}

private:
	// D-046 default A3 landscape is shown; None hides the frame (its left line at x = 4; 8 before T-218), A3 landscape shows it
	// again, one undo step each; undo restores None and the dropdown follows it.
	TEST_FUNCTION(choiceSetsFormat)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocumentPropertiesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(newProject(window));
		QComboBox* combo = UnitTest::Gui::find<QComboBox>("ribbon.sheet.format");
		TEST_ASSERT(combo != nullptr);
		if (!combo)
			return;
		TEST_ASSERT(combo->parentWidget() == &window.sheetFormatBox());
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", false } }).ok);	// the ribbon's choice only
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.insert")));
		TEST_COMPARE(combo->currentData().toString(), QStringLiteral("A3-landscape"));
		TEST_ASSERT(combo->findData(QStringLiteral("none")) >= 0);
		for (const char* size : { "A4", "A3", "A2", "A1", "A0" })
			for (const char* orientation : { "-portrait", "-landscape" })
				TEST_ASSERT_M(combo->findData(QString::fromLatin1(size) + QString::fromLatin1(orientation)) >= 0, std::string("format ") + size + orientation);

		SheetView& view = window.sheetView();
		view.setTheme(Theme::Kind::Light);
		const Theme& theme = Theme::get(Theme::Kind::Light);
		view.fitRect(QRectF(0, 0, 20, 20));
		const QPointF onFrame(4, 12.3);
		TEST_ASSERT(pixelAt(view, onFrame) == theme.ink);

		ProjectSession& session = window.session();
		const int steps = session.undoStack().count();
		TEST_ASSERT(UnitTest::Gui::selectComboIndex(combo, combo->findData(QStringLiteral("none"))));
		TEST_COMPARE(currentSheet(window)->format, QStringLiteral("none"));
		TEST_COMPARE(session.undoStack().count(), steps + 1);
		TEST_ASSERT(pixelAt(view, onFrame) != theme.ink);

		TEST_ASSERT(UnitTest::Gui::selectComboIndex(combo, combo->findData(QStringLiteral("A3-landscape"))));
		TEST_COMPARE(currentSheet(window)->format, QStringLiteral("A3-landscape"));
		TEST_COMPARE(session.undoStack().count(), steps + 2);
		TEST_ASSERT(pixelAt(view, onFrame) == theme.ink);

		// Choosing the format the sheet has is no step.
		TEST_ASSERT(UnitTest::Gui::selectComboIndex(combo, combo->findData(QStringLiteral("A3-landscape"))));
		TEST_COMPARE(session.undoStack().count(), steps + 2);

		// Undo restores None, the dropdown follows; undo again gives A3 landscape back.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(currentSheet(window)->format, QStringLiteral("none"));
		TEST_COMPARE(combo->currentData().toString(), QStringLiteral("none"));
		TEST_ASSERT(pixelAt(view, onFrame) != theme.ink);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(combo->currentData().toString(), QStringLiteral("A3-landscape"));
		TEST_ASSERT(pixelAt(view, onFrame) == theme.ink);

		// Disabled while simulating (sheet.setFormat is an edit).
		TEST_ASSERT(combo->isEnabled());
		TEST_ASSERT(session.run(QStringLiteral("sim.start")).ok);
		TEST_ASSERT(!combo->isEnabled());
		TEST_ASSERT(session.run(QStringLiteral("sim.stop")).ok);
		TEST_ASSERT(combo->isEnabled());
	}

	// A sheet switch shows the other sheet's format; a format chosen in the Properties panel shows in the dropdown.
	TEST_FUNCTION(followsSheetAndProperties)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace DocumentPropertiesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(newProject(window));
		QComboBox* combo = UnitTest::Gui::find<QComboBox>("ribbon.sheet.format");
		TEST_ASSERT(combo != nullptr);
		if (!combo)
			return;
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.insert")));
		ProjectSession& session = window.session();
		const Id first = session.context().sheet;
		const CommandResult added = session.run(QStringLiteral("sheet.add"));
		TEST_ASSERT(added.ok);
		const Id second = Id(added.data.toULongLong());
		TEST_ASSERT(session.run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(second) }, { "format", "A4-portrait" } }).ok);

		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.open"), { { "definition", session.context().block.toString() }, { "sheet", qulonglong(second) } }).ok);
		TEST_COMPARE(session.context().sheet, second);
		TEST_COMPARE(combo->currentData().toString(), QStringLiteral("A4-portrait"));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.open"), { { "definition", session.context().block.toString() }, { "sheet", qulonglong(first) } }).ok);
		TEST_COMPARE(combo->currentData().toString(), QStringLiteral("A3-landscape"));

		TEST_ASSERT(chooseData(QStringLiteral("properties.sheet.format"), QStringLiteral("A2-portrait")));
		TEST_COMPARE(currentSheet(window)->format, QStringLiteral("A2-portrait"));
		TEST_COMPARE(combo->currentData().toString(), QStringLiteral("A2-portrait"));

		// The dropdown's choice shows in the Properties panel's field.
		TEST_ASSERT(UnitTest::Gui::selectComboIndex(combo, combo->findData(QStringLiteral("A0-landscape"))));
		QComboBox* field = waitFind<QComboBox>(QStringLiteral("properties.sheet.format"));
		TEST_ASSERT(field && field->currentData().toString() == QStringLiteral("A0-landscape"));
	}
};

TEST_INSTANTIATE(TST_sheetFormatBox);
