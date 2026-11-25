// @file NetworkSolver.h
// @brief Linear network solver (modified nodal analysis): one DC pass and one AC phasor pass (03-simulation-engine, section 3).
#pragma once

#include "CircuitSimulator_base.h"
#include <complex>
#include <functional>
#include <memory>
#include <vector>

namespace CircuitSimulator
{
	// Collects nodes and elements and solves them. Pure calculation: it knows nothing about the model.
	//
	// - Nodes are numbered 0, 1, ... in the order of addNode(); `reference` is the reference potential (0 V).
	// - Elements are numbered 0, 1, ... in the order they are added; all add functions return that number.
	// - Every node without a path to the reference (through resistances, ties, sources, transformer secondaries)
	//   gets the minimum conductance to it, so floating networks stay solvable and anchored ones stay exact.
	// - DC pass: the DC values of the sources, transformers open, impedances at their DC resistance. AC pass: the AC
	//   phasors of the sources, transformers active, impedances at their complex AC value (T-175). The caller adds both
	//   by superposition. Floating nodes are found per pass: an impedance open in DC (a capacitor) joins its nodes only
	//   in the AC pass.
	// - Element currents enter the element at its first pin (a): a resistance carries (V(a) - V(b)) / R,
	//   a source delivering power has a negative current, a transformer reports its primary current
	//   (the secondary current n * I leaves the element at secondaryA).
	// - solve() keeps the sparse matrix and its pattern analysis in the solver: clear() and the same stamps again
	//   (a switch toggled, a resistance changed) only refactorise. Not thread-safe, not copyable.
	class CIRCUIT_SIMULATOR_API NetworkSolver
	{
	public:
		using Complex = std::complex<double>;
		static constexpr int reference = -1;
		static constexpr double tieResistance = 1e-3;	// web app R_TIE

		struct Value
		{
			double dc = 0;
			Complex ac;
		};

		struct Result
		{
			std::vector<Value> nodes;				// potential per node
			std::vector<Value> currents;			// current per element
			std::vector<int> singularElements;		// elements of the singular equations (sorted); empty when solvable
			int iterations = 0;						// solves of the DC pass; 1 for a linear network
			bool converged = true;
			int mostMovedElement = -1;				// set when the iteration limit was reached
		};

		double minimumConductance = 1e-8;	// web app GMIN, siemens from every floating node to the reference
		double windingResistance = 1e-6;	// ohm in series with every transformer primary (AC pass), so parallel transformers share the current (D-033)
		int iterationLimit = 50;
		double tolerance = 1e-9;			// relative change of a resistance between two iterates

		NetworkSolver();
		~NetworkSolver();

		// Removes all nodes and elements; the matrix storage and its pattern analysis stay for the next solve().
		void clear();
		int addNode();

		// `resistanceAt` is the iteration hook: when set, the resistance is re-evaluated from the DC voltage
		// V(a) - V(b) of the last iterate until it no longer changes. `ohm` is the first iterate.
		int addResistance(int a, int b, double ohm, std::function<double(double voltage)> resistanceAt = {});
		// V(plus) - V(minus) = dc in the DC pass and = ac in the AC pass.
		int addVoltageSource(int plus, int minus, double dc, Complex ac = {});
		// Impedance (T-175): `dcOhm` in the DC pass (infinity: open, e.g. a capacitor), `acOhm` in the AC pass (complex,
		// e.g. R + j omega L, 1 / (j omega C); infinite magnitude: open). Its current is (V(a) - V(b)) / Z in each pass.
		int addImpedance(int a, int b, double dcOhm, Complex acOhm);
		// Ideal transformer: V(a) - V(b) = ratio * (V(secondaryA) - V(secondaryB)) + windingResistance * I(primary);
		// ratio = primary / secondary voltage.
		int addTransformer(int a, int b, int secondaryA, int secondaryB, double ratio);
		// Tie of a node to the reference (earthed N, PE, 0 V).
		int addTie(int node, double ohm = tieResistance);

		Result solve() const;

		// Pattern analyses (sparse LU symbolic step) so far. A solve whose stamps fit inside the pattern of the
		// previous solve adds none; a new stamp position widens the pattern and adds one per pass (DC, AC).
		int patternAnalyses() const;

		// The patterns of the cached matrices (T-183). The pattern grows with the stamps seen since the first solve, and
		// the factorisation order follows it, so the same stamps can solve to results that differ in the last bits
		// between solvers with different histories. A solver given another's pattern (setPattern, which analyses it)
		// solves the same stamps bit for bit as that one: a restored snapshot repeats its run exactly. Immutable and
		// shared; null passes before the first solve.
		struct Pattern;
		std::shared_ptr<const Pattern> pattern() const;
		void setPattern(const std::shared_ptr<const Pattern>& pattern);

	private:
		struct Cache;
		enum class Type { resistance, voltageSource, transformer, tie, impedance };

		struct Element
		{
			Type type;
			int a, b;
			int secondaryA, secondaryB;
			double value;			// ohm, DC volt or ratio
			Complex ac;				// AC phasor of a source, AC ohm of an impedance
			std::function<double(double)> resistanceAt;
		};

		int add(Element element);

		int m_nodeCount = 0;
		std::vector<Element> m_elements;
		std::unique_ptr<Cache> m_cache;	// mutated by solve(): storage, not state
	};
}
