// @file AppSettingsStore.h
// @brief The application settings (06-ui-layout section 4, 07-open-checks section 1, A16): one AppSettings store per
// process in an explicit folder, with the groups the settings dialog edits, the window layout and the recent files.
#pragma once

#include "CircuitSimulator_base.h"
#include "render/WireStyles.h"
#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QKeySequence>
#include <QObject>
#include <QStringList>
#include <QUuid>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace AppSettings
{
	class ISetting;
	class SettingsGroup;
}

namespace CircuitSimulator
{
	// The application settings, through the user's AppSettings library.
	// - Folder (directory()): AppFolders::configDirectory(): next to the executable when a file named `portable` is
	//   there; otherwise the user config folder (QStandardPaths::AppConfigLocation). setDirectory() overrides it (tests
	//   use a temporary one).
	// - `settings.json`, groups in the order the settings dialog shows them:
	//   general       undoLimit (steps, 0 = unlimited), autosaveMinutes (0 = off; FileWorkflow's autosave timer),
	//                 dataFolder (the user's choice of the user data folder, T-147: empty = the default; passed to
	//                 AppFolders::setUserDataChoice, where it comes before the portable `Data` folder and the registry)
	//   appearance    theme (system | light | dark), uiScale (percent; QT_SCALE_FACTOR at the next start)
	//   wireStyles    the styles of typed logic wires (T-233, D-072), per signal type bit, int and real: <type>.colour
	//                 ("#rrggbb"; empty = the theme's colour of the type), <type>.width (pixels at 100 %, 0.5 to 6),
	//                 <type>.pattern (solid | dash | dot | dashDot); applied to the renderer at once (setWireStyles in
	//                 render/WireStyles.h) and announced by wireStylesChanged
	//   language      language (de | en; at the next start)
	//   navigation    the block navigation commands (T-094) view.up, view.down, view.back, view.forward: per command its
	//                 key (key = command id; the command's shortcut, kept here instead of in shortcuts), a second key
	//                 (<id>.secondKey) and a mouse button (<id>.mouseButton: back | forward | extra3 ... extra24 | empty)
	//   shortcuts     one key sequence per registry command (not the queries), key = command id
	//   partShortcuts one key sequence per part of the standard library, key = definition id without braces
	//   libraries     libraryFolders (the folders whose .csim files the component browser offers as libraries, T-083)
	//   scripts       no rows: the settings dialog shows the script settings there (T-206; ScriptHost's ScriptsWidget)
	//   updates       checkForUpdates (bool, default true: the update check at every start, T-223, T-237), repository
	//                 (the GitHub repository of the releases, "owner/name", default KROIA/CircuitSimulator; empty = the
	//                 default)
	//   updateState   lastCheck: the time of the last answered update check, ISO 8601 UTC (not shown in the dialog;
	//                 information only since T-237, no daily limit any more); reopenProject (T-238): the project file the
	//                 update's relaunch opens once (written just before the installer starts, cleared at the next start)
	//   scriptHost    userSettings: the ScriptHost user settings of the Scripts panel's engine (T-206; not shown)
	//   window        geometry and state of the main window (base64), the component browser's collapsed sections
	//                 (componentBrowserCollapsed, keys joined by ';'; not shown in the dialog)
	// - `recentFiles.json`: the recent files (not shown in the dialog), read again before each change, so windows of
	//   other instances do not lose each other's entries.
	// - `viewState.json`: the open sheet tabs per project id (04 section 9: view state is never in the project file),
	//   read again before each change like the recent files.
	// The files use stable keys (the AppSettings keys); the dialog shows translated names. The choices (theme, uiScale,
	// language) are AppSettings selections, which store their stable value; the mouse buttons are stored as their stable
	// value too (swapped in around each save and load). The settings dialog shows the groups of dialogGroups().
	// Shortcuts: the defaults come from the registry (ActionHub registers the commands) and from
	// PlaceTool::defaultPartShortcuts (PlaceTool registers the parts). Two entries clash when they have the same key
	// sequence and can be active in the same mode (edit or simulation; parts are edit mode): the dialog refuses to
	// save a clash (the group's validator), setShortcut refuses it too. A navigation command's second key counts as
	// one of its shortcuts, and two navigation commands with the same mouse button clash too. Every change is saved at
	// once and announced by a signal, so the actions follow live (a second key announces its command's shortcut).
	class CIRCUIT_SIMULATOR_API AppSettingsStore : public QObject
	{
		Q_OBJECT
	public:
		static constexpr int kDefaultUndoLimit = 200;
		static constexpr int kMaxUndoLimit = 100000;
		static constexpr int kDefaultAutosaveMinutes = 2;
		static constexpr int kMaxAutosaveMinutes = 1440;

