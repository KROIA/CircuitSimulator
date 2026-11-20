// @file TST_appFolders.h
// @brief Tests of the T-057 portable mode: with the `portable` marker next to the executable, the settings, the
// autosaves and the other data folders are the executable's folder; without it, the user folders. T-147: the user
// data folder's order (choice in Settings, portable `Data`, registry, Documents), its creation, the test override and
// the registry value (a test-only key; the real HKCU\Software\CircuitSimulator key is never written).
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>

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

	// Sets the user data choice, the override and the registry key for one test; all back to empty afterwards.
	struct UserDataState
	{
		UserDataState(const QString& choice, const QString& forced, const QString& registryKey)
		{
			CircuitSimulator::AppFolders::setUserDataChoice(choice);
			CircuitSimulator::AppFolders::setUserDataOverride(forced);
			CircuitSimulator::AppFolders::setRegistryKey(registryKey);
		}
		~UserDataState()
		{
			CircuitSimulator::AppFolders::setUserDataChoice(QString());
			CircuitSimulator::AppFolders::setUserDataOverride(QString());
			CircuitSimulator::AppFolders::setRegistryKey(QString());
		}
	};

	// A registry key below HKCU\Software only for this test run (never the application's own key).
	inline QString testRegistryLeaf()
	{
		static const QString leaf = QStringLiteral("CircuitSimulatorTest-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
		return leaf;
	}
	inline QString testRegistryKey()
	{
		return QStringLiteral("HKEY_CURRENT_USER\\Software\\") + testRegistryLeaf();
	}
	inline bool testRegistryKeyExists()
	{
		QSettings software(QStringLiteral("HKEY_CURRENT_USER\\Software"), QSettings::NativeFormat);
		return software.childGroups().contains(testRegistryLeaf());
	}
	// Removes the test key when the test ends, also after a failed check.
	struct TestRegistryKeyRemover
	{
		~TestRegistryKeyRemover()
		{
			QSettings software(QStringLiteral("HKEY_CURRENT_USER\\Software"), QSettings::NativeFormat);
			software.remove(testRegistryLeaf());
			software.sync();
		}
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
		ADD_TEST(TST_appFolders::userDataResolutionOrder);
		ADD_TEST(TST_appFolders::userDataChoiceAndOverrideAreCreated);
		ADD_TEST(TST_appFolders::userDataPortableFolder);
		ADD_TEST(TST_appFolders::userDataDefaultWithoutSources);
		ADD_TEST(TST_appFolders::userDataRegistryValue);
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

	// T-147: the first set source wins: choice, portable, registry, Documents; paths are cleaned.
	TEST_FUNCTION(userDataResolutionOrder)
	{
		TEST_START;
		using namespace CircuitSimulator;

		AppFolders::UserDataSources sources;
		TEST_ASSERT(AppFolders::resolveUserDataDirectory(sources).isEmpty());
		sources.documents = QStringLiteral("C:/Users/x/Documents/CircuitSimulator");
		TEST_COMPARE(AppFolders::resolveUserDataDirectory(sources), QStringLiteral("C:/Users/x/Documents/CircuitSimulator"));
		sources.registry = QStringLiteral("D:\\Shared\\Circuits\\");
		TEST_COMPARE(AppFolders::resolveUserDataDirectory(sources), QStringLiteral("D:/Shared/Circuits"));
		sources.portable = QStringLiteral("E:/CircuitSim/Data");
		TEST_COMPARE(AppFolders::resolveUserDataDirectory(sources), QStringLiteral("E:/CircuitSim/Data"));
		sources.choice = QStringLiteral("  F:/Mine  ");
		TEST_COMPARE(AppFolders::resolveUserDataDirectory(sources), QStringLiteral("F:/Mine"));
		sources.portable.clear();
		sources.registry = QStringLiteral("   ");	// blank counts as not set
		TEST_COMPARE(AppFolders::resolveUserDataDirectory(sources), QStringLiteral("F:/Mine"));
		sources.choice.clear();
		TEST_COMPARE(AppFolders::resolveUserDataDirectory(sources), QStringLiteral("C:/Users/x/Documents/CircuitSimulator"));
	}

	// The user's choice is used and created; the test override beats it; examplesDirectory is `<data>/Examples`.
	TEST_FUNCTION(userDataChoiceAndOverrideAreCreated)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		const QString choice = QDir::cleanPath(QDir(temp.path()).filePath(QStringLiteral("choice/nested")));
		const QString forced = QDir::cleanPath(QDir(temp.path()).filePath(QStringLiteral("override")));
		UserDataState state(QDir::toNativeSeparators(choice), QString(), testRegistryKey());
		TEST_COMPARE(AppFolders::userDataChoice(), choice);
		TEST_ASSERT(!QFileInfo::exists(choice));
		TEST_COMPARE(AppFolders::userDataDirectory(), choice);
		TEST_ASSERT(QFileInfo(choice).isDir());
		TEST_COMPARE(AppFolders::examplesDirectory(), QDir(choice).filePath(QStringLiteral("Examples")));
		TEST_ASSERT(!QFileInfo::exists(AppFolders::examplesDirectory()));	// not created

		AppFolders::setUserDataOverride(forced);
		TEST_COMPARE(AppFolders::userDataDirectory(), forced);
		TEST_ASSERT(QFileInfo(forced).isDir());
		TEST_COMPARE(AppFolders::userDataChoice(), choice);	// the override does not change the choice
		AppFolders::setUserDataOverride(QString());
		TEST_COMPARE(AppFolders::userDataDirectory(), choice);
	}

	// Portable (marker next to the executable), no choice: `<executable folder>/Data`, created; a choice beats it.
	TEST_FUNCTION(userDataPortableFolder)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		const QString data = QDir::cleanPath(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("Data")));
		const bool existed = QFileInfo::exists(data);
		{
			UserDataState state(QString(), QString(), testRegistryKey());
			PortableMarker marker;
			TEST_ASSERT(AppFolders::isPortable());
			TEST_COMPARE(QDir::cleanPath(AppFolders::userDataSources().portable), data);
			TEST_COMPARE(AppFolders::defaultUserDataDirectory(), data);
			TEST_COMPARE(AppFolders::userDataDirectory(), data);
			TEST_ASSERT(QFileInfo(data).isDir());

			QTemporaryDir temp;
			TEST_ASSERT(temp.isValid());
			AppFolders::setUserDataChoice(temp.path());
			TEST_COMPARE(AppFolders::userDataDirectory(), QDir::cleanPath(temp.path()));
			TEST_COMPARE(AppFolders::defaultUserDataDirectory(), data);	// without the choice
		}
		if (!existed)
			QDir().rmdir(data);	// only the empty folder this test made
	}

	// No choice, not portable, no registry value: `<Documents>/CircuitSimulator` (only computed: the test creates
	// nothing in the real Documents folder).
	TEST_FUNCTION(userDataDefaultWithoutSources)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		if (AppFolders::isPortable())
			return;	// a marker someone put there on purpose
		UserDataState state(QString(), QString(), testRegistryKey());
		const AppFolders::UserDataSources sources = AppFolders::userDataSources();
		TEST_ASSERT(sources.choice.isEmpty() && sources.portable.isEmpty() && sources.registry.isEmpty());
		const QString expected = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(QStringLiteral("CircuitSimulator"));
		TEST_COMPARE(sources.documents, expected);
		TEST_COMPARE(AppFolders::defaultUserDataDirectory(), QDir::cleanPath(expected));
	}

	// The installer's registry value, read from a test-only key: used after the choice and the portable folder, before
	// Documents. Reading a missing key does not create it. The test key is removed afterwards.
	TEST_FUNCTION(userDataRegistryValue)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		TEST_COMPARE(AppFolders::registryKey(), QStringLiteral("HKEY_CURRENT_USER\\Software\\CircuitSimulator"));
		TEST_COMPARE(AppFolders::registryValueName(), QStringLiteral("DataFolder"));
