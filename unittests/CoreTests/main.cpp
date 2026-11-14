// @file main.cpp
// @brief CoreTests: headless tests of the core library (model, file, simulation, commands, render).
#include "CircuitSimulator.h"
#include "tests.h"
#include "../RunTests.h"
#include <QGuiApplication>

int main(int argc, char* argv[])
{
	// The render tests paint into a QImage, which needs a QGuiApplication. The default platform
	// plugin (qwindows) is used on purpose: only it is deployed next to the exe, and forcing
	// "offscreen" aborts with "no Qt platform plugin could be initialized". No window is opened.
	QGuiApplication app(argc, argv);
	CircuitSimulator::initResources();
	CircuitSimulator::LibraryInfo::printInfo();

	return TestRunner::run(app.arguments().mid(1));	// optional: test classes to run, e.g. TST_file
}
