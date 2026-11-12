// @file ProjectLock.h
// @brief The lock file of an open project (04-file-format section 7, I1): `<file>.lock` names the user, host and
// process that hold the project open.
#pragma once

#include "CircuitSimulator_base.h"
#include <QString>

namespace CircuitSimulator
{
	// Who holds a lock. The lock file is JSON: {"host": "...", "pid": 1234, "user": "..."}.
	struct LockOwner
	{
		QString user;
		QString host;
		qint64 pid = 0;

		// The owner this process writes: the login name, the machine name and the process id.
		static LockOwner current();
	};

	// Holds `<file>.lock` while a project file is open. A lock of a live process (or of another host, or one that
	// cannot be read) is respected; a lock whose process is gone on this host is stale and taken over. Released
	// (the lock file removed) by release() and by the destructor. Not copyable.
	class CIRCUIT_SIMULATOR_API ProjectLock
	{
	public:
		enum class Status
		{
			Acquired,	// the lock file is ours (a stale one was taken over)
			Held,		// another live process holds it; see holder()
			Failed		// the lock file could not be written (read-only folder, ...)
		};

		ProjectLock() = default;
		~ProjectLock();
		ProjectLock(const ProjectLock&) = delete;
		ProjectLock& operator=(const ProjectLock&) = delete;

		static QString lockPath(const QString& file) { return file + QStringLiteral(".lock"); }
		// Reads a lock file; false when it is missing or not a lock.
		static bool readOwner(const QString& lockFile, LockOwner& owner);
		// Whether the process `pid` runs on this machine.
		static bool processAlive(qint64 pid);

		// Locks `file` (any lock held before is released first, unless it is the same file).
		Status acquire(const QString& file);
		// Removes the lock file if this object holds one.
		void release();

		bool isLocked() const { return !m_file.isEmpty(); }
		// The locked project file; empty while none.
		const QString& file() const { return m_file; }
		// After acquire() returned Held: who holds it (empty fields when the file could not be read).
		const LockOwner& holder() const { return m_holder; }

	private:
		QString m_file;
		LockOwner m_holder;
	};
}
