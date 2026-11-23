// @file AboutDialog.h
// @brief About window (06-ui-layout, section 4): name, version and build from the template's info widget, plus the
// licences of the program (MIT, full text viewable; T-169), the bundled font and the libraries.
#pragma once

#include "CircuitSimulator_base.h"
#include <QDialog>

namespace CircuitSimulator
{
	// Object names: "dialog.about", the licence list "dialog.about.licences", the button that shows or hides the MIT
	// licence of Circuit Simulator "dialog.about.showLicence", its text "dialog.about.licenceText" (hidden at first),
	// the close button "dialog.about.ok".
	class CIRCUIT_SIMULATOR_API AboutDialog : public QDialog
	{
		Q_OBJECT
	public:
		explicit AboutDialog(QWidget* parent = nullptr);

		// The MIT licence of Circuit Simulator: the repository's LICENSE, built in as the resource ":/LICENSE".
		static QString licenceText();
	};
}
