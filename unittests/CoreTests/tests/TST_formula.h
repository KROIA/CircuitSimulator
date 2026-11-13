// @file TST_formula.h
// @brief Tests of the parameter formula language (T-071, A9, 02 section 3): parser and evaluator tables (precedence,
// SI prefixes, decimal comma, unary minus, parentheses), syntax errors with their position, division by zero, unknown
// names, and deep or long formulas.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include <cmath>

namespace FormulaTestHelpers
{
	using namespace CircuitSimulator;

	// Names known to the evaluator tables.
	inline std::optional<double> knownName(const QString& name)
	{
		if (name == QLatin1String("a"))
			return 2.0;
		if (name == QLatin1String("b"))
			return 3.0;
		if (name == QLatin1String("delay_2"))
			return 0.5;
		return std::nullopt;
	}

	inline std::string describe(const FormulaError& error)
	{
		return "kind " + std::to_string(int(error.kind)) + " at " + std::to_string(error.position) + " '" + error.text.toStdString() + "'";
	}
}

class TST_formula : public UnitTest::Test
{
	TEST_CLASS(TST_formula)
public:
	TST_formula()
		: Test("TST_formula")
	{
		ADD_TEST(TST_formula::evaluatorTable);
		ADD_TEST(TST_formula::syntaxErrorTable);
		ADD_TEST(TST_formula::evaluationErrors);
		ADD_TEST(TST_formula::namesAndTree);
		ADD_TEST(TST_formula::deepAndLongFormulas);
	}

private:
	// Each formula gives its value: precedence and associativity, SI prefixes, decimal point and comma, exponent,
	// unary minus, parentheses, spaces and names.
	TEST_FUNCTION(evaluatorTable)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FormulaTestHelpers;

