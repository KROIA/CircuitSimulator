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
					QStringLiteral("c801ccfd4548ed9018e96413c05f1deff2d0a825b9448a1464105aa2ba89a550"),		// v0.5.0
					QStringLiteral("a2ce31e05e0e28362fd6e699cb1c2f006f992d7b435d2859610baff2caaae4de"),		// v0.6.0
					QStringLiteral("5c38433bf89d94cf98e850df4a35937c17b15984fb5bcd79cf79afd70744a697") } },	// v0.7.0
				{ QStringLiteral("nested.csim"),
				  { QStringLiteral("3acccb7ccb7062d32df166e8cdc62239e22335b671b21ad7fb66b5c317a88e57"),		// v0.4.0
					QStringLiteral("1cad74b12f6594c736061f55a0a075a0cbbffd415bb2bb627523746e9392527c"),		// v0.5.0
					QStringLiteral("04f2cd8100c4b8c9e0740a11a6774e8127360439ce81400ccc2c2b61afc11c5f"),		// v0.6.0
					QStringLiteral("6352a0a22c5e0c4339e50d113d23cfdfc3e0a9219f5e6d57118e54951072c023") } },	// v0.7.0
				{ QStringLiteral("stardelta.csim"),
				  { QStringLiteral("f6ccf06cacc084701b1606cc50a4991503d5d124245b6427dcc0bf8e50872727"),		// v0.4.0
					QStringLiteral("872112fbd55a4792037a700ea558e3fbec51af529e873a2f6fa23f39daee171c"),		// v0.5.0
					QStringLiteral("3fde1ff881159deec9aed4f700919ddc6238e9b6583c8b3aafc61412018c6281"),		// v0.6.0
					QStringLiteral("74cdc019e1c2b0b25a93ac43565c4cc7770b43a0a883a0d2bf8d8433787b3ba1") } },	// v0.7.0
				{ QStringLiteral("stardelta-doc.csim"),
				  { QStringLiteral("76b59e3affb0a15bb098154ef87f8ae1e35e07430f49c1178b0ee420e12ee59a"),		// v0.4.0
					QStringLiteral("833c920fd8c183e9226cd9c88dfe48cdf684ece18d3edf1a8c2265c1743ab620"),		// v0.5.0
					QStringLiteral("14ff619452bce37a8c5bd1a8211e85bb70b4b9d127bf06d5e10fa1cc4c9acccc"),		// v0.6.0
					QStringLiteral("1341a5f6bad2f7dce24d4f09e640d4a8de7af77df65dcc2886ec2b8ffd059ec2") } },	// v0.7.0
				{ QStringLiteral("protection.csim"),
				  { QStringLiteral("0596baebf12cdac26531ae4668df18edf96ae8242df0b61f2b6f8bc51d7ef989"),		// v0.5.0
					QStringLiteral("dc3f76508ca7f0c41f2e077f8edba0429041bfd45d5427423ccf47ee33b84b2c"),		// v0.6.0
					QStringLiteral("c5fed6522a60ef73102856161d54d937c342521d758e774282a93d1663aedacd") } },	// v0.7.0
				{ QStringLiteral("measurement.csim"),
				  { QStringLiteral("e3743cd920f57395b3bffa777b0954ba22e6668f6a881dfaede62d4d06f5971f"),		// v0.5.0
					QStringLiteral("5bd460aa053cbacb618197b92c3bcfe0da745187fd863d16a4b2c05b0a01f7f6"),		// v0.6.0
					QStringLiteral("b99cf135c59e7f1c3e840700fe76c3d850fc88aaf234a0c57d060a1737a7bb0a") } },	// v0.7.0
				{ QStringLiteral("timing.csim"),
				  { QStringLiteral("ca7cd1a66feb14653bd67e8374eed4378d2d51f7eef21251da78684ecf09dbc8"),		// v0.5.0
					QStringLiteral("bd98953e113229b77c9215b35e6f5d3778d6b2d3a9215b23337b22b574d643c0"),		// v0.5.1
					QStringLiteral("461fe6478c71c40c21efe3f37ee046e38ce3895f4a7acfdcfe74da3e03da254a"),		// v0.6.0
					QStringLiteral("5aca30302421a182e6c10f27228ae833f88507dace900a121c5aa28bfd4ffedb") } },	// v0.7.0
				{ QStringLiteral("logic-contactor.csim"),
				  { QStringLiteral("4159b2987c5533569755d031569d1590c477f6bba99fc3e5815cfc6140bcefcf"),		// v0.6.0
					QStringLiteral("fff482e4e3f1cfa8cf0e48092035dd3c5338343eb1d9f08eb26defd77c56d174") } },	// v0.7.0
				{ QStringLiteral("logic-counter.csim"),
				  { QStringLiteral("8783f64934361a2be3856457f8ec9b7e3bd715a4edcbf302d7b866f1bafdd72d"),		// v0.6.0
					QStringLiteral("4f76a5442fd04aa62efc4f1537913abff1613bf915cfbb90adf0bd6b64682d0e") } },	// v0.7.0
				{ QStringLiteral("logic-gates.csim"),
				  { QStringLiteral("5e8c2afc4d4fed5b43cb36801d83412f8e75d3966f45d89759372e9cab8decbd"),		// v0.6.0
					QStringLiteral("133419bcf7755bc7b650a1c4d1e4b1656c14c1a22091bac2604e2f9b33faf222") } },	// v0.7.0
				{ QStringLiteral("logic-stardelta.csim"),
				  { QStringLiteral("bdfd44ccecc21a0e7846e132138b4bfccc59e1457beeb4ae70a3e7fdb15958b9"),		// v0.6.0
					QStringLiteral("d8512398663f6e5a9256a77a42305312bf15d3dd06acb181ddfdb261c555df06") } },	// v0.7.0
				{ QStringLiteral("logic-traffic.csim"),
				  { QStringLiteral("ff9998171e8f1e4fcd6253c383303fcd5e1e04b738382f61da8a903a7dc098d5"),		// v0.6.0
					QStringLiteral("23e1b3ffe5bbbdb82d8a53dd05918a4cfa07cde35869abd843db4dc1a0cbbe60") } },	// v0.7.0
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
