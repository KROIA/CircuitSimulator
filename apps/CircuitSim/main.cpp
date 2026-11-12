// @file main.cpp
// @brief CircuitSim: the window app. Creates the application and the main window from the library; a project path
// given as the first argument is opened through the file workflow (save prompt, lock, errors in a message box).
#include "CircuitSimulator.h"
#include <QApplication>

int main(int argc, char* argv[])
{
	// The interface scale is an application setting, applied at the start: QT_SCALE_FACTOR must be set before the
	// GUI application exists. The settings folder depends on the application (the portable marker next to the exe),
	// so a core application exists just for reading it.
	if (!qEnvironmentVariableIsSet("QT_SCALE_FACTOR"))
	{
		int percent = 100;
		{
			QCoreApplication probe(argc, argv);
			const CircuitSimulator::AppSettingsStore settings(CircuitSimulator::AppSettingsStore::directory());
			percent = settings.uiScalePercent();
		}
		if (percent != 100)
			qputenv("QT_SCALE_FACTOR", QByteArray::number(percent / 100.0));
	}

	QApplication app(argc, argv);
	CircuitSimulator::initResources();

	CircuitSimulator::MainWindow window;
	window.restoreLayout();
	window.show();
	const QStringList arguments = QApplication::arguments();
	if (arguments.size() > 1)
		window.openProject(arguments.at(1));
	return app.exec();
}
