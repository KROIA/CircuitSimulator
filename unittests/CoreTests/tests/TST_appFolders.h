// @file TST_appFolders.h
// @brief Tests of the T-057 portable mode: with the `portable` marker next to the executable, the settings, the
// autosaves and the other data folders are the executable's folder; without it, the user folders. T-147: the user
// data folder's order (choice in Settings, portable `Data`, registry, Documents), its creation, the test override and
// the registry value (a test-only key; the real HKCU\Software\CircuitSimulator key is never written). T-168: a
// missing `<data>/Examples` is filled from the shared templates, else from the built-in examples; portable mode is not
// touched. I-053: the folder is synced on every start through its manifest (new and updated examples copied, the
// user's edits kept, deleted examples not restored; a v0.4.0 folder without a manifest is adopted and updated).
// T-222: an upgrade keeps a changed example and updates the unchanged ones; the installer script upgrades in place
// (fixed AppId, AppMutex, stale folders removed, no example copy of its own).
// Temporary folders only: never the real ProgramData or Documents.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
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

	// Sets the data folder override and the shared examples override for one test; both back to empty afterwards.
	struct ExamplesState
	{
		ExamplesState(const QString& data, const QString& shared)
		{
			CircuitSimulator::AppFolders::setUserDataOverride(data);
			CircuitSimulator::AppFolders::setSharedExamplesOverride(shared);
		}
		~ExamplesState()
		{
			CircuitSimulator::AppFolders::setUserDataOverride(QString());
			CircuitSimulator::AppFolders::setSharedExamplesOverride(QString());
		}
	};

	inline bool writeFile(const QString& path, const QByteArray& content)
	{
		QFile file(path);
		return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
	}
	inline QByteArray readFile(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}
	inline QStringList csimFiles(const QString& folder)
	{
		return QDir(folder).entryList({ QStringLiteral("*.csim") }, QDir::Files, QDir::Name);
	}
	inline QString sha256(const QByteArray& content)
	{
		return QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
	}
	// The `files` object of the Examples folder's manifest (I-053); empty when it is missing.
	inline QJsonObject manifestFiles(const QString& examples)
	{
		const QByteArray content = readFile(QDir(examples).filePath(CircuitSimulator::AppFolders::examplesManifest()));
		return QJsonDocument::fromJson(content).object().value(QStringLiteral("files")).toObject();
	}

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
		ADD_TEST(TST_appFolders::sharedExamplesDirectoryDefault);
		ADD_TEST(TST_appFolders::examplesFromSharedTemplates);
		ADD_TEST(TST_appFolders::examplesFromBuiltIn);
		ADD_TEST(TST_appFolders::examplesUpdatedFromV040Folder);
		ADD_TEST(TST_appFolders::examplesSyncKeepsUserChanges);
		ADD_TEST(TST_appFolders::examplesAdoptedWithoutManifest);
		ADD_TEST(TST_appFolders::examplesPortableUnchanged);
		ADD_TEST(TST_appFolders::examplesUpgradeKeepsChangedExample);
		ADD_TEST(TST_appFolders::installerUpgradesInPlace);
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

	// T-168: the shared templates are `%ProgramData%/CircuitSimulator/Examples` (only computed, nothing is read or
	// created there); the override replaces them.
	TEST_FUNCTION(sharedExamplesDirectoryDefault)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

#ifdef Q_OS_WIN
		const QString programData = qEnvironmentVariable("ProgramData");
		if (!programData.isEmpty())
			TEST_COMPARE(AppFolders::sharedExamplesDirectory(),
						 QDir(QDir::cleanPath(QDir::fromNativeSeparators(programData))).filePath(QStringLiteral("CircuitSimulator/Examples")));