		// A command whose shortcut is a setting. `modes`: CommandFlag::EditMode | SimulationMode (0 = both).
		struct Command
		{
			QString id;
			QString title;	// translated; the dialog shows "title (id)"
			QKeySequence defaultShortcut;
			unsigned modes = 0;
		};
		// A part whose shortcut is a setting (always edit mode).
		struct Part
		{
			QUuid id;
			QString name;	// in the UI language
			QKeySequence defaultShortcut;
		};

		// The store of this process, made and loaded on first use. Deleted with the application object.
		static AppSettingsStore& instance();
		static bool exists();

		// The folder of the files (see above). Changing it while the store exists resets every value to its default
		// and loads the files of the new folder.
		static QString directory();
		static void setDirectory(const QString& directory);

		explicit AppSettingsStore(const QString& directory);
		~AppSettingsStore() override;

		QString folder() const { return m_directory; }
		// Writes settings.json; false when it could not be written.
		bool save();
		// The groups the settings dialog shows, in its order: general to updates (not window, scriptHost, updateState
		// and the recent files).
		std::vector<AppSettings::SettingsGroup*> dialogGroups() const;

		int undoLimit() const;
		int autosaveMinutes() const;
		// The user's data folder choice (T-147); empty = the default (AppFolders). setDataFolder saves at once.
		QString dataFolder() const;
		void setDataFolder(const QString& folder);
		// True when `setting` is the data folder setting (the settings dialog adds its Browse button).
		bool isDataFolderSetting(const QObject* setting) const;
		// system | light | dark
		QString theme() const;
		void setTheme(const QString& theme);
		// 100, 125, 150, 175 or 200
		int uiScalePercent() const;
		// de | en
		QString language() const;
		// The styles of typed logic wires (T-233): an invalid colour = the theme's. A colour text that is not "#rrggbb" reads
		// as the theme's, a width is limited to WireStyle::kMinWidth .. kMaxWidth, an unknown pattern reads as the
		// default's. setWireStyles saves at once.
		WireStyles wireStyles() const;
		void setWireStyles(const WireStyles& styles);
		// True when `setting` is the colour of a wire style (the settings dialog adds its colour button); its signal
		// type (bit, int, real) in `type`.
		bool isWireColourSetting(const QObject* setting, QString* type = nullptr) const;
		// "#rrggbb" (any case): a colour the settings take.
		static bool isColourText(const QString& text);

		// The library folders (T-083), as entered; empty entries left out. setLibraryFolders saves at once.
		QStringList libraryFolders() const;
		void setLibraryFolders(const QStringList& folders);

		// Adds the commands that have no setting yet (and loads their saved values).
		void addCommands(const std::vector<Command>& commands);
		bool hasCommand(const QString& id) const;
		// The command's key sequence; empty for an unknown id.
		QKeySequence shortcut(const QString& id) const;
		// Refused (false, `clash` names the other entry) when another entry has it in an overlapping mode.
		bool setShortcut(const QString& id, const QKeySequence& sequence, QString* clash = nullptr);
		void resetShortcut(const QString& id);
		// Every command and part shortcut back to its default.
		void resetAllShortcuts();

		void addParts(const std::vector<Part>& parts);
		QKeySequence partShortcut(const QUuid& id) const;
		bool setPartShortcut(const QUuid& id, const QKeySequence& sequence, QString* clash = nullptr);

		// The navigation commands (T-094) in the order the group shows them: view.up, view.down, view.back,
		// view.forward. Their defaults: Alt+Up and PageUp; PageDown; Alt+Left and the Back button; Alt+Right and the
		// Forward button.
		static const QStringList& navigationCommands();
		// The command's key sequences: its shortcut and, for a navigation command, its second key (empty ones left out).
		QList<QKeySequence> shortcuts(const QString& id) const;
		// The mouse button of a navigation command; Qt::NoButton when it has none or `id` is no navigation command.
		Qt::MouseButton mouseButton(const QString& id) const;
		// The navigation command bound to `button`; empty when none is.
		QString commandForMouseButton(Qt::MouseButton button) const;
		// The navigation command whose mouse-button setting `setting` is (the settings dialog turns its field into a
		// capture field); empty for any other setting.
		QString mouseButtonCommand(const QObject* setting) const;
		// The buttons a navigation command can have are the extra buttons: Qt::BackButton (XButton1), Qt::ForwardButton
		// (XButton2) and Qt::ExtraButton3 to 24. Their readable name ("Back button", "Extra button 3"); empty for others.
		static QString mouseButtonName(Qt::MouseButton button);

