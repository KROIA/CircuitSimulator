// @file TST_symbolEdits.h
// @brief The symbol editor's headless edits (edit/SymbolEdits.h; T-118): move and scale, drawing order, group and
// ungroup, and the key of a new text field.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"

namespace SymbolEditsTestHelpers
{
	using namespace CircuitSimulator;

	inline SymbolShape line(double y)
	{
		SymbolShape shape;
		shape.type = SymbolShape::Type::Line;
		shape.points = { QPointF(0, y), QPointF(2, y) };
		return shape;
	}

	inline std::vector<double> ys(const std::vector<SymbolShape>& shapes)
	{
		std::vector<double> result;
		for (const SymbolShape& shape : shapes)
			result.push_back(shape.points.empty() ? -1 : shape.points.front().y());
		return result;
	}
}

class TST_symbolEdits : public UnitTest::Test
{
	TEST_CLASS(TST_symbolEdits)
public:
	TST_symbolEdits()
		: Test("TST_symbolEdits")
	{
		ADD_TEST(TST_symbolEdits::moveAndScale);
		ADD_TEST(TST_symbolEdits::drawingOrder);
		ADD_TEST(TST_symbolEdits::groupAndUngroup);
		ADD_TEST(TST_symbolEdits::textKeys);
	}

private:
	TEST_FUNCTION(moveAndScale)
	{
		TEST_START;
		using namespace SymbolEditsTestHelpers;
		SymbolShape circle;
		circle.type = SymbolShape::Type::Circle;
		circle.position = QPointF(1, 1);
		circle.radius = 1;
		translateShape(circle, QPointF(0.5, -0.25));
		TEST_ASSERT(circle.position == QPointF(1.5, 0.75));
		scaleShape(circle, QPointF(0, 0), 2, 4);
		TEST_ASSERT(circle.position == QPointF(3, 3));
		TEST_ASSERT(qAbs(circle.radius - 2) < 1e-9);	// by the smaller factor

		SymbolText text;
		text.position = QPointF(2, 2);
		translateText(text, QPointF(-1, 1));
		TEST_ASSERT(text.position == QPointF(1, 3));
		scaleText(text, QPointF(1, 1), 3, 0.5);
		TEST_ASSERT(text.position == QPointF(1, 2));
	}

	TEST_FUNCTION(drawingOrder)
	{
		TEST_START;
		using namespace SymbolEditsTestHelpers;
		std::vector<SymbolShape> shapes = { line(0), line(1), line(2), line(3) };
		TEST_ASSERT(reorderShapes(shapes, { 0, 1 }, ShapeOrder::ToFront) == (std::vector<std::size_t>{ 2, 3 }));
		TEST_ASSERT(ys(shapes) == (std::vector<double>{ 2, 3, 0, 1 }));
		TEST_ASSERT(reorderShapes(shapes, { 3 }, ShapeOrder::ToBack) == (std::vector<std::size_t>{ 0 }));
		TEST_ASSERT(ys(shapes) == (std::vector<double>{ 1, 2, 3, 0 }));
		TEST_ASSERT(reorderShapes(shapes, { 0 }, ShapeOrder::Forward) == (std::vector<std::size_t>{ 1 }));
		TEST_ASSERT(ys(shapes) == (std::vector<double>{ 2, 1, 3, 0 }));
		TEST_ASSERT(reorderShapes(shapes, { 3, 9, 3 }, ShapeOrder::Backward) == (std::vector<std::size_t>{ 2 }));	// 9 and the repeat ignored
		TEST_ASSERT(ys(shapes) == (std::vector<double>{ 2, 1, 0, 3 }));
	}

	TEST_FUNCTION(groupAndUngroup)
	{
		TEST_START;
		using namespace SymbolEditsTestHelpers;
		std::vector<SymbolShape> shapes = { line(0), line(1), line(2) };
		TEST_ASSERT(!groupShapes(shapes, { 1 }, QPointF()).has_value());
		const std::optional<std::size_t> group = groupShapes(shapes, { 0, 2 }, QPointF(1, 1));
		TEST_ASSERT(group.has_value());
		if (!group)
			return;
		TEST_COMPARE(shapes.size(), std::size_t(2));
		TEST_COMPARE(*group, std::size_t(1));	// at the place of the topmost
		TEST_ASSERT(shapes[1].type == SymbolShape::Type::Group);
		TEST_ASSERT(ys(shapes[1].shapes) == (std::vector<double>{ 0, 2 }));
		TEST_ASSERT(ungroupShape(shapes, 0).empty());	// no group
		TEST_ASSERT(ungroupShape(shapes, 1) == (std::vector<std::size_t>{ 1, 2 }));
		TEST_ASSERT(ys(shapes) == (std::vector<double>{ 1, 0, 2 }));
	}

	TEST_FUNCTION(textKeys)
	{
		TEST_START;
		using namespace SymbolEditsTestHelpers;
		Symbol symbol;
		TEST_COMPARE(newTextKey(symbol, QStringLiteral("{tag}")), QStringLiteral("tag"));
		TEST_COMPARE(newTextKey(symbol, QStringLiteral("U = {voltage} V")), QStringLiteral("text"));
		SymbolText tag;
		tag.key = QStringLiteral("tag");
		symbol.texts.push_back(tag);
		TEST_COMPARE(newTextKey(symbol, QStringLiteral("{tag}")), QStringLiteral("tag2"));
	}
};

TEST_INSTANTIATE(TST_symbolEdits);
