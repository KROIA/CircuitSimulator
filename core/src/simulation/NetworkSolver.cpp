// @file NetworkSolver.cpp
// @brief Modified nodal analysis, ported from the web app (mna()), solved with a sparse LU (Eigen, T-025); the web
// app's dense Gauss elimination (gauss()) stays for the diagnostics of a singular network.
#include "simulation/NetworkSolver.h"
#include <Eigen/SparseLU>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>

namespace CircuitSimulator
{
	namespace
	{
		using Complex = NetworkSolver::Complex;
		using SparseMatrix = Eigen::SparseMatrix<Complex>;

		constexpr double singularPivot = 1e-20;	// web app gauss()

		// Sparse LU that also reports its smallest pivot. The diagonal of U is stored in the supernodes of L,
		// read the same way as Eigen's absDeterminant().
		class SparseLU : public Eigen::SparseLU<SparseMatrix, Eigen::COLAMDOrdering<int>>
		{
		public:
			double smallestPivot() const
			{
				double smallest = std::numeric_limits<double>::infinity();
				for (Eigen::Index j = 0; j < m_mat.cols(); ++j)
					for (SCMatrix::InnerIterator it(m_Lstore, j); it; ++it)
						if (it.index() == j)
						{
							smallest = std::min(smallest, std::abs(it.value()));
							break;
						}
				return smallest;
			}
		};

		// Gauss elimination with partial pivoting; `x` holds the right-hand side and becomes the solution.
		// `rowElements` lists the elements stamped into each equation and follows the row operations, so a
		// column without a usable pivot reports the elements of the equation left in its place. Its unknown is 0.
		// Only used when the sparse LU finds the network singular.
		// ponytail: dense O(n^3), sets merged on every row operation; a sparse diagnostic if large singular networks must report fast.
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

	// Matrix and factorisation of each pass, kept across solve() and clear().
	struct NetworkSolver::Cache
	{
		struct Pass
		{
			SparseMatrix matrix;							// compressed; pattern = union of the stamps since its analysis
			SparseLU lu;
			std::vector<Eigen::Triplet<Complex>> stamps;	// of the current pass
			std::vector<int> owners;						// element of each stamp; -1 for the minimum conductance
			std::vector<int> positions;						// value index of each stamp in `matrix`
			std::shared_ptr<const SparseMatrix> analysed;	// `matrix` at its last analysis (pattern()); null before
		};

		Pass passes[2];	// DC, AC
		int analyses = 0;
	};

	// The analysed matrices of both passes; their values do not matter, only the pattern.
	struct NetworkSolver::Pattern
	{
		std::shared_ptr<const SparseMatrix> passes[2];
	};

	NetworkSolver::NetworkSolver()
		: m_cache(std::make_unique<Cache>())
	{}

	NetworkSolver::~NetworkSolver() = default;

	void NetworkSolver::clear()
	{
		m_nodeCount = 0;
		m_elements.clear();
	}

	int NetworkSolver::patternAnalyses() const
	{
		return m_cache->analyses;
	}

	std::shared_ptr<const NetworkSolver::Pattern> NetworkSolver::pattern() const
	{
		auto pattern = std::make_shared<Pattern>();
		for (int pass = 0; pass < 2; ++pass)
			pattern->passes[pass] = m_cache->passes[pass].analysed;
		return pattern;
	}

