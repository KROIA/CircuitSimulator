// @file ProjectFile.h
// @brief Reads and writes project files (04-file-format): JSON layout, deterministic output, atomic save with backup.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Diagnostic.h"
#include "model/Project.h"
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <vector>

namespace CircuitSimulator
{
	// Format version this app writes (04 section 4). Older files are migrated on read, step by step (1->2, ...);
	// newer ones are refused with file.newerVersion.
	constexpr int kFormatVersion = 2;

	// Limits of untrusted files (I6, 04 section 10) for embedded resources: the decoded bytes of one resource, and the
	// width and height in pixels of an image (PNG, JPEG and GIF headers are read; other types have the byte cap only).
	constexpr qsizetype kMaxResourceBytes = 4 * 1024 * 1024;
	constexpr int kMaxImagePixels = 4096;
	// Limit of the uncompressed body of a protected (locked) block (T-085), checked before it is inflated.
	constexpr qsizetype kMaxProtectedBytes = 64 * 1024 * 1024;

	// A refused file gives one Diagnostic (source File, severity Error); arguments[0] is the position:
	// "line:column" for broken JSON, else the JSON pointer of the offending value (e.g. "/definitions/1/sheets/0/id").
	//   file.notJson       position, parser message
	//   file.wrongFormat   position, found format name
	//   file.newerVersion  position, found formatVersion, writtenBy
	//   file.invalid       position (missing or wrong value, duplicate id, broken reference)
	//   file.unsupported   position (formula as a choice value or condition, unknown enum value such as a sheet format,
	//                      tag aspects mode or ERC severity; a later milestone)
	//   file.tooLarge      position, the cap exceeded (a resource above kMaxResourceBytes or kMaxImagePixels, a
	//                      protected body above kMaxProtectedBytes)
	//   file.readFailed    path, system message
	//   file.writeFailed   path, system message
	//   file.backupFailed  backup path (nothing was saved)

	// Parses a project; on failure returns false, fills `error` and leaves `project` unchanged. A missing project id
	// stays null, so the text round-trips; loadProject assigns one. A file of an older format version is migrated on
	// its JSON first (04 section 4); `migratedFrom` (when given) gets that version on success, else 0. The wires of
	// every schematic sheet are brought into segment form after reading (normalizeWires, T-129): a polyline is accepted
	// and read as its segments.
	CIRCUIT_SIMULATOR_API bool readProject(const QByteArray& json, Project& project, Diagnostic& error, int* migratedFrom = nullptr);
	// Deterministic JSON text: sorted keys, elements sorted by id, same bytes for the same project.
	CIRCUIT_SIMULATOR_API QByteArray writeProject(const Project& project);

	// One symbol shape as the file stores it in a symbol or as a sheet graphic (04 section 2b; T-099). readShapeJson
	// refuses like readProject (file.invalid, file.unsupported) with the JSON pointer inside `json` ("/points"); a shape
	// of an unknown type reads as SymbolShape::Type::Unknown with its raw JSON.
	CIRCUIT_SIMULATOR_API bool readShapeJson(const QJsonObject& json, SymbolShape& shape, Diagnostic& error);
	CIRCUIT_SIMULATOR_API QJsonObject writeShapeJson(const SymbolShape& shape);
	// One symbol (bounds, shapes, texts) as the file stores it under a standard of `symbols` (T-106); the shapes read
	// as readShapeJson reads them. Refusals as readShapeJson, with the JSON pointer inside `json` ("/shapes/2/points").
	CIRCUIT_SIMULATOR_API bool readSymbolJson(const QJsonObject& json, Symbol& symbol, Diagnostic& error);
	CIRCUIT_SIMULATOR_API QJsonObject writeSymbolJson(const Symbol& symbol);

	// readProject of the file; a project without an id gets a new one (it stays once the project is saved).
	CIRCUIT_SIMULATOR_API bool loadProject(const QString& path, Project& project, Diagnostic& error, int* migratedFrom = nullptr);
	// A library is a project file used as a source of definitions (A10). Its id and title name it in the origin of
	// every definition embedded from it, so they must be the same on every load and machine (T-082): readProject of
	// the file (an older format is migrated in memory), then a library without an id gets libraryIdOf(path) and one
	// without a title the file's base name.
	// library.export writes both into the file.
	CIRCUIT_SIMULATOR_API bool loadLibrary(const QString& path, Project& library, Diagnostic& error);
	// The id of a library file that has none: UUID v5 of its complete base name (case-folded) under a fixed namespace,
	// e.g. "electrical-basics" for ":/library/electrical-basics.csim".
	CIRCUIT_SIMULATOR_API QUuid libraryIdOf(const QString& path);
	// The standard libraries built into the program, in Component Browser order (T-198): electrical, then logic.
	CIRCUIT_SIMULATOR_API QStringList standardLibraryPaths();
	// loadLibrary of each standard library, in that order; one that does not load is left out. The window's first
	// session libraries, and the libraries of the CLI script and test runs (I-060), so that edit.place finds every
	// standard part by id or English name there too.
	CIRCUIT_SIMULATOR_API std::vector<Project> loadStandardLibraries();
	// Atomic (QSaveFile); with `backup` the previous file is kept as `path`.bak (one generation). Autosave writes
	// without a backup.
	CIRCUIT_SIMULATOR_API bool saveProject(const QString& path, const Project& project, Diagnostic& error, bool backup = true);
}
