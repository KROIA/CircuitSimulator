// @file MainWindow.h
// @brief Main window of the window app (06-ui-layout, section 1). Empty skeleton in T-028.
#pragma once

#include "CircuitSimulator_base.h"
#include <QMainWindow>

namespace CircuitSimulator
{
	class CIRCUIT_SIMULATOR_API MainWindow : public QMainWindow
	{
		Q_OBJECT
	public:
		explicit MainWindow(QWidget* parent = nullptr);
	};
}
