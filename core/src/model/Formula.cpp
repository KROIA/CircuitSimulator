// @file Formula.cpp
// @brief Parser and evaluator of parameter formulas (A9, 02 section 3).
#include "model/Formula.h"
#include <algorithm>
#include <cmath>

namespace CircuitSimulator
{
	namespace
	{
		// Deeper nesting of parentheses or unary minus is refused, so the recursive parser stays on the stack.
		constexpr int kMaxDepth = 200;

		struct Token
		{
			enum class Kind
			{
				Number,
				Name,
				Operator,	// + - * /
				Open,
				Close,
				End
			};

			Kind kind = Kind::End;
			int position = 0;
			QString text;	// as written
			double number = 0.0;
		};

		// Thrown inside the parser; parse() turns it into its FormulaError.
		struct Failed
		{
			FormulaError error;
		};

		[[noreturn]] void fail(FormulaError::Kind kind, int position, const QString& text)
		{
			throw Failed{ FormulaError{ kind, position, text } };
		}

		bool isNameStart(QChar c) { return c.isLetter() || c == QLatin1Char('_'); }
		bool isNameChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); }
		bool isDigit(QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); }

		// Factor of an SI prefix letter; 0 when `c` is none.
		double prefixFactor(QChar c)
		{
			switch (c.unicode())
			{
			case 'p': return 1e-12;
			case 'n': return 1e-9;
			case 'u':
			case 0x00B5:	// micro sign
			case 0x03BC:	// Greek small mu
				return 1e-6;
			case 'm': return 1e-3;
			case 'k': return 1e3;
			case 'M': return 1e6;
			case 'G': return 1e9;
			default: return 0.0;
			}
		}

		// Splits the text into tokens. A number takes its decimal separator, exponent and SI prefix along; letters
		// right after a number (a unit, "2ms") are a syntax error at the first of them.
		std::vector<Token> tokenize(const QString& text)
		{
			std::vector<Token> tokens;
			const int size = int(text.size());
			int at = 0;
			auto charAt = [&](int k) { return k < size ? text[k] : QChar(); };
			while (at < size)
			{
				const QChar c = text[at];
				if (c.isSpace())
				{
					++at;
					continue;
				}
				const int start = at;
				if (isDigit(c) || (c == QLatin1Char('.') && isDigit(charAt(at + 1))))
				{
					QString digits;
					while (isDigit(charAt(at)))
						digits += text[at++];
					if ((charAt(at) == QLatin1Char('.') || charAt(at) == QLatin1Char(',')) && isDigit(charAt(at + 1)) && (at > start || charAt(at) == QLatin1Char('.')))
					{
						digits += QLatin1Char('.');
						++at;
						while (isDigit(charAt(at)))
							digits += text[at++];
					}
					const QChar e = charAt(at);
					const QChar sign = charAt(at + 1);
					if ((e == QLatin1Char('e') || e == QLatin1Char('E'))
						&& (isDigit(sign) || ((sign == QLatin1Char('+') || sign == QLatin1Char('-')) && isDigit(charAt(at + 2)))))
					{
						digits += QLatin1Char('e');
						++at;
						if (!isDigit(charAt(at)))
							digits += text[at++];
						while (isDigit(charAt(at)))
							digits += text[at++];
					}
					bool ok = false;
					double value = digits.toDouble(&ok);
					const double factor = prefixFactor(charAt(at));
					if (factor != 0.0 && !isNameChar(charAt(at + 1)))
					{
						value *= factor;
						++at;
					}
					if (isNameChar(charAt(at)) || charAt(at) == QLatin1Char('.') || charAt(at) == QLatin1Char(','))
					{
						const int bad = at;
						while (isNameChar(charAt(at)))
							++at;
						fail(FormulaError::Kind::Syntax, bad, text.mid(bad, std::max(1, at - bad)));
					}
					if (!ok || !std::isfinite(value))
						fail(FormulaError::Kind::NotFinite, start, text.mid(start, at - start));
					tokens.push_back({ Token::Kind::Number, start, text.mid(start, at - start), value });
				}
				else if (isNameStart(c))
				{
					while (isNameChar(charAt(at)))
						++at;
					tokens.push_back({ Token::Kind::Name, start, text.mid(start, at - start), 0.0 });
				}
				else if (c == QLatin1Char('+') || c == QLatin1Char('-') || c == QLatin1Char('*') || c == QLatin1Char('/'))
					tokens.push_back({ Token::Kind::Operator, at++, QString(c), 0.0 });
				else if (c == QLatin1Char('('))
					tokens.push_back({ Token::Kind::Open, at++, QString(c), 0.0 });
				else if (c == QLatin1Char(')'))
					tokens.push_back({ Token::Kind::Close, at++, QString(c), 0.0 });
				else
					fail(FormulaError::Kind::Syntax, at, QString(c));
			}
			tokens.push_back({ Token::Kind::End, size, QString(), 0.0 });
			return tokens;
		}
	}

	// Recursive descent: expression = term {(+|-) term}; term = unary {(*|/) unary}; unary = -unary | primary;
	// primary = number | name | (expression). Nodes are appended after their operands, so the root is last.
	class FormulaParser
	{
	public:
		explicit FormulaParser(std::vector<Token> tokens)
			: m_tokens(std::move(tokens))
		{}

		FormulaExpression parse()
		{
			expression(0);
			if (current().kind != Token::Kind::End)
				unexpected();
			FormulaExpression parsed;
			parsed.m_nodes = std::move(m_nodes);
			return parsed;
		}

	private:
		using Node = FormulaExpression::Node;

		const Token& current() const { return m_tokens[m_next]; }
		bool isOperator(char op) const { return current().kind == Token::Kind::Operator && current().text == QLatin1Char(op); }
		[[noreturn]] void unexpected() const { fail(FormulaError::Kind::Syntax, current().position, current().text); }

		int add(Node node)
		{
			m_nodes.push_back(std::move(node));
			return int(m_nodes.size()) - 1;
		}

		int binary(Node::Kind kind, int position, int left, int right)
		{
			Node node;
			node.kind = kind;
			node.position = position;
			node.left = left;
			node.right = right;
			return add(node);
		}

		int expression(int depth)
		{
			int left = term(depth);
			while (isOperator('+') || isOperator('-'))
			{
				const Node::Kind kind = isOperator('+') ? Node::Kind::Add : Node::Kind::Subtract;
				const int position = current().position;
				++m_next;
				const int right = term(depth);
				left = binary(kind, position, left, right);
			}
			return left;
		}

		int term(int depth)
		{
			int left = unary(depth);
			while (isOperator('*') || isOperator('/'))
			{
				const Node::Kind kind = isOperator('*') ? Node::Kind::Multiply : Node::Kind::Divide;
				const int position = current().position;
				++m_next;
				const int right = unary(depth);
				left = binary(kind, position, left, right);
			}
			return left;
		}

		int unary(int depth)
		{
			if (depth > kMaxDepth)
				unexpected();
			if (!isOperator('-'))
				return primary(depth);
			const int position = current().position;
			++m_next;
			const int operand = unary(depth + 1);
			return binary(Node::Kind::Negate, position, operand, -1);
		}

		int primary(int depth)
		{
			const Token& token = current();
			Node node;
			node.position = token.position;
			switch (token.kind)
			{
			case Token::Kind::Number:
				node.kind = Node::Kind::Number;
				node.number = token.number;
				++m_next;
				return add(node);
			case Token::Kind::Name:
				node.kind = Node::Kind::Name;
				node.name = token.text;
				++m_next;
				return add(node);
			case Token::Kind::Open:
			{
				++m_next;
				const int inner = expression(depth + 1);
				if (current().kind != Token::Kind::Close)
					unexpected();
				++m_next;
				return inner;
			}
			default:
				unexpected();
			}
		}

		std::vector<Token> m_tokens;
		std::size_t m_next = 0;
		std::vector<Node> m_nodes;
	};

	std::optional<FormulaExpression> FormulaExpression::parse(const QString& text, FormulaError* error)
	{
		try
		{
			return FormulaParser(tokenize(text)).parse();
		}
		catch (const Failed& failed)
		{
			if (error)
				*error = failed.error;
			return std::nullopt;
		}
	}

	std::optional<double> FormulaExpression::evaluate(const Resolver& resolve, FormulaError* error) const
	{
		// Operands come before their node, so one pass in list order evaluates the tree without recursion.
		std::vector<double> values(m_nodes.size(), 0.0);
		for (std::size_t k = 0; k < m_nodes.size(); ++k)
		{
			const Node& node = m_nodes[k];
			const double left = node.left >= 0 ? values[std::size_t(node.left)] : 0.0;
			const double right = node.right >= 0 ? values[std::size_t(node.right)] : 0.0;
			double value = 0.0;
			switch (node.kind)
			{
			case Node::Kind::Number: value = node.number; break;
			case Node::Kind::Name:
			{
				const std::optional<double> resolved = resolve ? resolve(node.name) : std::nullopt;
				if (!resolved)
				{
					if (error)
						*error = { FormulaError::Kind::UnknownName, node.position, node.name };
					return std::nullopt;
				}
				value = *resolved;
				break;
			}
			case Node::Kind::Negate: value = -left; break;
			case Node::Kind::Add: value = left + right; break;
			case Node::Kind::Subtract: value = left - right; break;
			case Node::Kind::Multiply: value = left * right; break;
			case Node::Kind::Divide:
				if (right == 0.0)
				{
					if (error)
						*error = { FormulaError::Kind::DivisionByZero, node.position, QStringLiteral("/") };
					return std::nullopt;
				}
				value = left / right;
				break;
			}
			if (!std::isfinite(value))
			{
				if (error)
					*error = { FormulaError::Kind::NotFinite, node.position, node.kind == Node::Kind::Name ? node.name : QString() };
				return std::nullopt;
			}
			values[k] = value;
		}
		if (values.empty())
		{
			if (error)
				*error = { FormulaError::Kind::Syntax, 0, QString() };
			return std::nullopt;
		}
		return values.back();
	}

	std::vector<QString> FormulaExpression::names() const
	{
		std::vector<QString> names;
		for (const Node& node : m_nodes)
			if (node.kind == Node::Kind::Name && std::find(names.begin(), names.end(), node.name) == names.end())
				names.push_back(node.name);
		return names;
	}

	std::optional<double> evaluateFormula(const QString& text, const FormulaExpression::Resolver& resolve, FormulaError* error)
	{
		const std::optional<FormulaExpression> parsed = FormulaExpression::parse(text, error);
		return parsed ? parsed->evaluate(resolve, error) : std::nullopt;
	}

	bool isFormulaName(const QString& text)
	{
		return !text.isEmpty() && isNameStart(text.front()) && std::all_of(text.begin(), text.end(), isNameChar);
	}
}
