// @file main.cpp
// @brief GuiTests: UnitTest::Gui tests of the window app (06-ui-layout, section 5).
#include "CircuitSimulator.h"
#include "tests.h"
#include <QApplication>
#include <QTemporaryDir>
#include <iostream>

int main(int argc, char* argv[])
{
	QApplication app(argc, argv);
	CircuitSimulator::initResources();
	CircuitSimulator::LibraryInfo::printInfo();
	// Opened files go to the recent files: keep them out of the user's settings.
	QTemporaryDir settings;
	CircuitSimulator::FileWorkflow::setSettingsDirectory(settings.path());

	std::cout << "Running " << UnitTest::Test::getTests().size() << " tests...\n";
	UnitTest::Test::TestResults results;
	UnitTest::Test::runAllTests(results);
	UnitTest::Test::printResults(results);

	return results.getSuccess() ? 0 : 1;
}
