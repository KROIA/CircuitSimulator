// @file TST_probe.h
// @brief Tests of probe() (T-048): the hover values of the operate tool on the latch example with K1 pulled in: a
// supply pin's potential and current, a wire's potential, a part's signals, nothing on empty space or without a frame.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_commands.h"
#include <cmath>

class TST_probe : public UnitTest::Test
{
	TEST_CLASS(TST_probe)
public:
	TST_probe()
		: Test("TST_probe")
	{
		ADD_TEST(TST_probe::latchValues);
	}

private:
	TEST_FUNCTION(latchValues)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace CommandTestHelpers;

		CommandRegistry registry;
		addStandardCommands(registry);
		CommandContext context;
		TEST_ASSERT(registry.run(QStringLiteral("file.open"), context, { { "path", kLatchPath } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.start"), context).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.input"), context, { { "target", "S2.switchManual" }, { "value", true } }).ok);
		TEST_ASSERT(registry.run(QStringLiteral("sim.advance"), context, { { "seconds", 0.1 } }).ok);
		const std::shared_ptr<const Frame> frame = context.runner->frame();
		const Definition* root = context.project.definition(context.project.root);
		TEST_ASSERT(frame && root);
		if (!frame || !root)
			return;
		const Id sheet = context.sheet;

		// The top rail (its segment wire 39, 8,4 - 18,4; T-129): the supply's 24 V, a little less under load (internal resistance).
		const ProbeResult rail = probe(*frame, context.project, *root, sheet, {}, QPointF(16, 4));
		TEST_ASSERT(rail.kind == ProbeResult::Kind::Wire);
		TEST_COMPARE(rail.wire, Id(39));
		TEST_ASSERT(rail.potential.has_value() && !rail.current.has_value());
		if (rail.potential)
			TEST_ASSERT_M(std::abs(rail.potential->dc) > 20 && std::abs(rail.potential->dc) <= 24 + 1e-9, std::to_string(rail.potential->dc));

		// G1's upper pin (2,8) sits on that rail; a load runs, so current flows through it.
		const ProbeResult pin = probe(*frame, context.project, *root, sheet, {}, QPointF(2.1, 8.1));
		TEST_ASSERT(pin.kind == ProbeResult::Kind::Pin);
		TEST_COMPARE(pin.instance, Id(2));
		TEST_ASSERT(pin.pin != 0);
		TEST_ASSERT(pin.potential.has_value() && pin.current.has_value());
		if (pin.potential && rail.potential)
			TEST_COMPARE_F(pin.potential->dc, rail.potential->dc, 1e-9);	// the same net: ideal wires (D-053)
		if (pin.current)
			TEST_ASSERT(std::abs(pin.current->dc) > 1e-3);

		// The coil K1 (8,17): its signals, with `on` true.
		const ProbeResult coil = probe(*frame, context.project, *root, sheet, {}, QPointF(8, 17));
		TEST_ASSERT(coil.kind == ProbeResult::Kind::Part);
		TEST_COMPARE(coil.instance, Id(8));
		bool on = false;
		for (const auto& [name, value] : coil.values)
			on = on || (name == QLatin1String("on") && std::holds_alternative<bool>(value) && std::get<bool>(value));
		TEST_ASSERT_M(on, "K1.on is among the coil's signals and true");

		// Nothing: empty space, or a frame without a model.
		TEST_ASSERT(probe(*frame, context.project, *root, sheet, {}, QPointF(60, 60)).kind == ProbeResult::Kind::None);
		TEST_ASSERT(probe(Frame(), context.project, *root, sheet, {}, QPointF(16, 4)).kind == ProbeResult::Kind::None);
		TEST_ASSERT(registry.run(QStringLiteral("sim.stop"), context).ok);
	}
};

TEST_INSTANTIATE(TST_probe);
