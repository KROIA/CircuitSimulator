// @file SafeWrite.cpp
// @brief retryWrite and writeFileBytes (I-015).
#include "file/SafeWrite.h"
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>

namespace CircuitSimulator
{
	bool retryWrite(const QString& path, const std::function<bool(Diagnostic& error)>& write, Diagnostic& error)
	{
		constexpr int kAttempts = 5;
		constexpr unsigned long kRetryStepMs = 40;
		for (int attempt = 1;; ++attempt)
		{
			if (write(error))
				return true;
			if (attempt == kAttempts || !QFileInfo(path).absoluteDir().exists())
				return false;
			QThread::msleep(kRetryStepMs * attempt);
		}
	}

	bool writeFileBytes(const QString& path, const QByteArray& bytes, Diagnostic& error)
	{
		return retryWrite(
			path,
			[&path, &bytes](Diagnostic& failure) {
				QSaveFile file(path);
				if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit())
					return true;
				failure = Diagnostic();
				failure.source = Diagnostic::Source::File;
				failure.code = QStringLiteral("file.writeFailed");
				failure.arguments = QStringList{ path, file.errorString() };
				return false;
			},
			error);
	}
}
