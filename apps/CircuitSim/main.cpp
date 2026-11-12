// @file main.cpp
// @brief CircuitSim: the window app. Creates the application and the main window from the library.
#include "CircuitSimulator.h"
#include <QApplication>

int main(int argc, char* argv[])
{
	QApplication app(argc, argv);
	CircuitSimulator::initResources();

	CircuitSimulator::MainWindow window;
	window.show();
	return app.exec();
}