		// The first clash of the current shortcut values (and navigation mouse buttons); empty when none. A reserved
		// key (isReservedShortcut) is a clash too.
		QString findClash() const;
		// The keys of keyboard navigation (T-056), plain or with Shift: the arrows (the sheet view's keyboard cursor),
		// Esc, Tab; and Enter, also with Ctrl (a click at the keyboard cursor). No command or part may have them.
		static bool isReservedShortcut(const QKeySequence& sequence);

		// QMainWindow::saveGeometry / saveState; empty while none was saved.
		QByteArray windowGeometry() const;
		QByteArray windowState() const;
		void setWindowLayout(const QByteArray& geometry, const QByteArray& state);
		// The collapsed sections of the component browser (ComponentBrowser::collapsedSections, T-127), saved with the
		// window layout.
		QStringList componentBrowserCollapsed() const;
		void setComponentBrowserCollapsed(const QStringList& sections);
		// The ScriptHost user settings (T-206): ScriptEngine::userSettings of the Scripts panel's engine, {} when none were
		// saved. setScriptSettings saves at once (nothing when equal).
		QJsonObject scriptSettings() const;
		void setScriptSettings(const QJsonObject& settings);
		// The translated name of the group "scripts", the settings dialog's page of the script settings.
		static QString scriptsGroupName();

		// The update check (T-223). setUpdateCheckEnabled, setUpdateRepository and setUpdateLastCheck save at once.
		bool updateCheckEnabled() const;
		void setUpdateCheckEnabled(bool enabled);
		// "owner/name"; the default when the setting is empty or no repository.
		QString updateRepository() const;
		void setUpdateRepository(const QString& repository);
		// Invalid when there was no check yet.
		QDateTime updateLastCheck() const;
		void setUpdateLastCheck(const QDateTime& when);
		// T-238: the project file the app opens at its next start after an update (UpdateNotice); empty = none. The
		// setter saves at once and returns false when settings.json could not be written.
		QString updateReopenProject() const;
		bool setUpdateReopenProject(const QString& file);
		// True when `setting` is the update check checkbox or the repository (the settings dialog adds "Check now").
		bool isUpdateCheckSetting(const QObject* setting) const;
		bool isUpdateRepositorySetting(const QObject* setting) const;

		QStringList recentFiles();
		void setRecentFiles(const QStringList& files);

		// The sheet tabs a project had open (T-065): (block, sheet) in tab order and the index of the current one.
		struct OpenTabs
		{
			std::vector<std::pair<QUuid, std::uint32_t>> tabs;
			int current = 0;
		};
		// Empty when none were saved for `project`.
		OpenTabs openTabs(const QUuid& project) const;
		// Replaces the entry of `project` (a null id is not stored); false when the file could not be written.
		bool setOpenTabs(const QUuid& project, const OpenTabs& tabs);

	signals:
		void shortcutChanged(const QString& id, const QKeySequence& sequence);
		void partShortcutChanged(const QUuid& id, const QKeySequence& sequence);
		void undoLimitChanged(int limit);
		void autosaveMinutesChanged(int minutes);
		// system | light | dark; AppTheme applies it.
		void themeChanged(const QString& theme);
		// The wire styles changed (T-233); the renderer's (currentWireStyles()) are set already.
		void wireStylesChanged();
		void libraryFoldersChanged(const QStringList& folders);
		void dataFolderChanged(const QString& folder);
		void updateCheckChanged(bool enabled);
		void updateRepositoryChanged(const QString& repository);

	private slots:
		void onSettingChanged();

	private:
		struct Impl;
		void addNavigation();
		void load();
		// A settings file of 0.3.0 (I-013) has no group "navigation" and keeps the keys of view.up, view.back and
		// view.forward in "shortcuts": custom ones go to the navigation keys. The file gets the group with the next save.
		void migrateNavigation();
		// A saved part key that a command's key equals in edit mode can only come from a changed default (setShortcut and
		// the dialog refuse a clash), e.g. M of the motor before it became edit.moveSelection (T-137): the part gets its
		// default back, unless that clashes too. The file follows with the next save.
		void resetClashingPartKeys();
		void emitAll();
		// Sets the renderer's wire styles from the settings and emits wireStylesChanged.
		void applyWireStyles();
		// Calls `changed` when the setting's value changes, except while loading, saving or switching.
		void watch(AppSettings::ISetting* setting, std::function<void()> changed);
		std::unique_ptr<Impl> m;
		std::map<QObject*, std::function<void()>> m_watched;
		QString m_directory;
		bool m_busy = false;	// while loading, saving or switching: no per-setting signals
	};
}
