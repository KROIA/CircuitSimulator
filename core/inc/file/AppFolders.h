// @file AppFolders.h
// @brief AppFolders: where the application keeps its own files (settings, autosaves, logs, crash dumps), in the
// portable folder or per user (I8; T-057), and the user data folder of projects and examples (T-147, D-057).
#pragma once

#include "CircuitSimulator_base.h"
#include <QString>

namespace CircuitSimulator
{
	// The folders of the application's own files.
	// - Portable mode: a file named `portable` is next to the executable (the portable folder ships one). Then every
	//   file the application writes stays in the executable's folder: the settings files directly in it, the
	//   autosaves, logs and crash dumps in the subfolders `autosave`, `logs` and `crashes`.
	// - Otherwise the user folders: settings in QStandardPaths::AppConfigLocation, the rest in AppDataLocation.
	// Needs the application object (the executable's folder, the names in the standard paths); without one, the
	// user folders are returned.
	//
	// The user data folder (T-147, D-057) holds the user's projects and `Examples` (the Open Example menu). It is the
	// start folder of the project and export file dialogs while no file is open. userDataDirectory() takes the first
	// of these that is set (and can be created):
	//   1. the user's choice in Settings (setUserDataChoice; AppSettingsStore passes its value `general/dataFolder`);
	//   2. portable mode: `<executable folder>/Data`;
	//   3. the registry value `DataFolder` (a string) of registryKey(), HKCU\Software\CircuitSimulator, written by
	//      the installer (Windows only);
	//   4. `<Documents>/CircuitSimulator`.
	// The folder is created when it is missing. Changing the choice does not move any file.
	//
	// The examples (T-168, D-059): projects stay per user. At start the app calls provideExamples(): when the user's
	// `<data folder>/Examples` does not exist yet (a user's first start, or a new data folder), it is created and the
	// example projects are copied into it from the shared templates an all-users install puts in
	// `%ProgramData%/CircuitSimulator/Examples`, else from the built-in examples (:/examples). An existing Examples
	// folder is left alone (an example the user deleted does not come back); existing files are never overwritten.
	// Portable mode ships `Data/Examples` and is not touched.
	class CIRCUIT_SIMULATOR_API AppFolders
	{
	public:
		AppFolders() = delete;

		// Name of the marker file next to the executable that makes the application portable.
		static QString portableMarker() { return QStringLiteral("portable"); }
		static bool isPortable();

		// The folder of the settings files.
		static QString configDirectory();
		// The folder that holds the `autosave`, `logs` and `crashes` subfolders.
		static QString dataDirectory();

		// The sources of the user data folder, in the order they are taken; empty ones are skipped.
		struct UserDataSources
		{
			QString choice;		// the user's choice in Settings
			QString portable;	// `<executable folder>/Data` in portable mode, else empty
			QString registry;	// the installer's registry value
			QString documents;	// `<Documents>/CircuitSimulator`
		};
		// The sources as they are now (the registry is read; nothing is created).
		static UserDataSources userDataSources();
		// The first non-empty source, cleaned; empty when all are empty.
		static QString resolveUserDataDirectory(const UserDataSources& sources);
		// The user data folder (see above), created when missing. A source whose folder cannot be created is skipped.
		static QString userDataDirectory();
		// The folder the data folder is without the user's choice (Settings shows it as the default); not created.
		static QString defaultUserDataDirectory();
		// `<user data folder>/Examples`; not created.
		static QString examplesDirectory();
		// The shared example templates of an all-users install: `%ProgramData%/CircuitSimulator/Examples` (Windows;
		// empty elsewhere or without ProgramData). Not created.
		static QString sharedExamplesDirectory();
		// Tests: uses `folder` instead of the ProgramData folder (it need not exist); empty restores it.
		static void setSharedExamplesOverride(const QString& folder);
		// Fills a missing `<user data folder>/Examples` (see above); the number of files copied. Does nothing in
		// portable mode or when the folder exists.
		static int provideExamples();

		// The user's choice (an absolute folder; empty = the default). Not saved here: AppSettingsStore keeps it.
		static void setUserDataChoice(const QString& folder);
		static QString userDataChoice();
		// Tests: replaces the whole resolution by `folder` (created when used); empty restores it.
		static void setUserDataOverride(const QString& folder);

		// The registry key the installer writes (HKEY_CURRENT_USER\Software\CircuitSimulator) and its value name.
		static QString registryKey();
		static QString registryValueName() { return QStringLiteral("DataFolder"); }
		// Tests: reads another key instead (a test-only key); empty restores the default.
		static void setRegistryKey(const QString& key);
		// The registry value `DataFolder` of registryKey(); empty when it is missing or not on Windows. Reading never
		// creates the key.
		static QString registryDataFolder();
	};
}
