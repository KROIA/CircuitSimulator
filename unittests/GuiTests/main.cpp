// @file main.cpp
// @brief GuiTests: UnitTest::Gui tests of the window app (06-ui-layout, section 5).
#include "CircuitSimulator.h"
#include "tests.h"
#include "../RunTests.h"
#include <QApplication>
#include <QDir>
#include <QTemporaryDir>

int main(int argc, char* argv[])
{
	QApplication app(argc, argv);
	CircuitSimulator::initResources();
	CircuitSimulator::AppTheme::useAppIcon();	// as CircuitSim's main() (T-217)
	CircuitSimulator::LibraryInfo::printInfo();
	// Opened files go to the recent files, autosaves to the app data: keep both out of the user's folders.
	QTemporaryDir settings;
	CircuitSimulator::FileWorkflow::setSettingsDirectory(settings.path());
	CircuitSimulator::Autosave::setDirectory(QDir(settings.path()).filePath(QStringLiteral("autosave")));
	// The user data folder (T-147; dialogs' start folder, Open Example) too: never the real Documents folder.
	CircuitSimulator::AppFolders::setUserDataOverride(QDir(settings.path()).filePath(QStringLiteral("data")));

	return TestRunner::run(app.arguments().mid(1));	// optional: test classes to run, e.g. TST_keyboard
}
