// @file ExampleHelpers.h
// @brief GuiTests helpers of File > Open Example (T-146): the stable way for suites to open an example the way a user
// does, without showing the drop-down menu (no popup is left open).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest_Gui.h"
#include "tests/ParityHelpers.h"
#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QToolButton>

namespace ExampleTestHelpers
{
	using namespace CircuitSimulator;

	// The Open Example menu filled as when it is about to show (it lists the data folder's examples, else the built-in
	// ones); nullptr when the action has no menu.
	inline QMenu* filledExampleMenu(MainWindow& window)
	{
		QMenu* menu = window.files().exampleMenu();
		if (!menu)
			return nullptr;
		emit menu->aboutToShow();
		return menu;
	}

	// The menu entry that opens `path` (its data); nullptr when none.
	inline QAction* exampleEntry(MainWindow& window, const QString& path)
	{
		QMenu* menu = filledExampleMenu(window);
		if (!menu)
			return nullptr;
		for (QAction* action : menu->actions())
			if (action->data().toString() == path)
				return action;
		return nullptr;
	}

	// File > Open Example > the entry of `path`: the File tab is selected, the ribbon button must be visible and
	// enabled, then the entry is triggered. True when a project with a root is open afterwards.
	inline bool openExamplePath(MainWindow& window, const QString& path)
	{
		if (!ParityTestHelpers::selectRibbonTab(QStringLiteral("ribbon.tab.file")))
			return false;
		QToolButton* button = UnitTest::Gui::find<QToolButton>(QStringLiteral("ribbon.file.openExample"));
		if (!button || !button->isVisible() || !button->isEnabled())
			return false;
		QAction* entry = exampleEntry(window, path);
		if (!entry || !entry->isEnabled())
			return false;
		entry->trigger();
		QApplication::processEvents();
		return !window.session().context().project.root.isNull();
	}

	// A built-in example by its resource name ("latch", "stardelta", "stardelta-doc", "nested", "protection",
	// "measurement", "timing"). GuiTests/main.cpp points the data folder at an empty temporary folder, so the menu
	// lists the built-in examples.
	inline bool openExample(MainWindow& window, const QString& name)
	{
		return openExamplePath(window, QStringLiteral(":/examples/%1.csim").arg(name));
	}

	// Switches on the motor protection switch Q0 of the star-delta example (T-195) in a running simulation, as a click
	// does (a rising switchManual); protective devices start switched off, and Q0's aux contact feeds the control circuit.
	inline bool switchOnQ0(ProjectSession& session)
	{
		bool ok = session.run(QStringLiteral("sim.input"), { { "target", "Q0.switchManual" }, { "value", true } }).ok;
		ok = session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok && ok;
		ok = session.run(QStringLiteral("sim.input"), { { "target", "Q0.switchManual" }, { "value", false } }).ok && ok;
		ok = session.run(QStringLiteral("sim.advance"), { { "seconds", 0.01 } }).ok && ok;
		return ok && session.run(QStringLiteral("query.signal"), { { "signal", "Q0.closed" } }).data.toBool();
	}
}
