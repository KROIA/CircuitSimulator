// @file SettingsDialogs.h
// @brief The application settings dialog (the AppSettings editor on AppSettingsStore) and the project settings dialog
// (06-ui-layout section 4, A16).
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Project.h"
#include <QDialog>
#include <QVariantMap>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;

namespace AppSettings::UI
{
	class UI_AppSettingsEditor;
}

namespace CircuitSimulator
{
	// The AppSettings editor in a modal dialog "settingsDialog" (editor "settingsDialog.editor"): the groups of
	// AppSettingsStore. Save validates (a shortcut clash shows a message box and nothing is saved), applies and writes
	// the values, then closes the dialog; Cancel closes it. The library's buttons are "save_pushButton",
	// "cancel_pushButton" and "resetGroup_pushButton" (reset all of the shown group); each row has its own reset.
	// Group Navigation (T-094): the mouse-button field of view.up, view.down, view.back and view.forward is a capture
	// field "settings.mouseButton.<command id>": click into it and press a mouse button other than the left, right and
	// middle one; it shows the button's readable name ("Back button"). Its clear button or Delete / Backspace empties
	// it; other keys and pasting do nothing.
	class CIRCUIT_SIMULATOR_API SettingsDialog : public QDialog
	{
		Q_OBJECT
	public:
		explicit SettingsDialog(QWidget* parent = nullptr);

		AppSettings::UI::UI_AppSettingsEditor& editor() const { return *m_editor; }

	protected:
		// The editor hides itself after Save or Cancel: the dialog closes with it.
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		// A row of the editor: the input field of a navigation mouse button becomes a capture field, also when a
		// reset replaces it.
		void watchRow(QObject* row);
		void makeCaptureField(QObject* field, const QString& command);
		bool captureEvent(QObject* field, QEvent* event);

		AppSettings::UI::UI_AppSettingsEditor* m_editor = nullptr;
		QWidget* m_rows = nullptr;	// the editor's scroll area content: the rows of the shown group
	};

	// The project settings (A16) in a modal dialog "projectSettingsDialog": symbol standard
	// "projectSettings.symbolStandard" (the standards the project's symbols have), grid "projectSettings.gridMm",
	// simulation step "projectSettings.simulationStepMs", prefix sign "projectSettings.tagPrefixSign"; OK and Cancel
	// in "projectSettings.buttons". changes() gives the arguments of project.setSettings for the changed values.
	class CIRCUIT_SIMULATOR_API ProjectSettingsDialog : public QDialog
	{
		Q_OBJECT
	public:
		ProjectSettingsDialog(const Project& project, QWidget* parent = nullptr);

		// The changed values only; empty when nothing changed.
		QVariantMap changes() const;

	private:
		ProjectSettings m_settings;
		QComboBox* m_standard = nullptr;
		QDoubleSpinBox* m_grid = nullptr;
		QDoubleSpinBox* m_step = nullptr;
		QCheckBox* m_prefix = nullptr;
		double m_shownGrid = 0;
		double m_shownStep = 0;
	};
}
