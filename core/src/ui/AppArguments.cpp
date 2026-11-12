// @file AppArguments.cpp
// @brief AppArguments: the options through CommandLineParser, the project as the first free argument (T-062).
#include "ui/AppArguments.h"
#include "CommandLineParser.h"
#include <string>
#include <vector>

namespace CircuitSimulator
{
	AppArguments AppArguments::parse(const QStringList& arguments)
	{
		// CommandLineParser reads argc/argv; UTF-8 keeps any path intact on the way through.
		std::vector<std::string> texts;
		for (const QString& argument : arguments)
			texts.push_back(argument.toStdString());
		std::vector<char*> argv;
		for (std::string& text : texts)
			argv.push_back(text.data());
		CommandLineParser::ArgumentList options;
		options.parse(int(argv.size()), argv.data());

		AppArguments result;
		if (options.hasArgument("profile"))
		{
			// A copy: keep it alive while reading. The parser splits values at its separator, so join them back.
			const CommandLineParser::Argument profile = options.getArgument("profile");
			QStringList parts;
			for (const std::string& part : profile.getValues())
				parts.append(QString::fromStdString(part));
			result.profile = parts.join(QString::fromStdString(CommandLineParser::Argument::getValueListSeparator()));
		}

		// Flags take no value. CommandLineParser drops an argument without a value and would take the project as a
		// flag's value, so the flags are read here.
		const auto isOption = [](const QString& argument) { return argument.startsWith(QLatin1Char('-')); };
		const auto isFlag = [](const QString& argument, const QString& name)
		{
			QString bare = argument;
			while (bare.startsWith(QLatin1Char('-')))
				bare.remove(0, 1);
			return bare == name;
		};
		for (qsizetype i = 1; i < arguments.size(); ++i)
		{
			const QString& argument = arguments.at(i);
			if (!isOption(argument))
			{
				if (result.project.isEmpty())
					result.project = argument;
				continue;
			}
			if (isFlag(argument, QStringLiteral("run")))
			{
				result.run = true;
				continue;
			}
			if (!argument.contains(QLatin1Char('=')) && i + 1 < arguments.size() && !isOption(arguments.at(i + 1)))
				++i;	// the option's value
		}
		return result;
	}
}