		const std::vector<std::pair<const char*, double>> table = {
			{ "42", 42.0 },
			{ "1+2*3", 7.0 },
			{ "(1+2)*3", 9.0 },
			{ "2*3+1", 7.0 },
			{ "10-4-3", 3.0 },		// left associative
			{ "8/4/2", 1.0 },
			{ "2*3/4", 1.5 },
			{ "4.7k*2", 9400.0 },
			{ "4,7k", 4700.0 },		// decimal comma
			{ "4.7k", 4700.0 },
			{ "1,5 + 0.5", 2.0 },
			{ ".5", 0.5 },
			{ "100m", 0.1 },
			{ "2.2u", 2.2e-6 },
			{ "3n", 3e-9 },
			{ "10p", 1e-11 },
			{ "1M", 1e6 },
			{ "1G", 1e9 },
			{ "1e3", 1000.0 },
			{ "2.5E-3", 0.0025 },
			{ "1e3k", 1e6 },
			{ "-3", -3.0 },
			{ "-3+5", 2.0 },
			{ "--2", 2.0 },
			{ "2*-3", -6.0 },
			{ "-(2+3)*2", -10.0 },
			{ "-2*-2", 4.0 },
			{ "((((7))))", 7.0 },
			{ "  a * ( b + 1 )  ", 8.0 },
			{ "a*2+b", 7.0 },
			{ "delay_2*4", 2.0 },
			{ "a/b*b", 2.0 },
			{ "0/5", 0.0 },
		};
		std::string problems;
		for (const auto& [text, expected] : table)
		{
			FormulaError error;
			const std::optional<double> value = evaluateFormula(QString::fromUtf8(text), knownName, &error);
			if (!value || std::abs(*value - expected) > 1e-12 * std::max(1.0, std::abs(expected)))
				problems += std::string("\n  ") + text + ": " + (value ? std::to_string(*value) : describe(error));
		}
		TEST_ASSERT_M(problems.empty(), "wrong value:" + problems);
		const std::optional<double> micro = evaluateFormula(QStringLiteral("1") + QChar(0x00B5), knownName);	// micro sign
		TEST_ASSERT(micro && std::abs(*micro - 1e-6) < 1e-18);
	}

	// A syntax error names the position (0-based in the text) and the offending token; empty at the end.
	TEST_FUNCTION(syntaxErrorTable)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FormulaTestHelpers;

		struct Row
		{
			const char* text;
			int position;
			const char* token;
		};
		const std::vector<Row> table = {
			{ "", 0, "" },
			{ "   ", 3, "" },
			{ "1+", 2, "" },
			{ "4.7k*", 5, "" },
			{ "(1+2", 4, "" },
			{ "1+2)", 3, ")" },
			{ ")", 0, ")" },
			{ "()", 1, ")" },
			{ "1+*2", 2, "*" },
			{ "1 2", 2, "2" },
			{ "a b", 2, "b" },
			{ "2(3)", 1, "(" },
			{ "2ms", 1, "ms" },		// no units
			{ "2mm", 1, "mm" },
			{ "3x", 1, "x" },
			{ "1.2.3", 3, "." },
			{ "4,7,1", 3, "," },
			{ "1.", 1, "." },
			{ ",5", 0, "," },
			{ "1 $ 2", 2, "$" },
			{ "+1", 0, "+" },		// no unary plus
			{ "a^2", 1, "^" },
		};
		std::string problems;
		for (const Row& row : table)
		{
			FormulaError error;
			const std::optional<FormulaExpression> parsed = FormulaExpression::parse(QString::fromUtf8(row.text), &error);
			if (parsed || error.kind != FormulaError::Kind::Syntax || error.position != row.position || error.text != QString::fromUtf8(row.token))
				problems += std::string("\n  '") + row.text + "': " + (parsed ? "parsed" : describe(error));
		}
		TEST_ASSERT_M(problems.empty(), "wrong syntax error:" + problems);
	}

	// Division by zero is an error at the '/', never inf; overflow is NotFinite; the first unknown name (left to
	// right) is named with its position; a missing resolver knows no name.
	TEST_FUNCTION(evaluationErrors)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace FormulaTestHelpers;

		FormulaError error;
		TEST_ASSERT(!evaluateFormula("1/0", knownName, &error));
		TEST_ASSERT_M(error.kind == FormulaError::Kind::DivisionByZero && error.position == 1, describe(error));
		TEST_ASSERT(!evaluateFormula("a + 1/(b-3)", knownName, &error));
		TEST_ASSERT_M(error.kind == FormulaError::Kind::DivisionByZero && error.position == 5, describe(error));
		TEST_ASSERT(!evaluateFormula("0/0", knownName, &error));
		TEST_ASSERT(error.kind == FormulaError::Kind::DivisionByZero);

		TEST_ASSERT(!evaluateFormula("1e308*10", knownName, &error));
		TEST_ASSERT_M(error.kind == FormulaError::Kind::NotFinite && error.position == 5, describe(error));
		TEST_ASSERT(!evaluateFormula("1e999", knownName, &error));
		TEST_ASSERT_M(error.kind == FormulaError::Kind::NotFinite && error.position == 0, describe(error));

		TEST_ASSERT(!evaluateFormula("a + preset*2 + other", knownName, &error));
		TEST_ASSERT_M(error.kind == FormulaError::Kind::UnknownName && error.position == 4 && error.text == "preset", describe(error));
		TEST_ASSERT(!evaluateFormula("x", FormulaExpression::Resolver(), &error));
		TEST_ASSERT_M(error.kind == FormulaError::Kind::UnknownName && error.position == 0 && error.text == "x", describe(error));

		// Unknown names are not a parse error: resolution is the caller's (per instance, T-072).
		TEST_ASSERT(FormulaExpression::parse("preset*2").has_value());
		// Without an error pointer nothing breaks.
		TEST_ASSERT(!evaluateFormula("1/0", knownName));
		TEST_ASSERT(!FormulaExpression::parse("1+"));
	}

	// names() lists each name once in order of first appearance; the tree has its root last and keeps positions.
	TEST_FUNCTION(namesAndTree)
	{
		TEST_START;
		using namespace CircuitSimulator;

		const std::optional<FormulaExpression> parsed = FormulaExpression::parse("b*a + a - (c)");
		TEST_ASSERT(parsed.has_value());
		TEST_ASSERT(parsed->names() == std::vector<QString>({ "b", "a", "c" }));
		const FormulaExpression::Node& root = parsed->nodes()[std::size_t(parsed->root())];
		TEST_ASSERT(root.kind == FormulaExpression::Node::Kind::Subtract && root.position == 8);
		TEST_ASSERT(FormulaExpression::parse("4.7k")->nodes().size() == 1);
		TEST_ASSERT(FormulaExpression::parse("4.7k")->nodes().front().number == 4700.0);

		std::vector<QString> asked;
		const std::optional<double> value = parsed->evaluate([&asked](const QString& name) -> std::optional<double> {
			asked.push_back(name);
			return name == "a" ? 1.0 : name == "b" ? 4.0 : 0.5;
		});
		TEST_ASSERT(value && *value == 4.5);
		TEST_ASSERT(asked == std::vector<QString>({ "b", "a", "a", "c" }));
	}

	// Deep nesting is refused as a syntax error instead of exhausting the stack; a long chain evaluates.
	TEST_FUNCTION(deepAndLongFormulas)
	{
		TEST_START;
		using namespace CircuitSimulator;

		FormulaError error;
		const QString deep = QString(1000, QLatin1Char('(')) + QStringLiteral("1") + QString(1000, QLatin1Char(')'));
		TEST_ASSERT(!FormulaExpression::parse(deep, &error));
		TEST_ASSERT(error.kind == FormulaError::Kind::Syntax);
		const QString minus = QString(1000, QLatin1Char('-')) + QStringLiteral("1");
		TEST_ASSERT(!FormulaExpression::parse(minus, &error));
		const QString nested = QString(50, QLatin1Char('(')) + QStringLiteral("2") + QString(50, QLatin1Char(')'));
		TEST_ASSERT(evaluateFormula(nested, {}) == 2.0);

		QString chain = QStringLiteral("0");
		for (int k = 0; k < 20000; ++k)
			chain += QStringLiteral("+1");
		const std::optional<double> sum = evaluateFormula(chain, {});
		TEST_ASSERT(sum && *sum == 20000.0);
	}
};

TEST_INSTANTIATE(TST_formula);
