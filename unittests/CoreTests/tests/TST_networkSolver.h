// @file TST_networkSolver.h
// @brief Checks the NetworkSolver against analytic results (03-simulation-engine, section 3).
#pragma once

#include "UnitTest.h"
#include "CircuitSimulator.h"
#include <cmath>
#include <complex>
#include <vector>

class TST_networkSolver : public UnitTest::Test
{
	TEST_CLASS(TST_networkSolver)
public:
	TST_networkSolver()
		: Test("TST_networkSolver")
	{
		ADD_TEST(TST_networkSolver::voltageDivider);
		ADD_TEST(TST_networkSolver::parallelResistors);
		ADD_TEST(TST_networkSolver::transformerRatio);
		ADD_TEST(TST_networkSolver::parallelTransformers);
		ADD_TEST(TST_networkSolver::shortedTransformerSecondary);
		ADD_TEST(TST_networkSolver::threePhaseStar);
		ADD_TEST(TST_networkSolver::threePhaseDelta);
		ADD_TEST(TST_networkSolver::floatingIsland);
		ADD_TEST(TST_networkSolver::singularReportsElements);
		ADD_TEST(TST_networkSolver::iterationLoop);
	}

private:
	using Solver = CircuitSimulator::NetworkSolver;
	using Complex = Solver::Complex;
	static constexpr int ref = Solver::reference;

	static Complex polar(double magnitude, double degrees)
	{
		return std::polar(magnitude, degrees * std::acos(-1.0) / 180);
	}

	static bool approx(Complex value, Complex expected, double tolerance)
	{
		return std::abs(value - expected) < tolerance;
	}

	TEST_FUNCTION(voltageDivider)
	{
		TEST_START;

		Solver net;
		const int top = net.addNode();
		const int mid = net.addNode();
		const int source = net.addVoltageSource(top, ref, 10);
		const int upper = net.addResistance(top, mid, 3000);
		net.addResistance(mid, ref, 1000);
		const Solver::Result result = net.solve();

		TEST_COMPARE_F(result.nodes[top].dc, 10.0, 1e-9);
		TEST_COMPARE_F(result.nodes[mid].dc, 2.5, 1e-3);
		TEST_COMPARE_F(result.currents[upper].dc, 2.5e-3, 1e-6);
		TEST_COMPARE_F(result.currents[source].dc, -2.5e-3, 1e-6);	// a source delivering power has a negative current
		TEST_ASSERT(approx(result.nodes[mid].ac, 0, 1e-12));				// no AC source
		TEST_COMPARE(result.iterations, 1);								// linear: one pass
		TEST_ASSERT(result.converged);
		TEST_ASSERT(result.singularElements.empty());
	}

	TEST_FUNCTION(parallelResistors)
	{
		TEST_START;

		Solver net;
		const int node = net.addNode();
		const int source = net.addVoltageSource(node, ref, 12);
		const int six = net.addResistance(node, ref, 6);
		const int three = net.addResistance(node, ref, 3);
		const Solver::Result result = net.solve();

		TEST_COMPARE_F(result.currents[six].dc, 2.0, 1e-6);
		TEST_COMPARE_F(result.currents[three].dc, 4.0, 1e-6);
		TEST_COMPARE_F(result.currents[source].dc, -6.0, 1e-6);			// 12 V / 2 ohm
	}

	TEST_FUNCTION(transformerRatio)
	{
		TEST_START;

		Solver net;
		const int primary = net.addNode();
		const int secondaryA = net.addNode();
		const int secondaryB = net.addNode();
		const int source = net.addVoltageSource(primary, ref, 10, polar(230, 30));
		const int transformer = net.addTransformer(primary, ref, secondaryA, secondaryB, 230.0 / 24);
		net.addResistance(secondaryB, ref, 1e7);	// anchor of the secondary (web app R_ANCHOR)
		const int load = net.addResistance(secondaryA, secondaryB, 24);
		const Solver::Result result = net.solve();

		// AC: 230 V -> 24 V with the phase kept; 1 A in the load, 24/230 A on the primary.
		TEST_ASSERT(approx(result.nodes[secondaryA].ac - result.nodes[secondaryB].ac, polar(24, 30), 1e-6));
		TEST_ASSERT(approx(result.currents[load].ac, polar(1, 30), 1e-6));
		TEST_ASSERT(approx(result.currents[transformer].ac, polar(24.0 / 230, 30), 1e-6));
		TEST_ASSERT(approx(result.currents[source].ac, -polar(24.0 / 230, 30), 1e-5));

		// DC: the transformer is open, the 10 V stay on the primary.
		TEST_COMPARE_F(result.nodes[primary].dc, 10.0, 1e-9);
		TEST_COMPARE_F(result.nodes[secondaryA].dc, 0.0, 1e-9);
		TEST_COMPARE_F(result.currents[transformer].dc, 0.0, 1e-12);
		TEST_ASSERT(result.singularElements.empty());
	}

