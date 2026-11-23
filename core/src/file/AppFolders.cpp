// @file AppFolders.cpp
// @brief AppFolders: portable marker next to the executable, else the user folders; the user data folder (T-147) and its examples (T-168).
#include "file/AppFolders.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace CircuitSimulator
{
	namespace
	{
		const QString kDefaultRegistryKey = QStringLiteral("HKEY_CURRENT_USER\\Software\\CircuitSimulator");

		QString& userDataChoiceValue()
		{
			static QString value;
			return value;
		}

		QString& userDataOverrideValue()
		{
			static QString value;
			return value;
		}

		QString& sharedExamplesOverrideValue()
		{
			static QString value;
			return value;
		}

		QString& registryKeyValue()
		{
			static QString value;
			return value;
		}

		QString cleaned(const QString& folder)
		{
			const QString trimmed = folder.trimmed();
			return trimmed.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(trimmed));
		}
	}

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

	AppFolders::UserDataSources AppFolders::userDataSources()
	{
		UserDataSources sources;
		sources.choice = userDataChoice();
		if (isPortable())
			sources.portable = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("Data"));
		sources.registry = registryDataFolder();
		const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
		if (!documents.isEmpty())
			sources.documents = QDir(documents).filePath(QStringLiteral("CircuitSimulator"));
		return sources;
	}

	QString AppFolders::resolveUserDataDirectory(const UserDataSources& sources)
	{
		for (const QString& folder : { sources.choice, sources.portable, sources.registry, sources.documents })
			if (!cleaned(folder).isEmpty())
				return cleaned(folder);
		return QString();
	}

	QString AppFolders::userDataDirectory()
	{
		const QString forced = cleaned(userDataOverrideValue());
		if (!forced.isEmpty())
		{
			QDir().mkpath(forced);
			return forced;
		}
		// The first source whose folder exists or can be made; when none can, the first one.
		const UserDataSources sources = userDataSources();
		QString first;
		for (const QString& source : { sources.choice, sources.portable, sources.registry, sources.documents })
		{
			const QString folder = cleaned(source);
			if (folder.isEmpty())
				continue;
			if (first.isEmpty())
				first = folder;
			if (QDir().mkpath(folder))
				return folder;
		}
		return first;
	}

	QString AppFolders::defaultUserDataDirectory()
	{
		UserDataSources sources = userDataSources();
		sources.choice.clear();
		return resolveUserDataDirectory(sources);
	}

	QString AppFolders::examplesDirectory()
	{
		return QDir(userDataDirectory()).filePath(QStringLiteral("Examples"));
	}

	QString AppFolders::sharedExamplesDirectory()
	{
		const QString forced = cleaned(sharedExamplesOverrideValue());
		if (!forced.isEmpty())
			return forced;
#ifdef Q_OS_WIN
		const QString programData = cleaned(qEnvironmentVariable("ProgramData"));
		if (!programData.isEmpty())
			return QDir(programData).filePath(QStringLiteral("CircuitSimulator/Examples"));
#endif
		return QString();
	}

	void AppFolders::setSharedExamplesOverride(const QString& folder)
	{
		sharedExamplesOverrideValue() = folder;
	}

	int AppFolders::provideExamples()
	{
		if (isPortable())
			return 0;
		const QString examples = examplesDirectory();
		if (QFileInfo::exists(examples) || !QDir().mkpath(examples))
			return 0;
		const QStringList filter{ QStringLiteral("*.csim") };
		const QDir::Filters files = QDir::Files | QDir::Readable;
		QFileInfoList sources;
		const QString shared = sharedExamplesDirectory();
		if (!shared.isEmpty())
			sources = QDir(shared).entryInfoList(filter, files, QDir::Name);
		if (sources.isEmpty())
			sources = QDir(QStringLiteral(":/examples")).entryInfoList(filter, files, QDir::Name);
		int copied = 0;
		for (const QFileInfo& source : sources)
		{
			const QString target = QDir(examples).filePath(source.fileName());
			if (QFileInfo::exists(target) || !QFile::copy(source.absoluteFilePath(), target))
				continue;
			// The copy is the user's: writable (a resource and a read-only template are not).
			QFile::setPermissions(target, QFile::permissions(target) | QFileDevice::WriteOwner | QFileDevice::WriteUser);
			++copied;
		}
		return copied;
	}

	void AppFolders::setUserDataChoice(const QString& folder)
	{
		userDataChoiceValue() = cleaned(folder);
	}

	QString AppFolders::userDataChoice()
	{
		return userDataChoiceValue();
	}

	void AppFolders::setUserDataOverride(const QString& folder)
	{
		userDataOverrideValue() = folder;
	}

	QString AppFolders::registryKey()
	{
		return registryKeyValue().isEmpty() ? kDefaultRegistryKey : registryKeyValue();
	}

	void AppFolders::setRegistryKey(const QString& key)
	{
		registryKeyValue() = key;
	}

	QString AppFolders::registryDataFolder()
	{
#ifdef Q_OS_WIN
		// QSettings opens (and would create) the key it is made on, so it is made on the parent key, which exists, and
		// reads `<leaf>/DataFolder`: a missing leaf key stays missing.
		const QString key = registryKey();
		const qsizetype split = key.lastIndexOf(QLatin1Char('\\'));
		if (split <= 0)
			return QString();
		QSettings parent(key.left(split), QSettings::NativeFormat);
		return parent.value(key.mid(split + 1) + QLatin1Char('/') + registryValueName()).toString().trimmed();
#else
		return QString();
#endif
	}
}
