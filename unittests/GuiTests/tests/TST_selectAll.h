// @file TST_selectAll.h
// @brief Select All (T-194): edit.selectAll (Ctrl+A, QKeySequence::SelectAll) selects every instance, wire, label and
// graphic of the shown sheet and nothing of another sheet; a text field and a spin box keep their own Ctrl+A; while
// simulating the command is disabled and Ctrl+A selects nothing; the Home tab's Selection group has its button with the
// shortcut in the tooltip. MainWindow with the latch example, unthreaded; keys through Qt's shortcut map.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "KeyRouting.h"
#include "tests/ParityHelpers.h"
#include <QAction>
#include <QApplication>
#include <QLineEdit>
#include <QSpinBox>
#include <QStatusBar>
#include <QToolButton>
#include <algorithm>

namespace SelectAllTestHelpers
{
	using namespace CircuitSimulator;

	inline bool openLatch(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.openProject(QStringLiteral(":/examples/latch.csim"));
	}

	// Every instance, wire, label and graphic id of a sheet, sorted.
	inline std::vector<Id> idsOf(const Sheet& sheet)
	{
		std::vector<Id> ids;
		for (const Instance& instance : sheet.instances())
			ids.push_back(instance.id());
		for (const Wire& wire : sheet.wires())
			ids.push_back(wire.id());
		for (const Label& label : sheet.labels())
			ids.push_back(label.id());
		for (const Graphic& graphic : sheet.graphics())
			ids.push_back(graphic.id());
		std::sort(ids.begin(), ids.end());
		return ids;
	}

	inline std::vector<Id> sortedSelection(MainWindow& window)
	{
		std::vector<Id> ids = window.session().context().selection;
		std::sort(ids.begin(), ids.end());
		return ids;
	}
}