#endif
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		ExamplesState state(QString(), QDir::toNativeSeparators(temp.path()));
		TEST_COMPARE(AppFolders::sharedExamplesDirectory(), QDir::cleanPath(temp.path()));
	}

	// First start: the missing Examples folder is made and gets the templates' *.csim files (writable copies, also of a
	// read-only template); other files of the template folder are not copied.
	TEST_FUNCTION(examplesFromSharedTemplates)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		if (AppFolders::isPortable())
			return;	// a marker someone put there on purpose
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		const QString data = QDir(temp.path()).filePath(QStringLiteral("data"));
		const QString shared = QDir(temp.path()).filePath(QStringLiteral("shared"));
		const QString readOnly = QDir(shared).filePath(QStringLiteral("beta.csim"));
		TEST_ASSERT(QDir().mkpath(shared));
		TEST_ASSERT(writeFile(QDir(shared).filePath(QStringLiteral("alpha.csim")), "alpha"));
		TEST_ASSERT(writeFile(readOnly, "beta"));
		TEST_ASSERT(writeFile(QDir(shared).filePath(QStringLiteral("notes.txt")), "notes"));
		TEST_ASSERT(QFile::setPermissions(readOnly, QFileDevice::ReadOwner | QFileDevice::ReadUser));
		ExamplesState state(data, shared);

		const QString examples = AppFolders::examplesDirectory();
		TEST_COMPARE(examples, QDir(data).filePath(QStringLiteral("Examples")));
		TEST_ASSERT(!QFileInfo::exists(examples));
		const int copied = AppFolders::provideExamples();
		QFile::setPermissions(readOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner);	// so QTemporaryDir removes it
		TEST_COMPARE(copied, 2);
		TEST_ASSERT(QFileInfo(examples).isDir());
		TEST_COMPARE(csimFiles(examples), (QStringList{ QStringLiteral("alpha.csim"), QStringLiteral("beta.csim") }));
		TEST_ASSERT(!QFileInfo::exists(QDir(examples).filePath(QStringLiteral("notes.txt"))));
		TEST_COMPARE(readFile(QDir(examples).filePath(QStringLiteral("beta.csim"))), QByteArray("beta"));
		TEST_ASSERT(QFileInfo(QDir(examples).filePath(QStringLiteral("beta.csim"))).isWritable());
		// I-053: the manifest records the copied versions; the next start changes nothing.
		const QJsonObject manifest = manifestFiles(examples);
		TEST_COMPARE(manifest.size(), 2);
		TEST_COMPARE(manifest.value(QStringLiteral("alpha.csim")).toString(), sha256("alpha"));
		TEST_COMPARE(manifest.value(QStringLiteral("beta.csim")).toString(), sha256("beta"));
		TEST_COMPARE(AppFolders::provideExamples(), 0);
		TEST_COMPARE(manifestFiles(examples), manifest);
	}

	// No templates (a missing folder, or one without *.csim files): the built-in examples, as writable copies.
	TEST_FUNCTION(examplesFromBuiltIn)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		if (AppFolders::isPortable())
			return;
		const QStringList builtIn = csimFiles(QStringLiteral(":/examples"));
		TEST_ASSERT(builtIn.contains(QStringLiteral("latch.csim")));
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		{
			ExamplesState state(QDir(temp.path()).filePath(QStringLiteral("first")), QDir(temp.path()).filePath(QStringLiteral("missing")));
			TEST_COMPARE(AppFolders::provideExamples(), static_cast<int>(builtIn.size()));
			const QString examples = AppFolders::examplesDirectory();
			TEST_COMPARE(csimFiles(examples), builtIn);
			const QString latch = QDir(examples).filePath(QStringLiteral("latch.csim"));
			TEST_COMPARE(readFile(latch), readFile(QStringLiteral(":/examples/latch.csim")));
			TEST_ASSERT(QFileInfo(latch).isWritable());
		}
		{
			const QString empty = QDir(temp.path()).filePath(QStringLiteral("empty"));
			TEST_ASSERT(QDir().mkpath(empty));
			TEST_ASSERT(writeFile(QDir(empty).filePath(QStringLiteral("readme.txt")), "no projects"));
			ExamplesState state(QDir(temp.path()).filePath(QStringLiteral("second")), empty);
			TEST_COMPARE(AppFolders::provideExamples(), static_cast<int>(builtIn.size()));
			TEST_COMPARE(csimFiles(AppFolders::examplesDirectory()), builtIn);
		}
	}

	// I-053: a folder made by v0.4.0 (its four examples byte-identical, no manifest) is adopted: the four old copies
	// are replaced by the built-in versions, the three new examples are copied; the user's own project stays. The next
	// start changes nothing.
	TEST_FUNCTION(examplesUpdatedFromV040Folder)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		if (AppFolders::isPortable())
			return;
		const QStringList builtIn = csimFiles(QStringLiteral(":/examples"));
		const QString fixtures = QStringLiteral(CS_FIXTURES_DIR "/examples-v0.4.0");
		const QStringList old = csimFiles(fixtures);
		TEST_COMPARE(old, (QStringList{ QStringLiteral("latch.csim"), QStringLiteral("nested.csim"), QStringLiteral("stardelta-doc.csim"),
										QStringLiteral("stardelta.csim") }));
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		const QString data = QDir(temp.path()).filePath(QStringLiteral("data"));
		const QString examples = QDir(data).filePath(QStringLiteral("Examples"));
		TEST_ASSERT(QDir().mkpath(examples));
		for (const QString& name : old)
		{
			const QByteArray content = readFile(QDir(fixtures).filePath(name));
			TEST_ASSERT(!content.isEmpty());
			TEST_ASSERT_M(content != readFile(QStringLiteral(":/examples/") + name), "the v0.4.0 fixture must be an older version");
			TEST_ASSERT(writeFile(QDir(examples).filePath(name), content));
		}
		const QString mine = QDir(examples).filePath(QStringLiteral("mine.csim"));
		TEST_ASSERT(writeFile(mine, "the user's project"));
		ExamplesState state(data, QDir(temp.path()).filePath(QStringLiteral("missing")));

		TEST_COMPARE(AppFolders::provideExamples(), static_cast<int>(builtIn.size()));	// 4 replaced + 3 new
		QStringList expected = builtIn;
		expected.append(QStringLiteral("mine.csim"));
		expected.sort();
		TEST_COMPARE(csimFiles(examples), expected);
		for (const QString& name : builtIn)
			TEST_ASSERT_M(readFile(QDir(examples).filePath(name)) == readFile(QStringLiteral(":/examples/") + name), name.toStdString());
		TEST_COMPARE(readFile(mine), QByteArray("the user's project"));
		const QJsonObject manifest = manifestFiles(examples);
		TEST_COMPARE(manifest.size(), static_cast<int>(builtIn.size()));
		TEST_COMPARE(manifest.value(QStringLiteral("stardelta.csim")).toString(), sha256(readFile(QStringLiteral(":/examples/stardelta.csim"))));
		TEST_ASSERT(!manifest.contains(QStringLiteral("mine.csim")));

		TEST_COMPARE(AppFolders::provideExamples(), 0);	// the next start
		TEST_COMPARE(manifestFiles(examples), manifest);
	}

	// I-053, with a manifest: an unchanged copy gets the new template version, the user's edit is kept, an example the
	// user deleted does not come back, a new template is copied. A copy already at the new version (the installer
	// replaced it) is only recorded.
	TEST_FUNCTION(examplesSyncKeepsUserChanges)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		if (AppFolders::isPortable())
			return;
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		const QString data = QDir(temp.path()).filePath(QStringLiteral("data"));
		const QString shared = QDir(temp.path()).filePath(QStringLiteral("shared"));
		const QString examples = QDir(data).filePath(QStringLiteral("Examples"));
		const auto template_ = [&](const char* name) { return QDir(shared).filePath(QLatin1String(name)); };
		const auto copy = [&](const char* name) { return QDir(examples).filePath(QLatin1String(name)); };
		TEST_ASSERT(QDir().mkpath(shared));
		TEST_ASSERT(writeFile(template_("alpha.csim"), "alpha 1"));
		TEST_ASSERT(writeFile(template_("beta.csim"), "beta 1"));
		TEST_ASSERT(writeFile(template_("gamma.csim"), "gamma 1"));
		ExamplesState state(data, shared);
		TEST_COMPARE(AppFolders::provideExamples(), 3);

		// The next release: alpha edited by the user, beta unchanged, gamma deleted by the user.
		TEST_ASSERT(writeFile(copy("alpha.csim"), "alpha edited by the user"));
		TEST_ASSERT(QFile::remove(copy("gamma.csim")));
		for (const char* name : { "alpha.csim", "beta.csim", "gamma.csim" })
			TEST_ASSERT(writeFile(template_(name), QByteArray(name) + " 2"));
		TEST_ASSERT(writeFile(template_("delta.csim"), "delta 2"));
		TEST_COMPARE(AppFolders::provideExamples(), 2);	// beta replaced, delta new
		TEST_COMPARE(readFile(copy("alpha.csim")), QByteArray("alpha edited by the user"));
		TEST_COMPARE(readFile(copy("beta.csim")), QByteArray("beta.csim 2"));
		TEST_ASSERT(!QFileInfo::exists(copy("gamma.csim")));
		TEST_COMPARE(readFile(copy("delta.csim")), QByteArray("delta 2"));
		QJsonObject manifest = manifestFiles(examples);
		TEST_COMPARE(manifest.value(QStringLiteral("alpha.csim")).toString(), sha256("alpha 1"));	// still the copied version
		TEST_COMPARE(manifest.value(QStringLiteral("beta.csim")).toString(), sha256("beta.csim 2"));
		TEST_COMPARE(manifest.value(QStringLiteral("gamma.csim")).toString(), sha256("gamma 1"));
		TEST_COMPARE(AppFolders::provideExamples(), 0);

		// The installer already put the next version of beta in the folder: recorded, nothing copied; the edit and the
		// deletion still hold with a third version.
		for (const char* name : { "alpha.csim", "beta.csim", "gamma.csim" })
			TEST_ASSERT(writeFile(template_(name), QByteArray(name) + " 3"));
		TEST_ASSERT(writeFile(copy("beta.csim"), "beta.csim 3"));
		TEST_COMPARE(AppFolders::provideExamples(), 0);
		TEST_COMPARE(readFile(copy("alpha.csim")), QByteArray("alpha edited by the user"));
		TEST_ASSERT(!QFileInfo::exists(copy("gamma.csim")));
		manifest = manifestFiles(examples);
		TEST_COMPARE(manifest.value(QStringLiteral("beta.csim")).toString(), sha256("beta.csim 3"));
	}

	// I-053, no manifest (a folder of v0.4.0/v0.5.0): a copy that matches no shipped version is the user's and kept, a
	// missing example is copied; afterwards the user's version is never replaced and, deleted, does not come back.
	TEST_FUNCTION(examplesAdoptedWithoutManifest)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		if (AppFolders::isPortable())
			return;
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		const QString data = QDir(temp.path()).filePath(QStringLiteral("data"));
		const QString shared = QDir(temp.path()).filePath(QStringLiteral("shared"));
		const QString examples = QDir(data).filePath(QStringLiteral("Examples"));
		const QString alpha = QDir(examples).filePath(QStringLiteral("alpha.csim"));
		const QString stardelta = QDir(examples).filePath(QStringLiteral("stardelta.csim"));
		TEST_ASSERT(QDir().mkpath(shared) && QDir().mkpath(examples));
		TEST_ASSERT(writeFile(QDir(shared).filePath(QStringLiteral("alpha.csim")), "template alpha"));
		TEST_ASSERT(writeFile(QDir(shared).filePath(QStringLiteral("beta.csim")), "template beta"));
		TEST_ASSERT(writeFile(QDir(shared).filePath(QStringLiteral("stardelta.csim")), "template stardelta"));
		TEST_ASSERT(writeFile(alpha, "edited by the user"));
		// The v0.4.0 star-delta starter, edited by the user: no shipped version, so it is kept.
		QByteArray edited = readFile(QStringLiteral(CS_FIXTURES_DIR "/examples-v0.4.0/stardelta.csim"));
		TEST_ASSERT(!edited.isEmpty());
		edited.append('\n');
		TEST_ASSERT(writeFile(stardelta, edited));
		ExamplesState state(data, shared);
		TEST_COMPARE(AppFolders::provideExamples(), 1);	// beta
		TEST_COMPARE(readFile(alpha), QByteArray("edited by the user"));
		TEST_COMPARE(readFile(stardelta), edited);
		TEST_COMPARE(readFile(QDir(examples).filePath(QStringLiteral("beta.csim"))), QByteArray("template beta"));
		TEST_COMPARE(manifestFiles(examples).value(QStringLiteral("alpha.csim")).toString(), QString());	// the user's

		TEST_ASSERT(writeFile(QDir(shared).filePath(QStringLiteral("alpha.csim")), "template alpha 2"));
		TEST_COMPARE(AppFolders::provideExamples(), 0);
		TEST_COMPARE(readFile(alpha), QByteArray("edited by the user"));
		TEST_ASSERT(QFile::remove(alpha));
		TEST_COMPARE(AppFolders::provideExamples(), 0);
		TEST_ASSERT(!QFileInfo::exists(alpha));
	}

	// Portable mode (marker next to the executable): nothing is copied, the Examples folder is not made.
	TEST_FUNCTION(examplesPortableUnchanged)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		const QString shared = QDir(temp.path()).filePath(QStringLiteral("shared"));
		TEST_ASSERT(QDir().mkpath(shared));
		TEST_ASSERT(writeFile(QDir(shared).filePath(QStringLiteral("alpha.csim")), "alpha"));
		ExamplesState state(QDir(temp.path()).filePath(QStringLiteral("data")), shared);
		PortableMarker marker;
		TEST_ASSERT(AppFolders::isPortable());
		TEST_COMPARE(AppFolders::provideExamples(), 0);
		TEST_ASSERT(!QFileInfo::exists(AppFolders::examplesDirectory()));
	}

	// T-222, an upgrade over an older release (built-in examples; the installer no longer copies them): the example the
	// user changed is kept, an unchanged old copy is updated (recorded in the manifest, or not recorded but a version a
	// release shipped), a new example is added; the user's own project stays. The next start changes nothing.
	TEST_FUNCTION(examplesUpgradeKeepsChangedExample)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		if (AppFolders::isPortable())
			return;
		const QStringList builtIn = csimFiles(QStringLiteral(":/examples"));
		TEST_ASSERT(builtIn.contains(QStringLiteral("logic-gates.csim")));
		const QString fixtures = QStringLiteral(CS_FIXTURES_DIR "/examples-v0.4.0");
		QTemporaryDir temp;
		TEST_ASSERT(temp.isValid());
		const QString data = QDir(temp.path()).filePath(QStringLiteral("data"));
		const QString examples = QDir(data).filePath(QStringLiteral("Examples"));
		const auto copy = [&](const QString& name) { return QDir(examples).filePath(name); };
		const auto builtInFile = [](const QString& name) { return readFile(QStringLiteral(":/examples/") + name); };
		TEST_ASSERT(QDir().mkpath(examples));

		// The folder as an older release left it: every example at its current version and recorded, except these.
		QJsonObject files;
		for (const QString& name : builtIn)
		{
			TEST_ASSERT(writeFile(copy(name), builtInFile(name)));
			files.insert(name, sha256(builtInFile(name)));
		}
		const QByteArray oldLatch = readFile(QDir(fixtures).filePath(QStringLiteral("latch.csim")));
		const QByteArray oldStardelta = readFile(QDir(fixtures).filePath(QStringLiteral("stardelta.csim")));
		const QByteArray oldNested = readFile(QDir(fixtures).filePath(QStringLiteral("nested.csim")));
		TEST_ASSERT(!oldLatch.isEmpty() && !oldStardelta.isEmpty() && !oldNested.isEmpty());
		const QByteArray changedLatch = oldLatch + QByteArrayLiteral("\n");	// the user changed the old copy
		TEST_ASSERT(writeFile(copy(QStringLiteral("latch.csim")), changedLatch));
		files.insert(QStringLiteral("latch.csim"), sha256(oldLatch));
		TEST_ASSERT(writeFile(copy(QStringLiteral("stardelta.csim")), oldStardelta));	// unchanged, recorded
		files.insert(QStringLiteral("stardelta.csim"), sha256(oldStardelta));
		TEST_ASSERT(writeFile(copy(QStringLiteral("nested.csim")), oldNested));	// unchanged, not recorded
		files.remove(QStringLiteral("nested.csim"));
		TEST_ASSERT(QFile::remove(copy(QStringLiteral("logic-gates.csim"))));	// new in this release
		files.remove(QStringLiteral("logic-gates.csim"));
		TEST_ASSERT(writeFile(copy(QStringLiteral("mine.csim")), "the user's project"));
		QJsonObject root;
		root.insert(QStringLiteral("version"), 1);
		root.insert(QStringLiteral("files"), files);
		TEST_ASSERT(writeFile(copy(AppFolders::examplesManifest()), QJsonDocument(root).toJson()));
		ExamplesState state(data, QDir(temp.path()).filePath(QStringLiteral("missing")));

		TEST_COMPARE(AppFolders::provideExamples(), 3);	// stardelta and nested updated, logic-gates added
		TEST_COMPARE(readFile(copy(QStringLiteral("latch.csim"))), changedLatch);
		TEST_ASSERT(readFile(copy(QStringLiteral("stardelta.csim"))) == builtInFile(QStringLiteral("stardelta.csim")));
		TEST_ASSERT(readFile(copy(QStringLiteral("nested.csim"))) == builtInFile(QStringLiteral("nested.csim")));
		TEST_ASSERT(readFile(copy(QStringLiteral("logic-gates.csim"))) == builtInFile(QStringLiteral("logic-gates.csim")));
		TEST_COMPARE(readFile(copy(QStringLiteral("mine.csim"))), QByteArray("the user's project"));
		const QJsonObject manifest = manifestFiles(examples);
		TEST_COMPARE(manifest.value(QStringLiteral("latch.csim")).toString(), sha256(oldLatch));	// still the copied version
		TEST_COMPARE(manifest.value(QStringLiteral("nested.csim")).toString(), sha256(builtInFile(QStringLiteral("nested.csim"))));
		TEST_COMPARE(AppFolders::provideExamples(), 0);	// the next start
		TEST_COMPARE(readFile(copy(QStringLiteral("latch.csim"))), changedLatch);
	}

	// T-222: the installer script upgrades in place. A text check of tools/installer/CircuitSimulator.iss: the AppId of
	// every release so far (a new one would install a second copy), the reused folder, the AppMutex with the name the
	// app holds, the stale styles folder removed, and no example copy into the data folder (the app's hash-checked sync
	// does it; the installer's copy overwrote the user's changes).
	TEST_FUNCTION(installerUpgradesInPlace)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AppFoldersTestHelpers;

		const QString path = QStringLiteral(CS_CORE_DIR "/../tools/installer/CircuitSimulator.iss");
		const QString script = QString::fromUtf8(readFile(path)).remove(QLatin1Char('\r'));
		TEST_ASSERT_M(!script.isEmpty(), path.toStdString());
		const QStringList lines = script.split(QLatin1Char('\n'));
		const auto hasLine = [&](const QString& line) { return lines.contains(line); };
		TEST_ASSERT(hasLine(QStringLiteral("AppId={{A6F29F5E-FE14-4EB3-8505-8D894BB58D7C}")));
		TEST_ASSERT(hasLine(QStringLiteral("DefaultDirName={autopf}\\CircuitSimulator")));
		TEST_ASSERT(hasLine(QStringLiteral("UsePreviousAppDir=yes")));
		const QString mutex = AppFolders::appMutexName();
		TEST_ASSERT(hasLine(QStringLiteral("AppMutex=") + mutex + QStringLiteral(",Global\\") + mutex));
		TEST_ASSERT(hasLine(QStringLiteral("CloseApplications=yes")));
		const qsizetype installDelete = lines.indexOf(QStringLiteral("[InstallDelete]"));
		TEST_ASSERT(installDelete >= 0);
		TEST_ASSERT(lines.indexOf(QStringLiteral("Type: filesandordirs; Name: \"{app}\\styles\""), installDelete) > installDelete);
		TEST_ASSERT(!script.contains(QStringLiteral("{code:GetDataFolder}\\Examples")));
	}
};

TEST_INSTANTIATE(TST_appFolders);
