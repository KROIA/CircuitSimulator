// @file RenumberDialog.h
// @brief The renumber dialog (T-117; C6, B9): device.renumber with scope, letter codes and start number, and a preview
// of the tags that change; Tools > Devices > Renumber.
#pragma once

#include "ui/ActionHub.h"
#include <QDialog>

class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;

namespace RibbonWidget
{
	class RibbonTab;
}

namespace CircuitSimulator
{
	// Renumbers the device tags of the current block (device.renumber, DeviceCommands.h): scope "dialog.renumber.scope"
	// (the current sheet, data "sheet", or the whole block, data "block"), letter codes "dialog.renumber.letters"
	// (empty: all; "Q, K"), start number "dialog.renumber.start" (0..999999, default 1). Every change of a field runs
	// device.renumber on a scratch copy of the context (project, block, sheet), so the preview "dialog.renumber.preview"
	// lists the tags that would change, one row "K3 → K1" each, in the command's order, and nothing in the session
	// changes. The message line "dialog.renumber.message" says "Nothing to renumber." or why the command refuses (a
	// bad letter code, a sheet that is no schematic). OK ("dialog.renumber.ok") is enabled while the preview lists a
	// change; it runs device.renumber through the hub (one undo step; a failure stays in the dialog and goes to the
	// Messages panel) and closes the dialog. Object name "dialog.renumber".
	class CIRCUIT_SIMULATOR_API RenumberDialog : public QDialog
	{
		Q_OBJECT
	public:
		RenumberDialog(ActionHub& hub, QWidget* parent = nullptr);

		// device.renumber's arguments from the fields.
		QVariantMap arguments() const;
		QListWidget& preview() { return *m_preview; }

		// Adds dialog.renumber (edit mode, while a project is open: opens the dialog window-modal over `window`; an open
		// one is closed first) to the hub's registry and a group "Devices" with its button "ribbon.dialog.renumber" to
		// the ribbon tab `tools`.
		static void install(ActionHub& hub, QWidget* window, RibbonWidget::RibbonTab* tools);

	public slots:
		void accept() override;

	private:
		void updatePreview();
		void showMessage(const QString& text);

		ActionHub& m_hub;
		QComboBox* m_scope = nullptr;
		QLineEdit* m_letters = nullptr;
		QSpinBox* m_start = nullptr;
		QListWidget* m_preview = nullptr;
		QLabel* m_message = nullptr;
		QDialogButtonBox* m_buttons = nullptr;
	};
}
