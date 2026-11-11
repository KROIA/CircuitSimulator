// @file NetworkSolver.cpp
// @brief Modified nodal analysis with dense Gauss elimination, ported from the web app (mna(), gauss()).
#include "simulation/NetworkSolver.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <string>

namespace CircuitSimulator
{
	namespace
	{
		using Complex = NetworkSolver::Complex;

		constexpr double singularPivot = 1e-20;	// web app gauss()

		// Gauss elimination with partial pivoting; `x` holds the right-hand side and becomes the solution.
		// `rowElements` lists the elements stamped into each equation and follows the row operations, so a
		// column without a usable pivot reports the elements of the equation left in its place. Its unknown is 0.
		// ponytail: dense O(n^3), sets merged on every row operation; sparse solver when profiling shows the need (I5).
		void gauss(size_t n, std::vector<Complex>& A, std::vector<Complex>& x, std::vector<std::set<int>>& rowElements, std::set<int>& singular)
		{
			CS_SOLVER_PROFILING_FUNCTION(CS_COLOR_STAGE_3);
			for (size_t c = 0; c < n; ++c)
			{
				size_t pivot = c;
				double largest = std::abs(A[c * n + c]);
				for (size_t r = c + 1; r < n; ++r)
				{
					const double value = std::abs(A[r * n + c]);
					if (value > largest)
					{
						largest = value;
						pivot = r;
					}
				}
				if (largest < singularPivot)
				{
					singular.insert(rowElements[c].begin(), rowElements[c].end());
					continue;
				}
				if (pivot != c)
				{
					for (size_t j = c; j < n; ++j)
						std::swap(A[c * n + j], A[pivot * n + j]);
					std::swap(x[c], x[pivot]);
					std::swap(rowElements[c], rowElements[pivot]);
				}
				const Complex diagonal = A[c * n + c];
				for (size_t r = c + 1; r < n; ++r)
				{
					const Complex factor = A[r * n + c] / diagonal;
					if (factor == Complex())
						continue;
					for (size_t j = c; j < n; ++j)
						A[r * n + j] -= factor * A[c * n + j];
					x[r] -= factor * x[c];
					rowElements[r].insert(rowElements[c].begin(), rowElements[c].end());
				}
			}
			for (size_t c = n; c-- > 0;)
			{
				const Complex diagonal = A[c * n + c];
				if (std::abs(diagonal) < singularPivot)
				{
					x[c] = 0;
					continue;
				}
				Complex sum = x[c];
				for (size_t j = c + 1; j < n; ++j)
					sum -= A[c * n + j] * x[j];
				x[c] = sum / diagonal;
			}
		}
	}

	int NetworkSolver::addNode()
	{
		return m_nodeCount++;
	}

	int NetworkSolver::addResistance(int a, int b, double ohm, std::function<double(double voltage)> resistanceAt)
	{
		return add({ Type::resistance, a, b, reference, reference, ohm, {}, std::move(resistanceAt) });
	}

	int NetworkSolver::addVoltageSource(int plus, int minus, double dc, Complex ac)
	{
		return add({ Type::voltageSource, plus, minus, reference, reference, dc, ac, {} });
	}

	int NetworkSolver::addTransformer(int a, int b, int secondaryA, int secondaryB, double ratio)
	{
		return add({ Type::transformer, a, b, secondaryA, secondaryB, ratio, {}, {} });
	}

	int NetworkSolver::addTie(int node, double ohm)
	{
		return add({ Type::tie, node, reference, reference, reference, ohm, {}, {} });
	}

	int NetworkSolver::add(Element element)
	{
		for (int node : { element.a, element.b, element.secondaryA, element.secondaryB })
			if (node < reference || node >= m_nodeCount)
				throw std::out_of_range("NetworkSolver: unknown node " + std::to_string(node));
		m_elements.push_back(std::move(element));
		return static_cast<int>(m_elements.size()) - 1;
	}