	// A secondary shorted by three wire segments (web app R_WIRE) is not singular: the winding resistance leaves a
	// finite, huge current, and the feeding source carries it reflected, far above its 50 A short-circuit limit.
	TEST_FUNCTION(shortedTransformerSecondary)
	{
		TEST_START;

		Solver net;
		const int primary = net.addNode();
		const int secondaryA = net.addNode();
		const int secondaryB = net.addNode();
		const int mid1 = net.addNode();
		const int mid2 = net.addNode();
		const int source = net.addVoltageSource(primary, ref, 0, polar(230, 0));
		net.addTransformer(primary, ref, secondaryA, secondaryB, 230.0 / 24);
		net.addResistance(secondaryB, ref, 1e7);
		net.addResistance(secondaryA, mid1, 1e-2);
		net.addResistance(mid1, mid2, 1e-2);
		const int last = net.addResistance(mid2, secondaryB, 1e-2);
		const Solver::Result result = net.solve();

		TEST_ASSERT(result.singularElements.empty());
		TEST_COMPARE_F(std::abs(result.currents[last].ac), 800.0, 0.1);					// 24 V / 30 mohm
		TEST_COMPARE_F(std::abs(result.currents[source].ac), 800.0 * 24 / 230, 0.1);	// reflected to the primary
		TEST_ASSERT(std::abs(result.currents[source].ac) > 50);
	}

	TEST_FUNCTION(parallelTransformers)
	{
		TEST_START;

		// Two 230/24 transformers in parallel on a 24 ohm load (D-033: a valid circuit is not singular).
		Solver net;
		const double ratio = 230.0 / 24;
		const int primary = net.addNode();
		const int secondaryA = net.addNode();
		const int secondaryB = net.addNode();
		net.addVoltageSource(primary, ref, 0, 230);
		const int first = net.addTransformer(primary, ref, secondaryA, secondaryB, ratio);
		const int second = net.addTransformer(primary, ref, secondaryA, secondaryB, ratio);
		net.addResistance(secondaryB, ref, 1e7);	// anchor of the secondary
		const int load = net.addResistance(secondaryA, secondaryB, 24);
		const Solver::Result result = net.solve();

		TEST_ASSERT(result.singularElements.empty());
		TEST_ASSERT(approx(result.nodes[secondaryA].ac - result.nodes[secondaryB].ac, 24, 0.24));
		TEST_ASSERT(approx(result.currents[load].ac, 1, 1e-6));
		// Equal windings share the secondary current (ratio x primary current) equally: 0.5 A each.
		TEST_ASSERT(approx(ratio * result.currents[first].ac, 0.5, 1e-6));
		TEST_ASSERT(approx(ratio * result.currents[second].ac, 0.5, 1e-6));
	}

	TEST_FUNCTION(threePhaseStar)
	{
		TEST_START;

		// 3 x 230 V grid, star of 3 x 23 ohm, star point not connected.
		Solver net;
		const int neutral = net.addNode();
		const int star = net.addNode();
		const int tie = net.addTie(neutral);
		std::vector<int> loads;
		for (int i = 0; i < 3; ++i)
		{
			const int line = net.addNode();
			net.addVoltageSource(line, neutral, 0, polar(230, -120.0 * i));
			loads.push_back(net.addResistance(line, star, 23));
		}
		const Solver::Result result = net.solve();

		TEST_ASSERT(approx(result.nodes[star].ac, 0, 1e-6));					// symmetric load: star point at N
		for (int i = 0; i < 3; ++i)
			TEST_ASSERT(approx(result.currents[loads[i]].ac, polar(10, -120.0 * i), 1e-6));
		TEST_ASSERT(approx(result.currents[tie].ac, 0, 1e-6));					// no neutral current
	}