#ifdef Q_OS_WIN
		if (AppFolders::isPortable())
			return;
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		const QString folder = QDir::cleanPath(temp.path());
		UserDataState state(QString(), QString(), testRegistryKey());
		TestRegistryKeyRemover remover;
		TEST_COMPARE(AppFolders::registryKey(), testRegistryKey());
		TEST_ASSERT(AppFolders::registryDataFolder().isEmpty());
		TEST_ASSERT_M(!testRegistryKeyExists(), "reading a missing key must not create it");
		{
			QSettings key(testRegistryKey(), QSettings::NativeFormat);
			key.setValue(AppFolders::registryValueName(), QDir::toNativeSeparators(folder));
			key.sync();
		}
		TEST_COMPARE(AppFolders::registryDataFolder(), QDir::toNativeSeparators(folder));
		TEST_COMPARE(AppFolders::userDataSources().registry, QDir::toNativeSeparators(folder));
		TEST_COMPARE(AppFolders::userDataDirectory(), folder);
		AppFolders::setUserDataChoice(QDir(folder).filePath(QStringLiteral("mine")));
		TEST_COMPARE(AppFolders::userDataDirectory(), QDir(folder).filePath(QStringLiteral("mine")));	// the choice first

		{
			QSettings software(QStringLiteral("HKEY_CURRENT_USER\\Software"), QSettings::NativeFormat);
			software.remove(testRegistryLeaf());
			software.sync();
		}
		TEST_ASSERT(!testRegistryKeyExists());
#endif
	}
};

TEST_INSTANTIATE(TST_appFolders);
