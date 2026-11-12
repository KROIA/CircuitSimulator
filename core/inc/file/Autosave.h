// @file Autosave.h
// @brief Autosave files of open projects (04-file-format section 7, I1; T-054): a copy of a project that is not
// clean, plus a small metadata file, in the app data folder; leftovers after a crash are offered for recovery.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Diagnostic.h"
#include "model/Project.h"
#include <QDateTime>
#include <QString>
#include <QUuid>
#include <vector>

namespace CircuitSimulator
{
	// One autosave as its metadata file describes it.
	struct AutosaveEntry
	{
		QUuid projectId;
		QString file;			// the project copy: <folder>/<project id>.csim
		QString originalPath;	// the project's own file; empty for an untitled project
		QString title;			// the document name the window showed
		QDateTime saved;		// UTC
		QString appVersion;		// LibraryInfo::version of the writer
		QString host;			// machine and process of the writer
		qint64 pid = 0;
	};

	// The autosave folder holds per project `<id>.csim` (the project, written atomically without a backup, like a
	// save) and `<id>.json` (the metadata: appVersion, host, originalPath, pid, projectId, saved, title). The front
	// end writes while a project is not clean and removes both files on save and on a clean close (FileWorkflow).
	// - Folder (directory()): `<AppFolders::dataDirectory()>/autosave` (next to the executable in portable mode);
	//   setDirectory() overrides it (tests).
	// - leftovers(): the autosaves no running process of this machine writes (its pid is gone): what a crash left.
	class CIRCUIT_SIMULATOR_API Autosave
	{
	public:
		Autosave() = delete;

		static QString directory();
		// An empty folder goes back to the default.
		static void setDirectory(const QString& directory);

		static QString projectFile(const QUuid& id);
		static QString metadataFile(const QUuid& id);

		// Writes both files of `project` (its id names them; a project without an id is refused, file.invalid).
		// `originalPath`: the project's file (empty when untitled); `title`: the document name.
		static bool write(const Project& project, const QString& originalPath, const QString& title, Diagnostic& error);
		// Removes both files of the project; a missing file is fine.
		static void remove(const QUuid& id);

		// Reads a metadata file; false when it is missing or not one of ours.
		static bool readEntry(const QString& metadataFile, AutosaveEntry& entry);
		// The autosaves with a project file whose writer does not run on this machine (another host's are listed),
		// newest first. A project file without metadata is listed with only its id, file and file time.
		static std::vector<AutosaveEntry> leftovers();
	};
}
