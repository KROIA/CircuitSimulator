// @file SafeWrite.h
// @brief Writing an output file over an existing one on Windows (I-015): a virus scanner or the search indexer may
// hold the file open for a moment right after it was written, so replacing it can fail once. The write is tried
// again a few times, like saveProject does (I-010).
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Diagnostic.h"
#include <QByteArray>
#include <QString>
#include <functional>

namespace CircuitSimulator
{
	// Runs `write` until it returns true: at most 5 attempts, 40, 80, 120, 160 ms apart. A folder that does not exist
	// fails at once. `write` sets `error` when it fails; the last error is kept.
	CIRCUIT_SIMULATOR_API bool retryWrite(const QString& path, const std::function<bool(Diagnostic& error)>& write, Diagnostic& error);

	// Writes `bytes` to `path` through QSaveFile (all or nothing; the old file stays on failure), with retryWrite().
	// Fails with file.writeFailed (path, reason).
	CIRCUIT_SIMULATOR_API bool writeFileBytes(const QString& path, const QByteArray& bytes, Diagnostic& error);
}
