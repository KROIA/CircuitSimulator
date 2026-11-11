// @file main.cpp
// @brief CircuitSimCli: command-line front end of the library (runs without a window). Parses the arguments and
// hands them to runCli, which works through registry commands only.
#include "CircuitSimulator.h"
#include "CommandLineParser.h"
#include <QCoreApplication>
#include <QTextStream>
#include <iostream>

namespace
{
	// The value of `--name`; commas split values, so they are joined back for paths.
	QString value(const CommandLineParser::ArgumentList& arguments, const char* name)
	{
		const CommandLineParser::Argument argument = arguments.getArgument(name);	// a copy: keep it alive while reading
		QStringList parts;
		if (arguments.hasArgument(name))
			for (const std::string& part : argument.getValues())
				parts.append(QString::fromStdString(part));
		return parts.join(',');
	}
}

int main(int argc, char* argv[])
{
	QCoreApplication app(argc, argv);
	CircuitSimulator::initResources();
	CommandLineParser::Argument::setValueListSeparator(",");
	CommandLineParser::ArgumentList arguments;
	arguments.parse(argc, argv);

	if (arguments.hasArgument("version"))
	{
		std::cout << CircuitSimulator::LibraryInfo::name << " " << CircuitSimulator::LibraryInfo::version.toString() << "\n";
		return 0;
	}

	CircuitSimulator::CliOptions options;
	options.project = value(arguments, "project");
	options.stimuli = value(arguments, "stimuli");
	options.time = value(arguments, "time").toDouble();
	const QString watch = value(arguments, "signals");
	if (!watch.isEmpty())
		options.watch = watch.split(',');
	if (options.project.isEmpty())
	{
		std::cerr << "Usage: CircuitSimCli --project <file or :/resource> [--stimuli <file>] [--time <s>] [--signals <a,b,...>]\n"
					 "       CircuitSimCli --version\n";
		return 1;
	}

	QTextStream out(stdout);
	return CircuitSimulator::runCli(options, out);
}
