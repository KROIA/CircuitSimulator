// @file ProjectLock.cpp
// @brief ProjectLock: create the lock file exclusively, take over a stale one, remove it on release.
#include "file/ProjectLock.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <limits>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <signal.h>
#endif

namespace CircuitSimulator
{
	namespace
	{
		constexpr qint64 kMaxLockSize = 4096;	// a bigger file is not a lock of ours

		QString normalized(const QString& file)
		{
			return QDir::cleanPath(QFileInfo(file).absoluteFilePath());
		}

		bool sameFile(const QString& a, const QString& b)
		{
#ifdef Q_OS_WIN
			return normalized(a).compare(normalized(b), Qt::CaseInsensitive) == 0;
#else
			return normalized(a) == normalized(b);
#endif
		}

		// Creates the lock file; false when it exists or cannot be written.
		bool create(const QString& lockFile, const LockOwner& owner)
		{
			QFile file(lockFile);
			if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
				return false;
			const QJsonObject json{ { QStringLiteral("host"), owner.host }, { QStringLiteral("pid"), owner.pid }, { QStringLiteral("user"), owner.user } };
			const QByteArray text = QJsonDocument(json).toJson();
			if (file.write(text) != text.size())
			{
				file.close();
				file.remove();
				return false;
			}
			return true;
		}
	}

	LockOwner LockOwner::current()
	{
		LockOwner owner;
		owner.user = qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER"));
		owner.host = QSysInfo::machineHostName();
		owner.pid = QCoreApplication::applicationPid();
		return owner;
	}

	ProjectLock::~ProjectLock()
	{
		release();
	}

	bool ProjectLock::readOwner(const QString& lockFile, LockOwner& owner)
	{
		QFile file(lockFile);
		if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxLockSize)
			return false;
		const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
		const QJsonObject json = document.object();
		if (!json.value(QStringLiteral("pid")).isDouble() || !json.value(QStringLiteral("host")).isString())
			return false;
		owner.host = json.value(QStringLiteral("host")).toString();
		owner.user = json.value(QStringLiteral("user")).toString();
		owner.pid = json.value(QStringLiteral("pid")).toInteger();
		return true;
	}

	bool ProjectLock::processAlive(qint64 pid)
	{
		if (pid <= 0)
			return false;
#ifdef Q_OS_WIN
		if (pid > qint64(std::numeric_limits<DWORD>::max()))
			return false;
		HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
		if (!process)
			return GetLastError() == ERROR_ACCESS_DENIED;	// it exists, but belongs to someone else
		DWORD exitCode = 0;
		const bool running = GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE;
		CloseHandle(process);
		return running;
#else
		return kill(pid_t(pid), 0) == 0 || errno == EPERM;
#endif
	}

	ProjectLock::Status ProjectLock::acquire(const QString& file)
	{
		m_holder = LockOwner();
		if (isLocked() && sameFile(m_file, file))
			return Status::Acquired;

		const QString lockFile = lockPath(file);
		const LockOwner self = LockOwner::current();
		bool created = create(lockFile, self);
		if (!created && QFileInfo::exists(lockFile))
		{
			LockOwner owner;
			if (!readOwner(lockFile, owner))
				return Status::Held;	// being written, or not ours to judge: respect it
			const bool stale = owner.host.compare(self.host, Qt::CaseInsensitive) == 0 && !processAlive(owner.pid);
			if (!stale)
			{
				m_holder = owner;
				return Status::Held;
			}
			created = QFile::remove(lockFile) && create(lockFile, self);
		}
		if (!created)
			return Status::Failed;
		release();
		m_file = file;
		return Status::Acquired;
	}

	void ProjectLock::release()
	{
		if (!isLocked())
			return;
		// Only our own lock is removed (a lock taken over by someone else after ours went stale stays).
		LockOwner owner;
		const LockOwner self = LockOwner::current();
		const QString lockFile = lockPath(m_file);
		if (readOwner(lockFile, owner) && owner.pid == self.pid && owner.host.compare(self.host, Qt::CaseInsensitive) == 0)
			QFile::remove(lockFile);
		m_file.clear();
	}
}
