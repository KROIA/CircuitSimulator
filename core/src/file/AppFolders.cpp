// @file AppFolders.cpp
// @brief AppFolders: portable marker next to the executable, else the user folders.
#include "file/AppFolders.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace CircuitSimulator
{
	bool AppFolders::isPortable()
	{
		if (!QCoreApplication::instance())
			return false;
		return QFileInfo::exists(QDir(QCoreApplication::applicationDirPath()).filePath(portableMarker()));
	}

	QString AppFolders::configDirectory()
	{
		if (isPortable())
			return QCoreApplication::applicationDirPath();
		return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
	}

	QString AppFolders::dataDirectory()
	{
		if (isPortable())
			return QCoreApplication::applicationDirPath();
		return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	}
}