	void NetworkSolver::setPattern(const std::shared_ptr<const Pattern>& pattern)
	{
		for (int pass = 0; pass < 2; ++pass)
		{
			Cache::Pass& cache = m_cache->passes[pass];
			cache.analysed = pattern ? pattern->passes[pass] : nullptr;
			if (cache.analysed)
			{
				cache.matrix = *cache.analysed;
				cache.lu.analyzePattern(cache.matrix);
				++m_cache->analyses;
			}
			else
				cache.matrix = SparseMatrix();	// as a new solver: the next solve analyses its own pattern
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

	int NetworkSolver::addImpedance(int a, int b, double dcOhm, Complex acOhm)
	{
		return add({ Type::impedance, a, b, reference, reference, dcOhm, acOhm, {} });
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

		// An impedance conducts in a pass unless it is open there (infinite or non-finite).
		auto conductance = [](Complex ohm) { return std::isfinite(std::abs(ohm)) ? 1.0 / ohm : Complex(); };
		auto impedanceOf = [this](size_t e, bool ac) { return ac ? m_elements[e].ac : Complex(m_elements[e].value); };

		// GMIN only on floating nodes: a node with a path to the reference through resistances, ties, sources,
		// transformer secondaries (a source set by the primary; the primary itself only draws a current) and the
		// impedances that conduct in the pass needs none, and there it would only pull a high-ohmic anchored island off
		// its potentials (I-002). The diagonal is stamped either way, so the pattern does not depend on it.
		auto leakOf = [&](bool ac)
		{
			std::vector<int> root(nodeCount + 1);	// union-find, the last entry is the reference
			std::iota(root.begin(), root.end(), 0);
			auto find = [&](int node)
			{
				size_t i = node < 0 ? nodeCount : static_cast<size_t>(node);
				while (root[i] != static_cast<int>(i))
					i = static_cast<size_t>(root[i] = root[static_cast<size_t>(root[i])]);
				return static_cast<int>(i);
			};
			for (size_t e = 0; e < elementCount; ++e)
			{
				const Element& element = m_elements[e];
				if (element.type == Type::impedance && conductance(impedanceOf(e, ac)) == Complex())
					continue;
				const bool transformer = element.type == Type::transformer;
				root[static_cast<size_t>(find(transformer ? element.secondaryA : element.a))] = find(transformer ? element.secondaryB : element.b);
			}
			std::vector<double> leak(nodeCount);
			const int grounded = find(reference);
			for (size_t i = 0; i < nodeCount; ++i)
				leak[i] = find(static_cast<int>(i)) == grounded ? 0 : minimumConductance;
			return leak;
		};

		// One MNA pass. Unknowns: node potentials, then one branch current per source (and per transformer in AC).
		auto pass = [&](bool ac)
		{
			CS_SOLVER_PROFILING_BLOCK("MNA pass", CS_COLOR_STAGE_2);
			Cache::Pass& cache = m_cache->passes[ac ? 1 : 0];
			std::vector<int> branch(elementCount, -1);	// unknown of the branch current, -1 when none
			size_t n = nodeCount;
			for (size_t e = 0; e < elementCount; ++e)
				if (m_elements[e].type == Type::voltageSource || (ac && m_elements[e].type == Type::transformer))
					branch[e] = static_cast<int>(n++);

			std::vector<Complex> x(n);
			std::vector<Eigen::Triplet<Complex>>& stamps = cache.stamps;
			std::vector<int>& owners = cache.owners;
			stamps.clear();
			owners.clear();
			const std::vector<double> leak = leakOf(ac);
			auto stamp = [&](int row, int column, Complex value, int owner)
			{
				if (row < 0 || column < 0)
					return;
				stamps.emplace_back(row, column, value);
				owners.push_back(owner);
			};
			for (size_t i = 0; i < nodeCount; ++i)
				stamp(static_cast<int>(i), static_cast<int>(i), leak[i], -1);
			for (size_t e = 0; e < elementCount; ++e)
			{
				const Element& element = m_elements[e];
				const int owner = static_cast<int>(e);
				if (element.type == Type::resistance || element.type == Type::tie)
				{
					const double g = 1 / ohm[e];
					stamp(element.a, element.a, g, owner);
					stamp(element.b, element.b, g, owner);
					stamp(element.a, element.b, -g, owner);
					stamp(element.b, element.a, -g, owner);
				}
				else if (element.type == Type::impedance)
				{
					// Stamped also when open (as zeros), so the pattern does not change with the pass or the value.
					const Complex g = conductance(impedanceOf(e, ac));
					stamp(element.a, element.a, g, owner);
					stamp(element.b, element.b, g, owner);
					stamp(element.a, element.b, -g, owner);
					stamp(element.b, element.a, -g, owner);
				}
				else if (branch[e] >= 0)
				{
					const int k = branch[e];
					auto both = [&](int node, double value)
					{
						stamp(node, k, value, owner);
						stamp(k, node, value, owner);
					};
					both(element.a, 1);
					both(element.b, -1);
					if (element.type == Type::transformer)
					{
						both(element.secondaryA, -element.value);
						both(element.secondaryB, element.value);
						stamp(k, k, -windingResistance, owner);	// ideal windings in parallel leave the current split undetermined
					}
					else
						x[static_cast<size_t>(k)] = ac ? element.ac : Complex(element.value);
				}
			}

			// Into the cached matrix. A stamp outside its pattern widens the pattern (the old entries stay as
			// zeros, so toggling a switch back and forth settles on one pattern) and analyses it again; a different
			// number of unknowns (a source added or removed) starts a new pattern.
			const Eigen::Index size = static_cast<Eigen::Index>(n);
			SparseMatrix& matrix = cache.matrix;
			bool fits = matrix.rows() == size;
			cache.positions.resize(stamps.size());
			for (size_t s = 0; fits && s < stamps.size(); ++s)
			{
				const int* inner = matrix.innerIndexPtr();
				const int* begin = inner + matrix.outerIndexPtr()[stamps[s].col()];
				const int* end = inner + matrix.outerIndexPtr()[stamps[s].col() + 1];
				const int* found = std::lower_bound(begin, end, stamps[s].row());
				fits = found != end && *found == stamps[s].row();
				cache.positions[s] = static_cast<int>(found - inner);
			}
			if (fits)
			{
				Complex* values = matrix.valuePtr();
				std::fill(values, values + matrix.nonZeros(), Complex());
				for (size_t s = 0; s < stamps.size(); ++s)
					values[cache.positions[s]] += stamps[s].value();
			}
			else
			{
				CS_SOLVER_PROFILING_BLOCK("analyse pattern", CS_COLOR_STAGE_3);
				if (matrix.rows() == size)
					for (Eigen::Index column = 0; column < matrix.outerSize(); ++column)
						for (SparseMatrix::InnerIterator it(matrix, column); it; ++it)
							stamps.emplace_back(static_cast<int>(it.row()), static_cast<int>(it.col()), Complex());
				matrix.resize(size, size);
				matrix.setFromTriplets(stamps.begin(), stamps.end());
				stamps.resize(owners.size());
				cache.lu.analyzePattern(matrix);
				cache.analysed = std::make_shared<const SparseMatrix>(matrix);
				++m_cache->analyses;
			}

			{
				CS_SOLVER_PROFILING_BLOCK("factorise", CS_COLOR_STAGE_3);
				cache.lu.factorize(matrix);
			}
			if (cache.lu.info() == Eigen::Success && cache.lu.smallestPivot() >= singularPivot)
			{
				CS_SOLVER_PROFILING_BLOCK("solve", CS_COLOR_STAGE_3);
				Eigen::Map<Eigen::VectorXcd> solution(x.data(), size);
				const Eigen::VectorXcd rhs = solution;
				solution = cache.lu.solve(rhs);
			}
			else
			{
				// Singular: the dense elimination names the elements of the failing equations.
				CS_SOLVER_PROFILING_BLOCK("singular diagnostics", CS_COLOR_STAGE_3);
				std::vector<Complex> A(n * n);
				std::vector<std::set<int>> rowElements(n);
				for (size_t s = 0; s < stamps.size(); ++s)
				{
					const size_t row = static_cast<size_t>(stamps[s].row());
					A[row * n + static_cast<size_t>(stamps[s].col())] += stamps[s].value();
					if (owners[s] >= 0)
						rowElements[row].insert(owners[s]);
				}
				gauss(n, A, x, rowElements, singular);
			}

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
				else if (element.type == Type::impedance)
					current = (potential(element.a) - potential(element.b)) * conductance(impedanceOf(e, ac));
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
