// @file SettingsDialogs.h
// @brief The application settings dialog (the AppSettings editor on AppSettingsStore) and the project settings dialog
// (06-ui-layout section 4, A16) with its ERC page, and the project properties dialog (T-114).
#pragma once

#include "CircuitSimulator_base.h"
#include "commands/ProjectSession.h"
#include "model/Project.h"
#include <QDialog>
#include <QPointer>
#include <QVariantMap>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QTableWidget;

namespace AppSettings::UI
{
	class UI_AppSettingsEditor;
}

namespace ScriptHost
{
	class ScriptEngine;
	class ScriptsWidget;
}

namespace CircuitSimulator
{
	class UpdateNotice;

	// The AppSettings editor in a modal dialog "settingsDialog" (editor "settingsDialog.editor"): the groups of
	// AppSettingsStore::dialogGroups(). Save validates (a shortcut clash shows a message box and nothing is saved), applies
	// and writes settings.json, then closes the dialog; Cancel closes it. The library's buttons are "save_pushButton",
	// "cancel_pushButton" and "resetGroup_pushButton" (reset all of the shown group); each row has its own reset.
	// Group Navigation (T-094): the mouse-button field of view.up, view.down, view.back and view.forward is a capture
	// field "settings.mouseButton.<command id>": click into it and press a mouse button other than the left, right and
	// middle one; it shows the button's readable name ("Back button"). Its clear button or Delete / Backspace empties
	// it; other keys and pasting do nothing.
	// Group General (T-147): the data folder field "settings.dataFolder" (empty = the default, shown as its placeholder;
	// AppFolders::userDataDirectory) with a Browse button "settings.dataFolder.browse".
	// Group Updates (T-223): the checkbox "settings.updates.enabled" (check at every start, T-237), the repository field
	// "settings.updates.repository", and on the checkbox's row the button "settings.updates.checkNow" with the result
	// label "settings.updates.status" (checking, up to date, version X available, the check failed). Check now runs
	// UpdateNotice::checkNow with the repository in the field, whether the checkbox is on or not, and needs
	// setUpdates(); without it the button is not there.
	// Group Wire styles (T-233): per signal type <type> (bit, int, real) the colour field
	// "settings.wireStyles.<type>.colour" ("#rrggbb"; empty = the theme's colour, shown as the placeholder) with the colour
	// button "settings.wireStyles.<type>.colourButton" next to it: it shows the colour in effect (the field's, else the
	// theme's) and opens a colour dialog that writes the chosen colour into the field.
	// Key rows (T-153): the rows with a key field (Navigation, Shortcuts, Part shortcuts) and the mouse-button rows form
	// a grid: the labels share one left-aligned column as wide as the widest of these labels, every key field is
	// keyFieldWidth() wide (the mouse-button fields mouseFieldWidth()), followed by its clear and reset buttons; spare
	// width goes to the right end of the row, so the columns stay put when the dialog is resized. A key field shows its
	// whole key combination as tooltip. A reset row keeps its width.
	class CIRCUIT_SIMULATOR_API SettingsDialog : public QDialog
	{
		Q_OBJECT
	public:
		// The sample a key field is wide enough for: about seven characters of a typical key combination.
		static constexpr const char* kKeyFieldSample = "Ctrl+Sh";

		// With `scripting` (T-206) the dialog has a Scripts page: the root group "Scripts" (AppSettingsStore::
		// scriptsGroupName) shows ScriptHost's ScriptsWidget ("settings.scripts") instead of the rows: may scripts run,
		// which methods they may call (pending until Save), the runs of this session. Save applies it and stores the
		// engine's user settings (AppSettingsStore::setScriptSettings); Cancel drops it.
		explicit SettingsDialog(QWidget* parent = nullptr, ScriptHost::ScriptEngine* scripting = nullptr);

		AppSettings::UI::UI_AppSettingsEditor& editor() const { return *m_editor; }
		// The update check of the window (T-223): the Updates group gets its Check now button.
		void setUpdates(UpdateNotice* updates) { m_updates = updates; }
		// The width of a key field: kKeyFieldSample in `field`'s font, plus the line edit's frame and margins.
		static int keyFieldWidth(const QWidget& field);
		// The width of a mouse-button capture field: the longest readable button name plus frame and clear button.
		static int mouseFieldWidth(const QWidget& field);

