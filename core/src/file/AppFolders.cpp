// @file AppFolders.cpp
// @brief AppFolders: portable marker next to the executable, else the user folders; the user data folder (T-147) and its examples (T-168; synced on every start, I-053).
#include "file/AppFolders.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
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

		QString sha256(const QByteArray& content)
		{
			return QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
		}

		// SHA-256 of every example version a release copied into the Examples folders (the resource bytes, LF line
		// ends; the installers up to v0.5.1 copied the same files, since T-222 only the app copies them). provideExamples() first shipped in v0.4.0, so a folder without a
		// manifest holds these versions unless the user changed them. Add a release's hashes when its examples change.
		QStringList knownExampleHashes(const QString& name)
		{
			static const QHash<QString, QStringList> known{
				{ QStringLiteral("latch.csim"),
				  { QStringLiteral("65fe79586ff985b2888624884d876ea87d9bd010765e2439045001ffa57b9c66"),		// v0.4.0
					QStringLiteral("c801ccfd4548ed9018e96413c05f1deff2d0a825b9448a1464105aa2ba89a550") } },	// v0.5.0
				{ QStringLiteral("nested.csim"),
				  { QStringLiteral("3acccb7ccb7062d32df166e8cdc62239e22335b671b21ad7fb66b5c317a88e57"),		// v0.4.0
					QStringLiteral("1cad74b12f6594c736061f55a0a075a0cbbffd415bb2bb627523746e9392527c") } },	// v0.5.0
				{ QStringLiteral("stardelta.csim"),
				  { QStringLiteral("f6ccf06cacc084701b1606cc50a4991503d5d124245b6427dcc0bf8e50872727"),		// v0.4.0
					QStringLiteral("872112fbd55a4792037a700ea558e3fbec51af529e873a2f6fa23f39daee171c") } },	// v0.5.0
				{ QStringLiteral("stardelta-doc.csim"),
				  { QStringLiteral("76b59e3affb0a15bb098154ef87f8ae1e35e07430f49c1178b0ee420e12ee59a"),		// v0.4.0
					QStringLiteral("833c920fd8c183e9226cd9c88dfe48cdf684ece18d3edf1a8c2265c1743ab620") } },	// v0.5.0
				{ QStringLiteral("protection.csim"),
				  { QStringLiteral("0596baebf12cdac26531ae4668df18edf96ae8242df0b61f2b6f8bc51d7ef989") } },	// v0.5.0
				{ QStringLiteral("measurement.csim"),
				  { QStringLiteral("e3743cd920f57395b3bffa777b0954ba22e6668f6a881dfaede62d4d06f5971f") } },	// v0.5.0
				{ QStringLiteral("timing.csim"),
				  { QStringLiteral("ca7cd1a66feb14653bd67e8374eed4378d2d51f7eef21251da78684ecf09dbc8"),		// v0.5.0
					QStringLiteral("bd98953e113229b77c9215b35e6f5d3778d6b2d3a9215b23337b22b574d643c0") } },	// v0.5.1
			};
			return known.value(name);
		}

		// Writes or replaces an example copy as a new, writable file (a resource and a read-only template are not).
		bool writeExample(const QString& path, const QByteArray& content)
		{
			QSaveFile file(path);
			return file.open(QIODevice::WriteOnly) && file.write(content) == content.size() && file.commit();
		}

		// The manifest's files: name -> SHA-256 of the version last copied (empty: the user's own version). Empty when
		// the manifest is missing or unreadable.
		QJsonObject readManifest(const QString& path)
		{
			QFile file(path);
			if (!file.open(QIODevice::ReadOnly))
				return QJsonObject();
			return QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("files")).toObject();
		}

		void writeManifest(const QString& path, const QJsonObject& files)
		{
			QJsonObject root;
			root.insert(QStringLiteral("version"), 1);
			root.insert(QStringLiteral("files"), files);
			const QByteArray content = QJsonDocument(root).toJson(QJsonDocument::Indented);
			QSaveFile file(path);
			if (file.open(QIODevice::WriteOnly) && file.write(content) == content.size())
				file.commit();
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
		const QDir examples(examplesDirectory());
		if (!examples.exists() && !QDir().mkpath(examples.path()))
			return 0;
		const QStringList filter{ QStringLiteral("*.csim") };
		const QDir::Filters files = QDir::Files | QDir::Readable;
		QFileInfoList sources;
		const QString shared = sharedExamplesDirectory();
		if (!shared.isEmpty())
			sources = QDir(shared).entryInfoList(filter, files, QDir::Name);
		if (sources.isEmpty())
			sources = QDir(QStringLiteral(":/examples")).entryInfoList(filter, files, QDir::Name);

		const QString manifestPath = examples.filePath(examplesManifest());
		const QJsonObject before = readManifest(manifestPath);
		QJsonObject manifest = before;
		int changed = 0;
		for (const QFileInfo& source : sources)
		{
			const QString name = source.fileName();
			QFile sourceFile(source.absoluteFilePath());
			if (!sourceFile.open(QIODevice::ReadOnly))
				continue;
			const QByteArray content = sourceFile.readAll();
			const QString shipped = sha256(content);
			const QString target = examples.filePath(name);
			const bool recorded = manifest.contains(name);
			if (!QFileInfo::exists(target))
			{
				// Recorded but gone: the user deleted it, it does not come back.
				if (!recorded && writeExample(target, content))
				{
					manifest.insert(name, shipped);
					++changed;
				}
				continue;
			}
			QFile targetFile(target);
			if (!targetFile.open(QIODevice::ReadOnly))
				continue;
			const QString onDisk = sha256(targetFile.readAll());
			targetFile.close();
			if (onDisk == shipped)
			{
				manifest.insert(name, shipped);	// already this version (also when the installer copied it)
				continue;
			}
			// Unchanged by the user: the version last copied, or one a release shipped (a folder without a manifest).
			if ((recorded && manifest.value(name).toString() == onDisk) || knownExampleHashes(name).contains(onDisk))
			{
				if (writeExample(target, content))
				{
					manifest.insert(name, shipped);
					++changed;
				}
			}
			else if (!recorded)
				manifest.insert(name, QString());	// the user's own version: never replaced, not restored when deleted
		}
		if (manifest != before || !QFileInfo::exists(manifestPath))
			writeManifest(manifestPath, manifest);
		return changed;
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
