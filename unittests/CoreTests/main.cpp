// @file main.cpp
// @brief CoreTests: headless tests of the core library (model, file, simulation, commands).
#include "CircuitSimulator.h"
#include "tests.h"
#include <QCoreApplication>
#include <iostream>

int main(int argc, char* argv[])
{
	QCoreApplication app(argc, argv);
	CircuitSimulator::initResources();
	CircuitSimulator::LibraryInfo::printInfo();

	std::cout << "Running " << UnitTest::Test::getTests().size() << " tests...\n";
	UnitTest::Test::TestResults results;
	UnitTest::Test::runAllTests(results);
	UnitTest::Test::printResults(results);

	return results.getSuccess() ? 0 : 1;
}