	protected:
		// The rows of the editor (capture, data folder, update and key fields). The dialog closes on the editor's saved()
		// and cancelled() signals.
		bool eventFilter(QObject* watched, QEvent* event) override;

	private:
		// A row of the editor: the input field of a navigation mouse button becomes a capture field, also when a
		// reset replaces it.
		void watchRow(QObject* row);
		void makeCaptureField(QObject* field, const QString& command);
		// The data folder row (T-147): a Browse button; the field's placeholder is the default folder.
		void makeDataFolderRow(QWidget* row);
		void makeDataFolderField(QObject* field);
		// The Updates rows (T-223): object names, and Check now with its result label on the checkbox row.
		void makeUpdateRow(QWidget* row, bool checkbox);
		void nameUpdateField(QWidget* input);
		// The wire colour rows (T-233): the colour button next to the field; the field's name, placeholder and the
		// button's swatch, also after a reset replaced the field.
		void makeColourRow(QWidget* row, const QString& type);
		void nameColourField(QWidget* input);
		bool captureEvent(QObject* field, QEvent* event);
		// Key rows (T-153): the row joins the grid (label column, fixed field width, spare width at the end).
		void makeKeyRow(QWidget* row, QWidget* input);
		// The key field (or capture field) inside `input` gets its fixed width, also after a reset replaced it.
		void sizeKeyField(QWidget* input);
		// The Scripts page (T-206): the widget in the editor's settings column, shown for the Scripts group.
		void addScriptsPage();
		void showScriptsPage(bool shown);

		AppSettings::UI::UI_AppSettingsEditor* m_editor = nullptr;
		ScriptHost::ScriptEngine* m_scripting = nullptr;
		ScriptHost::ScriptsWidget* m_scripts = nullptr;
		UpdateNotice* m_updates = nullptr;
		QPointer<QWidget> m_repositoryRow;	// T-223: the field Check now reads
		QWidget* m_rows = nullptr;	// the editor's scroll area content: the rows of the shown group
		std::vector<QPointer<QLabel>> m_keyLabels;	// the labels of the key rows: one column
		int m_keyLabelWidth = 0;
	};

	// The project settings (A16) in a modal dialog "projectSettingsDialog", two tabs in "projectSettings.tabs":
	//   General: symbol standard "projectSettings.symbolStandard" (the standards the project's symbols have), grid
	//     "projectSettings.gridMm", simulation step "projectSettings.simulationStepMs", tag scheme (T-102, D-045 Q1):
	//     prefix sign "projectSettings.tagPrefixSign" and aspects "projectSettings.tagAspects" (item data auto, always,
	//     never), default sheet format of new sheets "projectSettings.defaultSheetFormat" (item data the format, D-046).
	//   ERC (T-114): table "projectSettings.erc", one row per ERC code (ercChecks()) with its name, code and a severity
	//     combo "projectSettings.severity.<code>" (item data "" = the code's own severity, shown as "Default
	//     (warning)", else off, info, warning, error; settings.erc, T-108). Overrides of codes not listed are kept.
	// OK and Cancel in "projectSettings.buttons". changes() gives the arguments of project.setSettings for the changed
	// values.
	class CIRCUIT_SIMULATOR_API ProjectSettingsDialog : public QDialog
	{
		Q_OBJECT
	public:
		// One ERC check of the ERC page: its code and its own severity (Compile.h).
		struct ErcCheck
		{
			const char* code;
			const char* name;	// translated in the context CircuitSimulator::ProjectSettingsDialog
			ErcSeverity severity;
		};

		ProjectSettingsDialog(const Project& project, QWidget* parent = nullptr);

		// The changed values only; empty when nothing changed.
		QVariantMap changes() const;

		// Every ERC code compile and the parameter check report, in the order of the ERC page.
		static const std::vector<ErcCheck>& ercChecks();
		// The translated name of an ERC severity ("Off", "Info", "Warning", "Error").
		static QString severityName(ErcSeverity severity);
		// Fills `combo` with none and A0..A4 portrait / landscape (item data the format text, isSheetFormat()) and
		// selects `current`; a text that is no format is added as it is.
		static void fillSheetFormats(QComboBox* combo, const QString& current);
		// The translated name of a sheet format: "None (no paper)", "A3 landscape", ...
		static QString sheetFormatName(const QString& format);

