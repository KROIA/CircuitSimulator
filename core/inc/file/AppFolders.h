// @file AppFolders.h
// @brief AppFolders: where the application keeps its own files (settings, autosaves, logs, crash dumps), in the
// portable folder or per user (I8; T-057).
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
	};
}
