// @file AboutDialog.h
// @brief About window (06-ui-layout, section 4): name, version and build from the template's info widget, plus the
// licences of the program, the bundled font and the libraries.
#pragma once

#include "CircuitSimulator_base.h"
#include <QDialog>

namespace CircuitSimulator
{
	// Object names: "dialog.about", the licence text "dialog.about.licences", the close button "dialog.about.ok".
	class CIRCUIT_SIMULATOR_API AboutDialog : public QDialog
	{
		Q_OBJECT
	public:
		explicit AboutDialog(QWidget* parent = nullptr);
	};
}
