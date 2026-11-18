// @file SheetFormatBox.h
// @brief The sheet format dropdown of the Insert tab's group Sheet (T-128): shows and sets the current sheet's format.
#pragma once

#include "ui/ActionHub.h"
#include <QWidget>

class QComboBox;

namespace CircuitSimulator
{
	// A caption and the combo box "ribbon.sheet.format" (ProjectSettingsDialog::fillSheetFormats: none, A4..A0 landscape
	// and portrait; item data the format). It shows the format of the session's current sheet (context block and
	// sheet) and follows it: edits, undo and redo, another location, another tab (refresh()), the mode. Choosing a
	// format runs sheet.setFormat {sheet, format} (one undo step); a refusal shows the sheet's format again. Disabled
	// while sheet.setFormat is (no project, simulation) and on a sheet that is no schematic.
	class CIRCUIT_SIMULATOR_API SheetFormatBox : public QWidget
	{
		Q_OBJECT
	public:
		SheetFormatBox(ActionHub& hub, QWidget* parent = nullptr);

		QComboBox& combo() { return *m_combo; }
		// Shows the current sheet's format again.
		void refresh();

	private:
		ActionHub& m_hub;
		QComboBox* m_combo = nullptr;
	};
}
