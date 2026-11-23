// @file SymbolEdits.h
// @brief Headless edits of a symbol's shapes for the symbol editor (T-118; 02 section 7): move, scale, drawing order,
// group and ungroup, text field keys. Pure functions on the model; the editor commits the result with one
// definition.setSymbol (or part.setPins with the symbol) per gesture.
#pragma once

#include "model/Symbol.h"
#include <optional>
#include <vector>

namespace CircuitSimulator
{
	// Moves `shape` by `delta` grid units: its points, centre or position and, for a group, its pivot and its shapes.
	CIRCUIT_SIMULATOR_API void translateShape(SymbolShape& shape, const QPointF& delta);

	// Scales `shape` about `origin` by `sx` and `sy` (both > 0): points, centre or position, a group's pivot and shapes;
	// a radius (circle, arc, rect corner) by the smaller of the two; a set text size by `sy`. Line widths and angles stay.
	CIRCUIT_SIMULATOR_API void scaleShape(SymbolShape& shape, const QPointF& origin, double sx, double sy);

	// The same for a text field: its position, and its size when set.
	CIRCUIT_SIMULATOR_API void translateText(SymbolText& text, const QPointF& delta);
	CIRCUIT_SIMULATOR_API void scaleText(SymbolText& text, const QPointF& origin, double sx, double sy);

	// Where reorderShapes moves shapes in the drawing order (first = bottom).
	enum class ShapeOrder
	{
		ToFront,	// to the end, keeping their order
		ToBack,		// to the start, keeping their order
		Forward,	// each one step up, past the next shape that is not moved
		Backward	// each one step down
	};

	// Moves the shapes at `indices` (top level of `shapes`) as `order` says and returns their new indices (sorted).
	// Indices out of range or listed twice are ignored.
	CIRCUIT_SIMULATOR_API std::vector<std::size_t> reorderShapes(std::vector<SymbolShape>& shapes, const std::vector<std::size_t>& indices, ShapeOrder order);

	// Puts the shapes at `indices` into one new group at the place of the topmost of them, in their drawing order, with
	// `pivot`; returns the group's index. nullopt (nothing changed) for fewer than two valid indices.
	CIRCUIT_SIMULATOR_API std::optional<std::size_t> groupShapes(std::vector<SymbolShape>& shapes, const std::vector<std::size_t>& indices, const QPointF& pivot);

	// Replaces the group at `index` by its shapes at its place and returns their indices. Empty (nothing changed) when
	// it is no group, or the group has rules of its own (they move the whole group, so they cannot go to the shapes).
	CIRCUIT_SIMULATOR_API std::vector<std::size_t> ungroupShape(std::vector<SymbolShape>& shapes, std::size_t index);

	// The key a new text field with the template `text` gets: the name of a template that is just "{name}", else
	// "text"; with a number appended (2, 3, ...) while `symbol` has a text field of that key.
	CIRCUIT_SIMULATOR_API QString newTextKey(const Symbol& symbol, const QString& text);
}
