// @file TST_fileCommands.h
// @brief Tests of the T-053 file commands and the lock file: file.new, file.close and file.saveAs reset or clean the
// session, file.open {untitled} keeps no file, and ProjectLock acquires, respects a live lock and takes over a
// stale one. Files in temporary folders.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include "tests/TST_projectSession.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <QTemporaryDir>

namespace FileCommandsTestHelpers
{
	// Writes a lock file as another process would.
	inline bool writeLock(const QString& lockFile, const QString& host, qint64 pid, const QString& user)
	{
		QFile file(lockFile);
		if (!file.open(QIODevice::WriteOnly))
			return false;
		file.write(QJsonDocument(QJsonObject{ { "host", host }, { "pid", pid }, { "user", user } }).toJson());
		return true;
	}

	// No process has this id (Windows process ids are far smaller).
	constexpr qint64 kDeadPid = 2147483644;
}

class TST_fileCommands : public UnitTest::Test
{
	TEST_CLASS(TST_fileCommands)
public:
	TST_fileCommands()
		: Test("TST_fileCommands")
	{
		ADD_TEST(TST_fileCommands::newProjectResetsUndo);
		ADD_TEST(TST_fileCommands::closeLeavesNoProject);
		ADD_TEST(TST_fileCommands::untitledOpenAndSaveAs);
		ADD_TEST(TST_fileCommands::lockAcquireAndRelease);
		ADD_TEST(TST_fileCommands::liveLockRespected);
		ADD_TEST(TST_fileCommands::staleLockTakenOver);
	}

private:
	// file.new: a root block with one sheet, a fresh id, no file; the undo stack is cleared and clean; it saves and
	// reads back.
	TEST_FUNCTION(newProjectResetsUndo)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectSessionTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		const QUuid latchId = session.context().project.id;
		TEST_ASSERT(placeLamp(session, 40));
		TEST_ASSERT(!session.isClean());
		TEST_ASSERT(session.undoStack().count() > 0);

		QList<QUuid> changed;
		QObject::connect(&session, &ProjectSession::documentChanged, [&changed](const QList<QUuid>& definitions) { changed = definitions; });
		TEST_ASSERT(session.run(QStringLiteral("file.new")).ok);
		const CommandContext& context = session.context();
		TEST_ASSERT(session.isClean());
		TEST_COMPARE(session.undoStack().count(), 0);
		TEST_ASSERT(!context.project.id.isNull() && context.project.id != latchId);
		TEST_ASSERT(context.path.isEmpty());
		TEST_COMPARE(context.project.definitions().size(), size_t(1));
		const Definition* root = context.project.definition(context.project.root);
		TEST_ASSERT(root && root->kind() == Definition::Kind::Block);
		TEST_ASSERT(root && root->sheets().size() == 1);
		TEST_ASSERT(context.block == context.project.root && context.sheet != 0);
		TEST_COMPARE(changed.size(), 1);