	NetworkSolver::Result NetworkSolver::solve() const
	{
		CS_SOLVER_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		const size_t nodeCount = static_cast<size_t>(m_nodeCount);
		const size_t elementCount = m_elements.size();
		Result result;
		result.nodes.resize(nodeCount);
		result.currents.resize(elementCount);
		std::set<int> singular;

		// Resistances of the current iterate.
		std::vector<double> ohm(elementCount);
		for (size_t e = 0; e < elementCount; ++e)
			ohm[e] = m_elements[e].value;

		// One MNA pass. Unknowns: node potentials, then one branch current per source (and per transformer in AC).
		auto pass = [&](bool ac)
		{
			CS_SOLVER_PROFILING_BLOCK("MNA pass", CS_COLOR_STAGE_2);
			std::vector<int> branch(elementCount, -1);	// unknown of the branch current, -1 when none
			size_t n = nodeCount;
			for (size_t e = 0; e < elementCount; ++e)
				if (m_elements[e].type == Type::voltageSource || (ac && m_elements[e].type == Type::transformer))
					branch[e] = static_cast<int>(n++);

			std::vector<Complex> A(n * n);
			std::vector<Complex> x(n);
			std::vector<std::set<int>> rowElements(n);
			auto stamp = [&](int row, int column, Complex value, size_t e)
			{
				if (row < 0 || column < 0)
					return;
				A[static_cast<size_t>(row) * n + static_cast<size_t>(column)] += value;
				rowElements[static_cast<size_t>(row)].insert(static_cast<int>(e));
			};
			for (size_t i = 0; i < nodeCount; ++i)
				A[i * n + i] = minimumConductance;
			for (size_t e = 0; e < elementCount; ++e)
			{
				const Element& element = m_elements[e];
				if (element.type == Type::resistance || element.type == Type::tie)
				{
					const double g = 1 / ohm[e];
					stamp(element.a, element.a, g, e);
					stamp(element.b, element.b, g, e);
					stamp(element.a, element.b, -g, e);
					stamp(element.b, element.a, -g, e);
				}
				else if (branch[e] >= 0)
				{
					const int k = branch[e];
					auto both = [&](int node, double value)
					{
						stamp(node, k, value, e);
						stamp(k, node, value, e);
					};
					both(element.a, 1);
					both(element.b, -1);
					if (element.type == Type::transformer)
					{
						both(element.secondaryA, -element.value);
						both(element.secondaryB, element.value);
						stamp(k, k, -windingResistance, e);	// ideal windings in parallel leave the current split undetermined
					}
					else
						x[static_cast<size_t>(k)] = ac ? element.ac : Complex(element.value);
				}
			}

			gauss(n, A, x, rowElements, singular);

			auto potential = [&](int node) { return node < 0 ? Complex() : x[static_cast<size_t>(node)]; };
			for (size_t i = 0; i < nodeCount; ++i)
			{
				if (ac)
					result.nodes[i].ac = x[i];
				else
					result.nodes[i].dc = x[i].real();
			}
			for (size_t e = 0; e < elementCount; ++e)
			{
				const Element& element = m_elements[e];
				Complex current;
				if (element.type == Type::resistance || element.type == Type::tie)
					current = (potential(element.a) - potential(element.b)) / ohm[e];
				else if (branch[e] >= 0)
					current = x[static_cast<size_t>(branch[e])];
				if (ac)
					result.currents[e].ac = current;
				else
					result.currents[e].dc = current.real();
			}
		};

		// A pass whose sources are all zero has the zero solution.
		bool hasDc = false;
		bool hasAc = false;
		for (const Element& element : m_elements)
		{
			if (element.type != Type::voltageSource)
				continue;
			hasDc = hasDc || element.value != 0;
			hasAc = hasAc || element.ac != Complex();
		}

		auto dcPotential = [&](int node) { return node < 0 ? 0 : result.nodes[static_cast<size_t>(node)].dc; };

		// Iteration loop: stamp with the last iterate, solve, repeat until no resistance moves.
		// Only the DC pass iterates; the engine allows no nonlinear elements where an AC pass matters (A2).
		for (result.iterations = 1;; ++result.iterations)
		{
			if (hasDc)
				pass(false);
			double moved = 0;
			int mostMoved = -1;
			for (size_t e = 0; e < elementCount; ++e)
			{
				const Element& element = m_elements[e];
				if (!element.resistanceAt)
					continue;
				const double next = element.resistanceAt(dcPotential(element.a) - dcPotential(element.b));
				const double change = std::abs(next - ohm[e]) / std::max(std::abs(ohm[e]), 1e-300);
				if (change > moved)
				{
					moved = change;
					mostMoved = static_cast<int>(e);
				}
				ohm[e] = next;
			}
			if (moved <= tolerance)
				break;
			if (result.iterations >= iterationLimit)
			{
				result.converged = false;
				result.mostMovedElement = mostMoved;
				break;
			}
		}
		if (hasAc)
			pass(true);

		result.singularElements.assign(singular.begin(), singular.end());
		return result;
	}
}