	private:
		ProjectSettings m_settings;
		QComboBox* m_standard = nullptr;
		QDoubleSpinBox* m_grid = nullptr;
		QDoubleSpinBox* m_step = nullptr;
		QCheckBox* m_prefix = nullptr;
		QComboBox* m_aspects = nullptr;
		QComboBox* m_sheetFormat = nullptr;
		std::vector<std::pair<QString, QComboBox*>> m_severities;	// code -> its combo on the ERC page
		double m_shownGrid = 0;
		double m_shownStep = 0;
	};

	// The project properties (T-114; H2, D-045 Q3, 06 section 4), implemented in ProjectPropertiesDialog.cpp.
	// A line per title-block property (titleBlockProperties(), captions as in the title block), the date of the last
	// save (read-only), and a table of the custom fields (key, text) with Add and Remove. OK runs project.setProperties
	// through `apply` with the changed properties only (`fields` whole when a field changed; rows with an empty key and
	// text are left out); nothing changed accepts without a command. A refusal shows its first diagnostic
	// (MessagesPanel::messageText) in the error label and keeps the dialog open; on success it is accepted.
	// Object names: "dialog.projectProperties", "projectProperties.<key>" (QLineEdit per property key),
	// "projectProperties.date" (QLabel), "projectProperties.fields" (QTableWidget, columns key and text),
	// "projectProperties.fields.add", "projectProperties.fields.remove", "projectProperties.error",
	// "projectProperties.buttons".
	// T-218: the title block layout ("projectProperties.titleBlock", QComboBox with the data none, compact, iso), the
	// header strip ("projectProperties.headerStrip", QCheckBox; compact only), the revision table of the compact layout
	// ("projectProperties.revisions", QTableWidget of 3 rows, columns index, date, name) and the logo
	// ("projectProperties.logo" QLabel preview, "projectProperties.logo.choose" opens a file dialog,
	// "projectProperties.logo.remove"); they go to project.setProperties as titleBlock, headerStrip, revisions (all 3
	// rows) and logo (the chosen file; empty removes it).
	class CIRCUIT_SIMULATOR_API ProjectPropertiesDialog : public QDialog
	{
		Q_OBJECT
	public:
		using Apply = std::function<CommandResult(const QVariantMap& arguments)>;

		ProjectPropertiesDialog(const ProjectProperties& properties, Apply apply, QWidget* parent = nullptr);

		QTableWidget& fields() const { return *m_fields; }
		// The arguments of project.setProperties for the changed values; empty when nothing changed. `error` is set
		// (and the result empty) when two custom fields have the same key or one has text without a key.
		QVariantMap changes(QString* error = nullptr) const;

		// The project properties of the title block in the order of the form: argument key of project.setProperties
		// and its caption, a source text of the context CircuitSimulator::SheetRenderer (the title block's captions).
		static const std::vector<std::pair<const char*, const char*>>& titleBlockProperties();
		// The translated caption of a titleBlockProperties() entry (or another SheetRenderer caption).
		static QString caption(const char* source);
		// The value of a titleBlockProperties() key in `properties`; empty for another key.
		static QString propertyText(const ProjectProperties& properties, const QString& key);

		// Fills `combo` with the title block layouts (T-218), data the file names none, compact, iso, and selects
		// `current`.
		static void fillTitleBlockStyles(QComboBox* combo, TitleBlockStyle current);
		// The translated name of a layout: "None", "Compact (strips)", "ISO 7200 (block)".
		static QString titleBlockStyleCaption(TitleBlockStyle style);

		// Registers dialog.projectProperties (edit mode, enabled with a project): opens this dialog modeless over
		// `window`; OK runs project.setProperties through `session`. An open one is closed first.
		static void addCommand(ProjectSession& session, QWidget* window);

		// The logo file to take on OK (test hook for the file dialog); empty removes the logo.
		void setLogoFile(const QString& file);

	public slots:
		void accept() override;

	private:
		void addField(const QString& key, const QString& text);
		void showLogo();

		ProjectProperties m_properties;
		Apply m_apply;
		std::vector<std::pair<QString, QLineEdit*>> m_lines;	// argument key -> its line edit
		QTableWidget* m_fields = nullptr;
		QComboBox* m_titleBlock = nullptr;
		QCheckBox* m_headerStrip = nullptr;
		QTableWidget* m_revisions = nullptr;
		QLabel* m_logo = nullptr;
		std::optional<QString> m_logoFile;	// set: the logo changes to this file (empty: removed)
		QLabel* m_error = nullptr;
	};
}
