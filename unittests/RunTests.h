// @file RunTests.h
// @brief The test runner of CoreTests and GuiTests: all test classes, or the classes named on the command line.
#pragma once

#include "UnitTest.h"
#include <QStringList>
#include <iostream>

namespace TestRunner
{
	// Runs the test classes named in `arguments` (the application's arguments without the program), e.g.
	// "TST_keyboard"; "TST_x::y" runs the whole class TST_x, as the UnitTest library runs a class's functions together.
	// Without names every class runs. Prints the results; 0 when all passed (an unknown name fails).
	inline int run(const QStringList& arguments)
	{
		QStringList only;
		for (const QString& argument : arguments)
			only.append(argument.section(QStringLiteral("::"), 0, 0));
		UnitTest::Test::TestResults results;
		if (only.isEmpty())
		{
			std::cout << "Running " << UnitTest::Test::getTests().size() << " tests...\n";
			UnitTest::Test::runAllTests(results);
		}
		else
		{
			results.name = "Selected Tests";
			for (UnitTest::Test* test : UnitTest::Test::getTests())
				if (only.removeAll(QString::fromStdString(test->getName())) > 0)
				{
					test->runTests();
					results.subResults.push_back(test->getResults());
				}
			for (const QString& unknown : only)
				std::cout << "Unknown test class: " << unknown.toStdString() << "\n";
			results.setSuccess(only.isEmpty() && !results.subResults.empty());
		}
		UnitTest::Test::printResults(results);
		return results.getSuccess() ? 0 : 1;
	}
}
