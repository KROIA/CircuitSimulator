// @file MainWindow.cpp
// @brief MainWindow: object name and title.
#include "ui/MainWindow.h"

namespace CircuitSimulator
{
	MainWindow::MainWindow(QWidget* parent)
		: QMainWindow(parent)
	{
		setObjectName("mainWindow");
		setWindowTitle(tr("Circuit Simulator"));
	}
}
