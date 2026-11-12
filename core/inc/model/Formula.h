// @file Formula.h
// @brief Parameter formulas (A9, 02 section 3): the value alternative, the parser and the evaluator.
//
// Language: numbers with an optional decimal point or comma, exponent and SI prefix (p n u/µ m k M G, written right
// after the number: "4.7k", "4,7k", "100m", "1e3"), names (letters, digits and '_', not starting with a digit) that
// refer to parameters, the binary operators + - * / (usual precedence, left associative), unary minus and
// parentheses. Spaces are ignored. A comma is a decimal separator only between digits. Units are not part of the
// language ("2ms" is an error). Functions may be added later without a file format change.
// Pure and headless: no Qt GUI, no model access. Names are resolved by the caller (per instance, T-072).
#pragma once

#include "CircuitSimulator_base.h"
#include <QString>
#include <functional>
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	// A parameter value given as a formula. `text` is the expression without the leading '=' the user types; the
	// file stores it as { "formula": text } (04 section 2). It is kept as written, even when it does not parse.
	struct Formula
	{
		QString text;
	};

	inline bool operator==(const Formula& a, const Formula& b) { return a.text == b.text; }

	// Why parsing or evaluating a formula failed.
	struct FormulaError
	{
		enum class Kind
		{
			None,
			Syntax,			// `text`: the offending token, empty at the end of the formula
			UnknownName,	// `text`: the name the resolver does not know
			DivisionByZero,	// at the '/'
			NotFinite		// an operation overflowed (e.g. 1e308*10), at its operator
		};

		Kind kind = Kind::None;
		int position = 0;	// 0-based character offset into the formula text (the text without '=')
		QString text;
	};

	// A parsed formula: a tree of nodes kept in one list, the root last.
	class CIRCUIT_SIMULATOR_API FormulaExpression
	{
	public:
		struct Node
		{
			enum class Kind
			{
				Number,
				Name,
				Negate,	// left = operand
				Add,
				Subtract,
				Multiply,
				Divide
			};

			Kind kind = Kind::Number;
			double number = 0.0;	// Number only, in the base unit (prefix applied)
			QString name;			// Name only
			int position = 0;		// 0-based offset of the number, name or operator in the text
			int left = -1;			// index into nodes()
			int right = -1;
		};

		// The value of a name; nullopt = unknown (an UnknownName error naming it).
		using Resolver = std::function<std::optional<double>(const QString& name)>;

		// Parses `text` (without '='). Nullopt on a syntax error, described in `error` when given. Empty text is an
		// error at position 0.
		static std::optional<FormulaExpression> parse(const QString& text, FormulaError* error = nullptr);

		// Evaluates the tree. Every name goes through `resolve` (left to right; the first unknown name is the error).
		// Division by zero and overflow are errors, never inf or NaN.
		std::optional<double> evaluate(const Resolver& resolve, FormulaError* error = nullptr) const;

		// The names the formula reads, each once, in order of first appearance.
		std::vector<QString> names() const;

		const std::vector<Node>& nodes() const { return m_nodes; }
		int root() const { return int(m_nodes.size()) - 1; }

	private:
		friend class FormulaParser;
		std::vector<Node> m_nodes;
	};

	// Parses and evaluates in one go; errors as parse() and evaluate().
	CIRCUIT_SIMULATOR_API std::optional<double> evaluateFormula(const QString& text, const FormulaExpression::Resolver& resolve, FormulaError* error = nullptr);

	// Whether `text` is a name as formulas read it: letters, digits and '_', not starting with a digit, no spaces. The
	// keys of block parameters must be names, so formulas can read them (T-073).
	CIRCUIT_SIMULATOR_API bool isFormulaName(const QString& text);
}
