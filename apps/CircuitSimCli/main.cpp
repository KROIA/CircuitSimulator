// @file main.cpp
// @brief CircuitSimCli: command-line front end of the library (runs without a window).
#include "CircuitSimulator.h"
#include "CommandLineParser.h"
#include <QCoreApplication>
#include <iostream>

int main(int argc, char* argv[])
{
	QCoreApplication app(argc, argv);
	CommandLineParser::ArgumentList arguments;
	arguments.parse(argc, argv);

	if (arguments.hasArgument("version"))
	{
		std::cout << CircuitSimulator::LibraryInfo::name << " " << CircuitSimulator::LibraryInfo::version.toString() << "\n";
		return 0;
	}

	std::cerr << "Usage: CircuitSimCli --version\n";
	return 1;
}
