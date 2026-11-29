// @file main.cpp
// @brief CircuitSim: the window app. Creates the application and the main window from the library; a project path
// given as the first argument is opened through the file workflow (save prompt, lock, errors in a message box).
// At start (T-054): the crash handler (Windows) writes crash dumps to `<app data>/crashes`, the log goes to
// `<app data>/logs/CircuitSim.log` (the previous run's log is kept as CircuitSim.previous.log), and once the window
// shows, autosaves left by a crash are offered for recovery. `<app data>` is AppFolders::dataDirectory(): the
// executable's folder in portable mode (T-057).
// Command line (T-062): `CircuitSim [--profile <file.prof>] [--run] [<project>]`. `--profile` records an easy_profiler
// capture from the start to the exit and writes it to the file; only the profile build (CircuitSim_profile) records,
// the other builds say so on stderr and ignore the option. `--run` starts the simulation once the project has opened,
// through the command registry (sim.start) as the ribbon does; in every build.
// Console (T-214): the Release build is a GUI program without a console window of its own (WIN32_EXECUTABLE), the
// Debug build keeps its console. Started from a terminal, the Release build attaches to that terminal's console, so
// the notes of the command line options still show there; each note goes to the log too.
// Style (T-214): Fusion in light and dark (AppTheme::useFusionStyle), set right after the application exists.
#include "CircuitSimulator.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <cstdio>
#include <iostream>
#include <memory>
#include <string>

#if LOGGER_LIBRARY_AVAILABLE == 1
#include "FilePlotter.h"
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "CrashReport.h"
#include <windows.h>
#endif

namespace
{
	// A GUI program (the Release build) has no console: when its parent has one (started from a terminal), the
	// standard streams that were not handed over (redirected) are opened on that console. Nothing in the Debug build,
	// whose console the streams already have, nor when they are redirected to a file or a pipe.
	void attachParentConsole()
	{
#ifdef Q_OS_WIN
		const auto missing = [](DWORD id)
		{
			const HANDLE handle = GetStdHandle(id);
			return handle == nullptr || handle == INVALID_HANDLE_VALUE;
		};
		const bool out = missing(STD_OUTPUT_HANDLE);
		const bool err = missing(STD_ERROR_HANDLE);
		if ((!out && !err) || !AttachConsole(ATTACH_PARENT_PROCESS))
			return;
		FILE* stream = nullptr;
		if (out && freopen_s(&stream, "CONOUT$", "w", stdout) == 0)
			std::cout.clear();
		if (err && freopen_s(&stream, "CONOUT$", "w", stderr) == 0)
			std::cerr.clear();
#endif
	}

	// A note of the command line: on stderr (`error`) or stdout, and in the log.
	void note(const std::string& text, bool error)
	{
		(error ? std::cerr : std::cout) << "CircuitSim: " << text << std::endl;
#if LOGGER_LIBRARY_AVAILABLE == 1
		if (error)
			CircuitSimulator::Logger::logWarning(text);
		else
			CircuitSimulator::Logger::logInfo(text);
#endif
	}
}

int main(int argc, char* argv[])
{
	attachParentConsole();
	// The interface scale and the language are application settings, applied at the start: QT_SCALE_FACTOR must be
	// set before the GUI application exists, and the translators before the first text is made. The settings
	// folder depends on the application (the portable marker next to the exe), so a core application exists just
	// for reading them.
	int percent = 100;
	QString language;
	{
		QCoreApplication probe(argc, argv);
		const CircuitSimulator::AppSettingsStore settings(CircuitSimulator::AppSettingsStore::directory());
		percent = settings.uiScalePercent();
		language = settings.language();
	}
	if (percent != 100 && !qEnvironmentVariableIsSet("QT_SCALE_FACTOR"))
		qputenv("QT_SCALE_FACTOR", QByteArray::number(percent / 100.0));

	QApplication app(argc, argv);
	CircuitSimulator::AppTheme::useFusionStyle();	// before the first widget; the window's AppTheme sets the palette
	CircuitSimulator::initResources();
	CircuitSimulator::installTranslators(language);	// before the settings store and the window make their texts

	// The capture starts before the window exists, so the startup is in it too.
	const CircuitSimulator::AppArguments arguments = CircuitSimulator::AppArguments::parse(QApplication::arguments());
	const QString profile = arguments.profile.isEmpty() ? QString() : QFileInfo(arguments.profile).absoluteFilePath();
#ifdef CS_PROFILING
	if (!profile.isEmpty())
	{
		CS_PROFILING_THREAD("Main");
		CircuitSimulator::Profiler::start();
	}
#endif

	const QDir appData(CircuitSimulator::AppFolders::dataDirectory());
	const std::string version = CircuitSimulator::LibraryInfo::versionText();

#ifdef Q_OS_WIN
	const QString crashes = appData.filePath(QStringLiteral("crashes"));
	QDir().mkpath(crashes);
	CrashReport::ExceptionHandler::setup(QDir::toNativeSeparators(crashes).toStdString());
	CrashReport::ExceptionHandler::setApplicationInfo("CircuitSim", version);
#endif

#if LOGGER_LIBRARY_AVAILABLE == 1
	// The log file is rewritten at each start: keep the previous run's (a crash's) log next to it.
	const QString logs = appData.filePath(QStringLiteral("logs"));
	QDir().mkpath(logs);
	const QString logFile = QDir(logs).filePath(QStringLiteral("CircuitSim.log"));
	const QString previousLog = QDir(logs).filePath(QStringLiteral("CircuitSim.previous.log"));
	if (QFile::exists(logFile))
	{
		QFile::remove(previousLog);
		QFile::rename(logFile, previousLog);
	}
	const auto logPlotter = std::make_unique<Log::FilePlotter>(QDir::toNativeSeparators(logFile).toStdString());
	CircuitSimulator::Logger::logInfo("CircuitSim " + version + " started");
#endif
#ifndef CS_PROFILING
	if (!profile.isEmpty())	// after the log is set up, so the note is in it
		note("--profile ignored, profiling is not compiled into this build (use CircuitSim_profile)", true);
#endif

	// T-168, I-053: syncs the example projects in <data folder>/Examples (new and updated examples; the user's changes
	// are kept). The settings store applies the data folder chosen in Settings.
	CircuitSimulator::AppSettingsStore::instance();
	CircuitSimulator::AppFolders::provideExamples();

	CircuitSimulator::MainWindow window;
	window.restoreLayout();
	window.show();
	// After the window shows: first the recovery of a crash's autosaves, then the project of the command line (its
	// save prompt protects a restored project).
	QTimer::singleShot(0, &window, [&window, project = arguments.project, run = arguments.run]() {
		window.offerRecovery();
		const bool opened = !project.isEmpty() && window.openProject(project);
		if (run && opened)
			window.actionHub().run(QStringLiteral("sim.start"));	// a failure shows as any failed command does
		else if (run)
			note("--run ignored, no project was opened", true);
	});
	const int result = app.exec();
#ifdef CS_PROFILING
	if (!profile.isEmpty())
	{
		QDir().mkpath(QFileInfo(profile).absolutePath());
		CircuitSimulator::Profiler::stop(QFile::encodeName(QDir::toNativeSeparators(profile)).constData());
		note("profile written to " + QDir::toNativeSeparators(profile).toStdString(), false);
	}
#endif
#if LOGGER_LIBRARY_AVAILABLE == 1
	CircuitSimulator::Logger::logInfo("CircuitSim exited with code " + std::to_string(result));
#endif
	return result;
}
