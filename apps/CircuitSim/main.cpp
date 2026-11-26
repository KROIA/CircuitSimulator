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
#include "CircuitSimulator.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <iostream>
#include <memory>

#if LOGGER_LIBRARY_AVAILABLE == 1
#include "FilePlotter.h"
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "CrashReport.h"
#endif

int main(int argc, char* argv[])
{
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
#else
	if (!profile.isEmpty())
		std::cerr << "CircuitSim: --profile ignored, profiling is not compiled into this build (use CircuitSim_profile)\n";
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
			std::cerr << "CircuitSim: --run ignored, no project was opened\n";
	});
	const int result = app.exec();
#ifdef CS_PROFILING
	if (!profile.isEmpty())
	{
		QDir().mkpath(QFileInfo(profile).absolutePath());
		CircuitSimulator::Profiler::stop(QFile::encodeName(QDir::toNativeSeparators(profile)).constData());
		std::cout << "CircuitSim: profile written to " << QDir::toNativeSeparators(profile).toStdString() << "\n";
	}
#endif
#if LOGGER_LIBRARY_AVAILABLE == 1
	CircuitSimulator::Logger::logInfo("CircuitSim exited with code " + std::to_string(result));
#endif
	return result;
}
