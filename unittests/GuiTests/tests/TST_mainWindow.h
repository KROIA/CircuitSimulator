// @file TST_mainWindow.h
// @brief The main window opens and is found by its object name.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"

class TST_mainWindow : public UnitTest::Test
{
	TEST_CLASS(TST_mainWindow)
public:
	TST_mainWindow()
		: Test("TST_mainWindow")
	{
		ADD_TEST(TST_mainWindow::opens);
	}

private:
	TEST_FUNCTION(opens)
	{
		TEST_START;

		CircuitSimulator::MainWindow window;
		TEST_ASSERT(UnitTest::Gui::showAndWait(&window));
		TEST_ASSERT(UnitTest::Gui::find<QMainWindow>("mainWindow") == &window);
	}
};

TEST_INSTANTIATE(TST_mainWindow);
