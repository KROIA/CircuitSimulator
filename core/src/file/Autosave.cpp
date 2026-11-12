// @file Autosave.cpp
// @brief Autosave: write and remove the project copy and its metadata, list the leftovers of a crash.
#include "file/Autosave.h"
#include "file/ProjectFile.h"
#include "file/ProjectLock.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		constexpr qint64 kMaxMetadataSize = 64 * 1024;	// a bigger file is not metadata of ours

		QString& directoryOverride()
		{
			static QString directory;
			return directory;
		}

		Diagnostic writeError(const QString& path, const QString& message)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::File;
			diagnostic.code = QStringLiteral("file.writeFailed");
			diagnostic.arguments = QStringList{ path, message };
			return diagnostic;
		}

		QString idText(const QUuid& id)
		{
			return id.toString(QUuid::WithoutBraces);
		}
	}

	QString Autosave::directory()
	{
		if (!directoryOverride().isEmpty())
			return directoryOverride();
		return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("autosave"));
	}

	void Autosave::setDirectory(const QString& directory)
	{
		directoryOverride() = directory;
	}

	QString Autosave::projectFile(const QUuid& id)
	{
		return QDir(directory()).filePath(idText(id) + QStringLiteral(".csim"));
	}

	QString Autosave::metadataFile(const QUuid& id)
	{
		return QDir(directory()).filePath(idText(id) + QStringLiteral(".json"));
	}

	bool Autosave::write(const Project& project, const QString& originalPath, const QString& title, Diagnostic& error)
	{
		if (project.id.isNull())
		{
			error = Diagnostic();
			error.source = Diagnostic::Source::File;
			error.code = QStringLiteral("file.invalid");
			error.arguments = QStringList{ QStringLiteral("/id") };
			return false;
		}
		if (!QDir().mkpath(directory()))
		{
			error = writeError(directory(), QStringLiteral("cannot create the folder"));
			return false;
		}
		// The project first: metadata without a project would list nothing, a project without metadata still is.
		if (!saveProject(projectFile(project.id), project, error, false))
			return false;

		const LockOwner owner = LockOwner::current();
		const QJsonObject json{ { QStringLiteral("appVersion"), QString::fromStdString(LibraryInfo::version.toString()) },
								{ QStringLiteral("host"), owner.host },
								{ QStringLiteral("originalPath"), originalPath },
								{ QStringLiteral("pid"), owner.pid },
								{ QStringLiteral("projectId"), idText(project.id) },
								{ QStringLiteral("saved"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) },
								{ QStringLiteral("title"), title } };
		const QString path = metadataFile(project.id);
		QSaveFile file(path);
		if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(json).toJson()) < 0 || !file.commit())
		{
			error = writeError(path, file.errorString());
			return false;
		}
		return true;
	}

	void Autosave::remove(const QUuid& id)
	{
		if (id.isNull())
			return;
		QFile::remove(projectFile(id));
		QFile::remove(metadataFile(id));
	}

	bool Autosave::readEntry(const QString& metadataFile, AutosaveEntry& entry)
	{
		QFile file(metadataFile);
		if (file.size() > kMaxMetadataSize || !file.open(QIODevice::ReadOnly))
			return false;
		const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
		if (!document.isObject())
			return false;
		const QJsonObject json = document.object();
		const QUuid id = QUuid::fromString(json.value(QStringLiteral("projectId")).toString());
		if (id.isNull())
			return false;
		entry.projectId = id;
		entry.file = projectFile(id);
		entry.originalPath = json.value(QStringLiteral("originalPath")).toString();
		entry.title = json.value(QStringLiteral("title")).toString();
		entry.saved = QDateTime::fromString(json.value(QStringLiteral("saved")).toString(), Qt::ISODateWithMs);
		entry.appVersion = json.value(QStringLiteral("appVersion")).toString();
		entry.host = json.value(QStringLiteral("host")).toString();
		entry.pid = json.value(QStringLiteral("pid")).toInteger();
		return true;
	}

	std::vector<AutosaveEntry> Autosave::leftovers()
	{
		std::vector<AutosaveEntry> entries;
		const QString thisHost = QSysInfo::machineHostName();
		const QFileInfoList files = QDir(directory()).entryInfoList({ QStringLiteral("*.csim") }, QDir::Files, QDir::Name);
		for (const QFileInfo& info : files)
		{
			const QUuid id = QUuid::fromString(info.completeBaseName());
			if (id.isNull())
				continue;
			AutosaveEntry entry;
			if (!readEntry(metadataFile(id), entry) || entry.projectId != id)
			{
				entry = AutosaveEntry();
				entry.projectId = id;
				entry.file = info.absoluteFilePath();
			}
			if (!entry.saved.isValid())
				entry.saved = info.lastModified().toUTC();
			// Written by a process that still runs here (this one, or another instance): not a leftover.
			if (entry.pid != 0 && entry.host == thisHost && ProjectLock::processAlive(entry.pid))
				continue;
			entries.push_back(entry);
		}
		std::stable_sort(entries.begin(), entries.end(), [](const AutosaveEntry& a, const AutosaveEntry& b) { return a.saved > b.saved; });
		return entries;
	}
}