		const QString path = dir.filePath("new.csim");
		TEST_ASSERT(session.run(QStringLiteral("file.save"), { { "path", path } }).ok);
		Project loaded;
		Diagnostic problem;
		TEST_ASSERT(loadProject(path, loaded, problem));
		TEST_COMPARE(loaded.root, context.project.root);
	}

	// file.close: no project, clean, edit commands and saving refused.
	TEST_FUNCTION(closeLeavesNoProject)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectSessionTestHelpers;

		ProjectSession session;
		TEST_ASSERT(!session.isEnabled(QStringLiteral("file.close")));
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath } }).ok);
		TEST_ASSERT(placeLamp(session, 40));
		TEST_ASSERT(session.run(QStringLiteral("file.close")).ok);
		TEST_ASSERT(session.isClean());
		TEST_COMPARE(session.undoStack().count(), 0);
		TEST_ASSERT(session.context().project.root.isNull());
		TEST_ASSERT(session.context().path.isEmpty());
		TEST_ASSERT(!session.isEnabled(QStringLiteral("file.close")));
		TEST_ASSERT(!session.run(QStringLiteral("file.save")).ok);
	}

	// file.open {untitled}: the project has no file, so file.save without a path fails; file.saveAs needs a path,
	// marks the session clean and makes it the project's file.
	TEST_FUNCTION(untitledOpenAndSaveAs)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ProjectSessionTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		ProjectSession session;
		TEST_ASSERT(session.run(QStringLiteral("file.open"), { { "path", kLatchPath }, { "untitled", true } }).ok);
		TEST_ASSERT(session.context().path.isEmpty());
		TEST_ASSERT(!session.context().project.id.isNull());
		TEST_COMPARE(CommandTestHelpers::firstCode(session.run(QStringLiteral("file.save"))), QString("file.noPath"));
		TEST_COMPARE(CommandTestHelpers::firstCode(session.run(QStringLiteral("file.saveAs"))), QString("command.missingArgument"));

		TEST_ASSERT(placeLamp(session, 40));
		TEST_ASSERT(!session.isClean());
		const QString path = dir.filePath("copy.csim");
		TEST_ASSERT(session.run(QStringLiteral("file.saveAs"), { { "path", path } }).ok);
		TEST_ASSERT(session.isClean());
		TEST_COMPARE(session.context().path, path);
		TEST_ASSERT(QFile::exists(path));
		TEST_ASSERT(session.context().project.properties.modified.isValid());
	}

	// acquire writes <file>.lock with user, host and pid; acquiring again is a no-op; release removes it.
	TEST_FUNCTION(lockAcquireAndRelease)
	{
		TEST_START;
		using namespace CircuitSimulator;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString file = dir.filePath("a.csim");
		const QString lockFile = ProjectLock::lockPath(file);
		TEST_COMPARE(lockFile, file + ".lock");
		{
			ProjectLock lock;
			TEST_ASSERT(lock.acquire(file) == ProjectLock::Status::Acquired);
			TEST_ASSERT(lock.isLocked());
			LockOwner owner;
			TEST_ASSERT(ProjectLock::readOwner(lockFile, owner));
			TEST_COMPARE(owner.pid, QCoreApplication::applicationPid());
			TEST_COMPARE(owner.host, QSysInfo::machineHostName());
			TEST_COMPARE(owner.user, LockOwner::current().user);
			TEST_ASSERT(lock.acquire(file) == ProjectLock::Status::Acquired);

			// Locking another file releases the first.
			const QString other = dir.filePath("b.csim");
			TEST_ASSERT(lock.acquire(other) == ProjectLock::Status::Acquired);
			TEST_ASSERT(!QFile::exists(lockFile));
			TEST_ASSERT(QFile::exists(ProjectLock::lockPath(other)));
			lock.release();
			TEST_ASSERT(!QFile::exists(ProjectLock::lockPath(other)));
			TEST_ASSERT(!lock.isLocked());

			TEST_ASSERT(lock.acquire(file) == ProjectLock::Status::Acquired);
		}
		TEST_ASSERT_M(!QFile::exists(lockFile), "the destructor removes the lock");
		TEST_ASSERT(ProjectLock::processAlive(QCoreApplication::applicationPid()));
		TEST_ASSERT(!ProjectLock::processAlive(FileCommandsTestHelpers::kDeadPid));
	}

	// A lock of a live process (this one: a second window) or of another host is respected and left alone; an
	// unreadable lock as well.
	TEST_FUNCTION(liveLockRespected)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileCommandsTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString file = dir.filePath("a.csim");
		const QString lockFile = ProjectLock::lockPath(file);

		ProjectLock first;
		TEST_ASSERT(first.acquire(file) == ProjectLock::Status::Acquired);
		{
			ProjectLock second;
			TEST_ASSERT(second.acquire(file) == ProjectLock::Status::Held);
			TEST_ASSERT(!second.isLocked());
			TEST_COMPARE(second.holder().pid, QCoreApplication::applicationPid());
		}
		TEST_ASSERT_M(QFile::exists(lockFile), "a refused lock does not remove the holder's file");
		first.release();

		TEST_ASSERT(writeLock(lockFile, "OTHER-PC", kDeadPid, "someone"));
		ProjectLock lock;
		TEST_ASSERT(lock.acquire(file) == ProjectLock::Status::Held);
		TEST_COMPARE(lock.holder().host, QString("OTHER-PC"));
		TEST_COMPARE(lock.holder().user, QString("someone"));

		QFile garbage(lockFile);
		TEST_ASSERT(garbage.open(QIODevice::WriteOnly | QIODevice::Truncate));
		garbage.write("not a lock");
		garbage.close();
		TEST_ASSERT(lock.acquire(file) == ProjectLock::Status::Held);
		TEST_ASSERT(QFile::exists(lockFile));
	}

	// A lock of a process that is gone on this host is stale: it is taken over and rewritten with this process.
	TEST_FUNCTION(staleLockTakenOver)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FileCommandsTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString file = dir.filePath("a.csim");
		const QString lockFile = ProjectLock::lockPath(file);
		TEST_ASSERT(writeLock(lockFile, QSysInfo::machineHostName(), kDeadPid, "crashed"));

		ProjectLock lock;
		TEST_ASSERT(lock.acquire(file) == ProjectLock::Status::Acquired);
		LockOwner owner;
		TEST_ASSERT(ProjectLock::readOwner(lockFile, owner));
		TEST_COMPARE(owner.pid, QCoreApplication::applicationPid());
		lock.release();
		TEST_ASSERT(!QFile::exists(lockFile));
	}
};

TEST_INSTANTIATE(TST_fileCommands);