class TST_selectAll : public UnitTest::Test
{
	TEST_CLASS(TST_selectAll)
public:
	TST_selectAll()
		: Test("TST_selectAll")
	{
		ADD_TEST(TST_selectAll::ctrlASelectsTheShownSheet);
		ADD_TEST(TST_selectAll::textFieldsKeepTheirCtrlA);
		ADD_TEST(TST_selectAll::disabledWhileSimulating);
		ADD_TEST(TST_selectAll::ribbonButton);
	}

private:
	// Ctrl+A in the sheet view runs edit.selectAll: the shown sheet whole, a second sheet's part not; on the second
	// sheet only its part. One more Ctrl+A changes nothing; no undo step.
	TEST_FUNCTION(ctrlASelectsTheShownSheet)
	{
		TEST_START;
		using namespace SelectAllTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		QAction* action = window.actionHub().action(QStringLiteral("edit.selectAll"));
		TEST_ASSERT(action != nullptr);
		if (!action)
			return;
		TEST_COMPARE(action->shortcut(), QKeySequence(QKeySequence::SelectAll));
		TEST_ASSERT(action->isEnabled());

		// A second sheet with a lamp on it.
		const Project& project = window.session().context().project;
		const Id first = window.session().context().sheet;
		const CommandResult added = window.session().run(QStringLiteral("sheet.add"));
		TEST_ASSERT(added.ok);
		const Id second = Id(added.data.toULongLong());
		TEST_ASSERT(window.session().run(QStringLiteral("edit.place"), { { "definition", QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a") },
																		  { "x", 10 }, { "y", 10 }, { "sheet", qulonglong(second) } }).ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.open"), { { "sheet", qulonglong(first) } }).ok);
		QApplication::processEvents();
		TEST_COMPARE(window.session().context().sheet, first);
		const Definition* root = project.definition(project.root);
		const std::vector<Id> firstIds = idsOf(*root->sheet(first));
		const std::vector<Id> secondIds = idsOf(*root->sheet(second));
		TEST_ASSERT(!firstIds.empty() && secondIds.size() == 1);
		const int steps = window.session().undoStack().count();

		window.session().setSelection({});
		const bool taken = KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_A, Qt::ControlModifier);
		TEST_ASSERT(taken);
		TEST_ASSERT(sortedSelection(window) == firstIds);
		TEST_ASSERT(std::find(window.session().context().selection.begin(), window.session().context().selection.end(), secondIds.front())
					== window.session().context().selection.end());
		TEST_ASSERT(KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_A, Qt::ControlModifier));
		TEST_ASSERT(sortedSelection(window) == firstIds);
		TEST_COMPARE(window.session().undoStack().count(), steps);

		// The command with another sheet, and with no such sheet.
		const CommandResult other = window.actionHub().run(QStringLiteral("edit.selectAll"), { { "sheet", qulonglong(second) } });
		TEST_ASSERT(other.ok);
		TEST_ASSERT(sortedSelection(window) == secondIds);
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("edit.selectAll"), { { "sheet", qulonglong(987654) } }).ok);
		TEST_ASSERT(sortedSelection(window) == secondIds);
	}

	// A focused text field (the browser's filter) and a spin box take Ctrl+A themselves: their text is selected, the
	// sheet's selection stays.
	TEST_FUNCTION(textFieldsKeepTheirCtrlA)
	{
		TEST_START;
		using namespace SelectAllTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		window.actionHub().run(QStringLiteral("view.panel.library"), { { "visible", true } });
		QApplication::processEvents();
		window.session().setSelection({});
		QLineEdit* filter = UnitTest::Gui::find<QLineEdit>("componentBrowser.filter");
		TEST_ASSERT(filter != nullptr);
		if (!filter)
			return;
		filter->setText(QStringLiteral("lamp"));
		filter->deselect();
		TEST_ASSERT(!KeyRoutingTestHelpers::realKeyClick(window, *filter, Qt::Key_A, Qt::ControlModifier));
		TEST_COMPARE(filter->selectedText(), QStringLiteral("lamp"));
		TEST_ASSERT(window.session().context().selection.empty());

		QSpinBox* spin = new QSpinBox(window.statusBar());
		spin->setRange(0, 9999);
		spin->setValue(1234);
		window.statusBar()->addWidget(spin);
		spin->show();
		QApplication::processEvents();
		TEST_ASSERT(!KeyRoutingTestHelpers::realKeyClick(window, *spin, Qt::Key_A, Qt::ControlModifier));
		TEST_COMPARE(spin->findChild<QLineEdit*>()->selectedText(), QStringLiteral("1234"));
		TEST_ASSERT(window.session().context().selection.empty());
		delete spin;
	}

	// While simulating, edit.selectAll is disabled (the operate tool operates parts and selects nothing; the edit
	// commands a selection is for are disabled too) and Ctrl+A changes nothing; stopping enables it again.
	TEST_FUNCTION(disabledWhileSimulating)
	{
		TEST_START;
		using namespace SelectAllTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		QAction* action = window.actionHub().action(QStringLiteral("edit.selectAll"));
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.start")).ok);
		QApplication::processEvents();
		TEST_ASSERT(!action->isEnabled());
		const std::vector<Id> before = window.session().context().selection;
		KeyRoutingTestHelpers::realKeyClick(window, window.sheetView(), Qt::Key_A, Qt::ControlModifier);
		TEST_ASSERT(window.session().context().selection == before);
		TEST_ASSERT(!window.actionHub().run(QStringLiteral("edit.selectAll")).ok);
		TEST_ASSERT(window.actionHub().run(QStringLiteral("sim.stop")).ok);
		QApplication::processEvents();
		TEST_ASSERT(action->isEnabled());
	}

	// The Home tab's Selection group: the button runs the command, its tooltip names the shortcut.
	TEST_FUNCTION(ribbonButton)
	{
		TEST_START;
		using namespace SelectAllTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(openLatch(window));
		QToolButton* button = UnitTest::Gui::find<QToolButton>("ribbon.edit.selectAll");
		TEST_ASSERT(button != nullptr);
		if (!button)
			return;
		TEST_ASSERT(button->toolTip().contains(QKeySequence(QKeySequence::SelectAll).toString(QKeySequence::NativeText)));
		TEST_ASSERT(!button->icon().isNull());
		TEST_ASSERT(ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.home")));
		TEST_ASSERT(button->isVisible());
		window.session().setSelection({});
		TEST_ASSERT(UnitTest::Gui::click(button));
		const Project& project = window.session().context().project;
		TEST_ASSERT(sortedSelection(window) == idsOf(*project.definition(project.root)->sheet(window.session().context().sheet)));
	}
};

TEST_INSTANTIATE(TST_selectAll);
