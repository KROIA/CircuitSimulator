// @file main.cpp
// @brief CoreTests: headless tests of the core library (model, file, simulation, commands, render).
#include "CircuitSimulator.h"
#include "tests.h"
#include <QGuiApplication>
#include <iostream>

int main(int argc, char* argv[])
{
	// The render tests paint into a QImage, which needs a QGuiApplication. The default platform
	// plugin (qwindows) is used on purpose: only it is deployed next to the exe, and forcing
	// "offscreen" aborts with "no Qt platform plugin could be initialized". No window is opened.
	QGuiApplication app(argc, argv);
	CircuitSimulator::initResources();
	CircuitSimulator::LibraryInfo::printInfo();

	std::cout << "Running " << UnitTest::Test::getTests().size() << " tests...\n";
	UnitTest::Test::TestResults results;
	UnitTest::Test::runAllTests(results);
	UnitTest::Test::printResults(results);

	return results.getSuccess() ? 0 : 1;
}