	TEST_FUNCTION(threePhaseDelta)
	{
		TEST_START;

		// 3 x 230 V grid, delta of 3 x 100 ohm between the lines.
		Solver net;
		const int neutral = net.addNode();
		const int tie = net.addTie(neutral);
		std::vector<int> lines;
		std::vector<int> sources;
		for (int i = 0; i < 3; ++i)
		{
			lines.push_back(net.addNode());
			sources.push_back(net.addVoltageSource(lines.back(), neutral, 0, polar(230, -120.0 * i)));
		}
		std::vector<int> loads;
		for (int i = 0; i < 3; ++i)
			loads.push_back(net.addResistance(lines[i], lines[(i + 1) % 3], 100));
		const Solver::Result result = net.solve();

		const double lineToLine = 230 * std::sqrt(3.0);
		for (int i = 0; i < 3; ++i)
		{
			TEST_ASSERT(approx(result.currents[loads[i]].ac, polar(lineToLine / 100, 30 - 120.0 * i), 1e-6));
			TEST_ASSERT(approx(result.currents[sources[i]].ac, -polar(3 * 230.0 / 100, -120.0 * i), 1e-5));	// line current sqrt(3) x branch current; 1e-5 for the minimum conductance
		}
		TEST_ASSERT(approx(result.currents[tie].ac, 0, 1e-6));
	}

	TEST_FUNCTION(floatingIsland)
	{
		TEST_START;

		// A source with its load and a lone resistance, neither tied to the reference, and an unconnected node.
		Solver net;
		const int plus = net.addNode();
		const int minus = net.addNode();
		const int source = net.addVoltageSource(plus, minus, 10);
		const int load = net.addResistance(plus, minus, 1000);
		const int a = net.addNode();
		const int b = net.addNode();
		net.addResistance(a, b, 50);
		const int lonely = net.addNode();
		const Solver::Result result = net.solve();

		TEST_ASSERT(result.singularElements.empty());						// the minimum conductance keeps it solvable
		TEST_COMPARE_F(result.nodes[plus].dc - result.nodes[minus].dc, 10.0, 1e-9);
		TEST_COMPARE_F(result.currents[load].dc, 0.01, 1e-9);
		TEST_COMPARE_F(result.currents[source].dc, -0.01, 1e-6);
		TEST_COMPARE_F(result.nodes[a].dc, 0.0, 1e-12);
		TEST_COMPARE_F(result.nodes[b].dc, 0.0, 1e-12);
		TEST_COMPARE_F(result.nodes[lonely].dc, 0.0, 1e-12);
	}

	TEST_FUNCTION(singularReportsElements)
	{
		TEST_START;

		// Two sources pin on pin.
		Solver net;
		const int node = net.addNode();
		const int first = net.addVoltageSource(node, ref, 10);
		const int second = net.addVoltageSource(node, ref, 12);
		net.addResistance(node, ref, 1000);
		const Solver::Result result = net.solve();

		TEST_ASSERT(result.singularElements == std::vector<int>({ first, second }));
		TEST_ASSERT(std::isfinite(result.nodes[node].dc));
	}

	TEST_FUNCTION(iterationLoop)
	{
		TEST_START;

		// The resistance follows the voltage across it: 100 ohm + 1 ohm/V. 10 V -> 110 ohm after the second pass.
		{
			Solver net;
			const int node = net.addNode();
			net.addVoltageSource(node, ref, 10);
			const int resistance = net.addResistance(node, ref, 100, [](double voltage) { return 100 + voltage; });
			const Solver::Result result = net.solve();

			TEST_ASSERT(result.converged);
			TEST_COMPARE(result.iterations, 2);
			TEST_COMPARE_F(result.currents[resistance].dc, 10.0 / 110, 1e-9);
		}

		// A resistance that never settles: the limit stops the loop and names it.
		{
			Solver net;
			net.iterationLimit = 5;
			const int node = net.addNode();
			net.addVoltageSource(node, ref, 10);
			net.addResistance(node, ref, 100);
			const int jumpy = net.addResistance(node, ref, 100, [toggle = false](double) mutable
			{
				toggle = !toggle;
				return toggle ? 200.0 : 100.0;
			});
			const Solver::Result result = net.solve();

			TEST_ASSERT(!result.converged);
			TEST_COMPARE(result.iterations, 5);
			TEST_COMPARE(result.mostMovedElement, jumpy);
		}
	}
};

TEST_INSTANTIATE(TST_networkSolver);
