// @file TST_autosave.h
// @brief Tests of the T-054 autosave files: write gives the project copy and its metadata (no backup), leftovers
// lists only autosaves whose writer is gone, remove deletes both files; file.open {file} keeps the given file and
// ProjectSession::markModified leaves the clean state. Files in temporary folders.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_library.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <QTemporaryDir>

namespace AutosaveTestHelpers
{
	// No process has this id (Windows process ids are far smaller).
	constexpr qint64 kDeadPid = 2147483644;

	// Points the autosave folder at `directory` for one test; back to the previous one afterwards.
	struct AutosaveFolder
	{
		QString previous = CircuitSimulator::Autosave::directory();
		explicit AutosaveFolder(const QString& directory) { CircuitSimulator::Autosave::setDirectory(directory); }
		~AutosaveFolder() { CircuitSimulator::Autosave::setDirectory(previous); }
	};

	// Rewrites the pid of an autosave's metadata, as if another process had written it.
	inline bool setPid(const QUuid& id, qint64 pid)
	{
		QFile file(CircuitSimulator::Autosave::metadataFile(id));
		if (!file.open(QIODevice::ReadOnly))
			return false;
		QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
		file.close();
		json["pid"] = pid;
		if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
			return false;
		file.write(QJsonDocument(json).toJson());
		return true;
	}
}

class TST_autosave : public UnitTest::Test
{
	TEST_CLASS(TST_autosave)
public:
	TST_autosave()
		: Test("TST_autosave")
	{
		ADD_TEST(TST_autosave::writeAndRemove);
		ADD_TEST(TST_autosave::leftoversSkipLiveWriter);
		ADD_TEST(TST_autosave::openKeepsOriginalFile);
	}

private:
	// write: <id>.csim (reads back as the same project, no .bak) and <id>.json with the metadata; remove: both gone.
	TEST_FUNCTION(writeAndRemove)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AutosaveTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		AutosaveFolder folder(dir.filePath("autosave"));
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kLatchPath } }).ok);
		const Project& project = session.context().project;
		Diagnostic problem;
		TEST_ASSERT(Autosave::write(project, QStringLiteral("C:/projects/latch.csim"), QStringLiteral("latch"), problem));
		TEST_ASSERT(Autosave::write(project, QStringLiteral("C:/projects/latch.csim"), QStringLiteral("latch"), problem));	// again: no backup
		const QString file = Autosave::projectFile(project.id);
		TEST_ASSERT(QFile::exists(file));
		TEST_ASSERT(!QFile::exists(file + ".bak"));
		Project copy;
		TEST_ASSERT(loadProject(file, copy, problem));
		TEST_ASSERT(writeProject(copy) == writeProject(project));

		AutosaveEntry entry;
		TEST_ASSERT(Autosave::readEntry(Autosave::metadataFile(project.id), entry));
		TEST_COMPARE(entry.projectId, project.id);
		TEST_COMPARE(entry.file, file);
		TEST_COMPARE(entry.originalPath, QStringLiteral("C:/projects/latch.csim"));
		TEST_COMPARE(entry.title, QStringLiteral("latch"));
		TEST_ASSERT(entry.saved.isValid());
		TEST_COMPARE(entry.appVersion, QString::fromStdString(LibraryInfo::version.toString()));
		TEST_COMPARE(entry.pid, QCoreApplication::applicationPid());

		Project untitled;
		TEST_ASSERT(!Autosave::write(untitled, QString(), QString(), problem));	// no id
		Autosave::remove(project.id);
		TEST_ASSERT(!QFile::exists(file));
		TEST_ASSERT(!QFile::exists(Autosave::metadataFile(project.id)));
	}

	// This process's autosave is not a leftover; once its pid is a dead one it is. A project copy without metadata is
	// listed too.
	TEST_FUNCTION(leftoversSkipLiveWriter)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AutosaveTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		AutosaveFolder folder(dir.path());
		TEST_ASSERT(Autosave::leftovers().empty());
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const QUuid id = session.context().project.id;
		Diagnostic problem;
		TEST_ASSERT(Autosave::write(session.context().project, QString(), QStringLiteral("Untitled"), problem));
		TEST_ASSERT(Autosave::leftovers().empty());

		TEST_ASSERT(setPid(id, kDeadPid));
		std::vector<AutosaveEntry> entries = Autosave::leftovers();
		TEST_COMPARE(entries.size(), size_t(1));
		TEST_COMPARE(entries.front().projectId, id);
		TEST_ASSERT(entries.front().originalPath.isEmpty());

		TEST_ASSERT(QFile::remove(Autosave::metadataFile(id)));
		entries = Autosave::leftovers();
		TEST_COMPARE(entries.size(), size_t(1));
		TEST_COMPARE(entries.front().file, Autosave::projectFile(id));
		TEST_ASSERT(entries.front().saved.isValid());
		Autosave::remove(id);
		TEST_ASSERT(Autosave::leftovers().empty());
	}

	// file.open {path: the autosave, file: the original}: the project's file is the original; markModified makes the
	// session not clean, and a save makes it clean again.
	TEST_FUNCTION(openKeepsOriginalFile)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace AutosaveTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		AutosaveFolder folder(dir.filePath("autosave"));
		ProjectSession source;
		TEST_ASSERT(source.run(QStringLiteral("file.open"), { { "path", LibraryTestHelpers::kLatchPath } }).ok);
		Diagnostic problem;
		const QString original = dir.filePath("latch.csim");
		TEST_ASSERT(Autosave::write(source.context().project, original, QStringLiteral("latch"), problem));

		ProjectSession session;
		bool cleanSignal = true;
		QObject::connect(&session, &ProjectSession::cleanChanged, [&cleanSignal](bool clean) { cleanSignal = clean; });
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", Autosave::projectFile(source.context().project.id) }, { "file", original } }).ok);
		TEST_COMPARE(session.context().path, original);
		TEST_ASSERT(session.isClean());
		session.markModified();
		TEST_ASSERT(!session.isClean());
		TEST_ASSERT(!cleanSignal);
		TEST_ASSERT(session.run(QStringLiteral("file.save")).ok);
		TEST_ASSERT(session.isClean());
		TEST_ASSERT(QFile::exists(original));
	}
};

TEST_INSTANTIATE(TST_autosave);
