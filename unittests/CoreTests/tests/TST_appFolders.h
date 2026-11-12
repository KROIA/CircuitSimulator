// @file TST_appFolders.h
// @brief Tests of the T-057 portable mode: with the `portable` marker next to the executable, the settings, the
// autosaves and the other data folders are the executable's folder; without it, the user folders.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStandardPaths>

namespace AppFoldersTestHelpers
{
	// Writes the portable marker next to the test executable for one test and removes it afterwards. A marker that
	// was there before is left alone.
	struct PortableMarker
	{
		QString path = QDir(QCoreApplication::applicationDirPath()).filePath(CircuitSimulator::AppFolders::portableMarker());
		bool created = false;
		PortableMarker()
		{
			if (QFile::exists(path))
				return;
			QFile file(path);
			created = file.open(QIODevice::WriteOnly);
		}
		~PortableMarker()
		{
			if (created)
				QFile::remove(path);
		}
	};

	// Clears the autosave folder override for one test (the default follows AppFolders); back afterwards.
	struct DefaultAutosaveFolder
	{
		QString previous = CircuitSimulator::Autosave::directory();
		DefaultAutosaveFolder() { CircuitSimulator::Autosave::setDirectory(QString()); }
		~DefaultAutosaveFolder() { CircuitSimulator::Autosave::setDirectory(previous); }
	};
}

class TST_appFolders : public UnitTest::Test
{
	TEST_CLASS(TST_appFolders)
public:
	TST_appFolders()
		: Test("TST_appFolders")
	{
		ADD_TEST(TST_appFolders::portableUsesExecutableFolder);
		ADD_TEST(TST_appFolders::userFoldersWithoutMarker);
	}

private:
	// Marker present: config and data folder are the executable's folder, the autosaves go to its `autosave`.
	TEST_FUNCTION(portableUsesExecutableFolder)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		DefaultAutosaveFolder autosave;
		PortableMarker marker;
		TEST_ASSERT(QFile::exists(marker.path));
		const QString application = QCoreApplication::applicationDirPath();
		TEST_ASSERT(AppFolders::isPortable());
		TEST_COMPARE(AppFolders::configDirectory(), application);
		TEST_COMPARE(AppFolders::dataDirectory(), application);
		TEST_COMPARE(Autosave::directory(), QDir(application).filePath(QStringLiteral("autosave")));
	}

	// No marker: the user folders of QStandardPaths.
	TEST_FUNCTION(userFoldersWithoutMarker)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		if (QFile::exists(QDir(QCoreApplication::applicationDirPath()).filePath(AppFolders::portableMarker())))
			return;	// a marker someone put there on purpose: nothing to check
		DefaultAutosaveFolder autosave;
		TEST_ASSERT(!AppFolders::isPortable());
		TEST_COMPARE(AppFolders::configDirectory(), QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
		TEST_COMPARE(AppFolders::dataDirectory(), QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
		TEST_COMPARE(Autosave::directory(),
					 QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("autosave")));
	}
};

TEST_INSTANTIATE(TST_appFolders);
