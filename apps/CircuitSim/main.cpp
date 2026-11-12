// @file main.cpp
// @brief CircuitSim: the window app. Creates the application and the main window from the library; a project path
// given as the first argument is opened through the file workflow (save prompt, lock, errors in a message box).
#include "CircuitSimulator.h"
#include <QApplication>

int main(int argc, char* argv[])
{
	QApplication app(argc, argv);
	CircuitSimulator::initResources();

	CircuitSimulator::MainWindow window;
	window.show();
	const QStringList arguments = QApplication::arguments();
	if (arguments.size() > 1)
		window.openProject(arguments.at(1));
	return app.exec();
}
